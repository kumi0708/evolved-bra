#include "LabGpu.h"
#include "GlobalShader.h"
#include "Modules/ModuleManager.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIGPUReadback.h"
#include "ShaderCore.h"
#include "ShaderParameterStruct.h"
#include "Serialization/MemoryReader.h"
#include "Misc/FileHelper.h"

class FLabComputeModule : public IModuleInterface
{
public:
    void StartupModule() override
    {
        AddShaderSourceDirectoryMapping(TEXT("/LabCompute"), FPaths::ProjectDir()/TEXT("Shaders"));
    }
};
IMPLEMENT_MODULE(FLabComputeModule,LabCompute)

class FLabNonlinearCS : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FLabNonlinearCS);
    SHADER_USE_PARAMETER_STRUCT(FLabNonlinearCS,FGlobalShader);
    class FKernel : SHADER_PERMUTATION_INT("KERNEL",4);
    using FPermutationDomain=TShaderPermutationDomain<FKernel>;
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters,)
        SHADER_PARAMETER(uint32, Step)
        SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, Model)
        SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float3>, Nodes)
        SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float3>, Elastic)
        SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, Aux)
    END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FLabNonlinearCS,"/LabCompute/LabFem.usf","Main",SF_Compute);

struct FLabGpu::FResources
{
    struct FPanelBuffers
    {
        FLabGpuModel Initial;
        TRefCountPtr<FRDGPooledBuffer> Model,Nodes,Aux;
        int Count=0,Hex=0,Quads=0,Other=0;
    } Panels[2];
    struct FSlot
    {
        TUniquePtr<FRHIGPUBufferReadback> Copy[2];
        int32 Step=0;
    };
    FSlot Ring[6];
    int32 Head=0,Count=0;
    TAtomic<int32> Pending{0};
    TQueue<FLabGpuFrame,EQueueMode::Spsc> Done;

    void Execute(FRHICommandListImmediate& Cmd,int32 Start,int32 Steps)
    {
        while(Count&&Ring[Head].Copy[0]->IsReady()&&Ring[Head].Copy[1]->IsReady()){
            FSlot& Slot=Ring[Head];
            FLabGpuFrame Frame;
            Frame.Step=Slot.Step;
            for(int i=0;i<2;i++){
                uint32 Bytes=Panels[i].Count*24;
                void* Source=Slot.Copy[i]->Lock(Bytes);
                if(Source){
                    Frame.State[i].SetNumUninitialized(Panels[i].Count*2);
                    FMemory::Memcpy(Frame.State[i].GetData(),Source,Bytes);
                }
                Slot.Copy[i]->Unlock();
            }
            Done.Enqueue(MoveTemp(Frame));
            --Pending;
            Head=(Head+1)%6;--Count;
        }
        if(!Steps)return;
        FRDGBuilder Graph(Cmd);
        check(Count<6);
        FSlot& Slot=Ring[(Head+Count)%6];
        Slot.Step=Start+Steps;
        ++Count;
        for(int i=0;i<2;i++){
            auto& P=Panels[i];
            FRDGBufferRef Model,Nodes,Aux;
            if(!P.Nodes){
                Model=CreateStructuredBuffer(Graph,TEXT("Lab.Model"),MoveTemp(P.Initial.Table));
                Nodes=CreateStructuredBuffer(Graph,TEXT("Lab.Nodes"),MoveTemp(P.Initial.State));
                Aux=CreateStructuredBuffer(Graph,TEXT("Lab.Aux"),MoveTemp(P.Initial.Scratch));
                Graph.QueueBufferExtraction(Model,&P.Model);
                Graph.QueueBufferExtraction(Nodes,&P.Nodes);
                Graph.QueueBufferExtraction(Aux,&P.Aux);
            }else{
                Model=Graph.RegisterExternalBuffer(P.Model);
                Nodes=Graph.RegisterExternalBuffer(P.Nodes);
                Aux=Graph.RegisterExternalBuffer(P.Aux);
            }
            auto Elastic=Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(12,8*P.Hex+4*P.Quads),TEXT("Lab.Elastic"));
            auto M=Graph.CreateSRV(Model);
            auto X=Graph.CreateUAV(Nodes),A=Graph.CreateUAV(Aux),E=Graph.CreateUAV(Elastic);
            auto Pass=[&](int Kernel,int Step,int Threads,int Width){
                FLabNonlinearCS::FPermutationDomain Perm;
                Perm.Set<FLabNonlinearCS::FKernel>(Kernel);
                TShaderMapRef<FLabNonlinearCS> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel),Perm);
                auto* Args=Graph.AllocParameters<FLabNonlinearCS::FParameters>();
                Args->Model=M;Args->Nodes=X;Args->Aux=A;Args->Elastic=E;Args->Step=Step;
                FComputeShaderUtils::AddPass(Graph,RDG_EVENT_NAME("Lab.Nonlinear %d",Kernel),Shader,Args,
                    FIntVector((Threads+Width-1)/Width,1,1));
            };
            for(int s=Start;s<Start+Steps;s++){
                if(s%10==0)Pass(0,s,4125,128);
                Pass(1,s,8*P.Hex,128);
                Pass(2,s,P.Other,64);
                Pass(3,s,P.Count,128);
            }
            if(!Slot.Copy[i])Slot.Copy[i]=MakeUnique<FRHIGPUBufferReadback>(TEXT("Lab.Readback"));
            AddEnqueueCopyPass(Graph,Slot.Copy[i].Get(),Nodes,P.Count*24);
        }
        Graph.Execute();
    }
};

FLabGpu::FLabGpu(FLabGpuModel&& A,FLabGpuModel&& B)
{
    Data=MakeShareable(new FResources,[](FResources* R){
        ENQUEUE_RENDER_COMMAND(ReleaseLab)([R](FRHICommandListImmediate&){delete R;});
    });
    Data->Panels[0].Initial=MoveTemp(A);
    Data->Panels[1].Initial=MoveTemp(B);
    for(auto& P:Data->Panels){
        const auto& T=P.Initial.Table;
        P.Count=T[0];P.Hex=T[1];P.Quads=T[2];
        P.Other=T[2]+T[3]+T[4]+T[5]+T[6]+9*4125; // Nine cell columns per skin node in LabFem.usf
    }
}

bool FLabGpu::Submit(int32 Start,int32 Steps)
{
    if(Data->Pending.Load()>=6)Steps=0;
    if(Steps)++Data->Pending;
    ENQUEUE_RENDER_COMMAND(AdvanceLab)([Resources=Data,Start,Steps](FRHICommandListImmediate& Cmd){
        Resources->Execute(Cmd,Start,Steps);
    });
    return Steps!=0;
}

bool FLabGpu::Receive(FLabGpuFrame& Frame)
{
    // Preserve the validation frame even if more readbacks have arrived.
    bool Any=false;
    while(Data->Done.Dequeue(Frame)){
        Any=true;
        if(Frame.Step==20)break;
    }
    return Any;
}
