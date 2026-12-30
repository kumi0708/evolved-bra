#include "LabMode.h"
#include "Modules/ModuleManager.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Async/Async.h"
#include "GameFramework/PlayerController.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Serialization/MemoryReader.h"
#include "UnrealClient.h"
#include "FemCheck.h"
#include "Nonlinear.h"
#include "Runner.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl,EvolvedBra,"EvolvedBra");

namespace {
const TCHAR* Designs[]={TEXT("none"),TEXT("sports_standard"),TEXT("sports_evolved"),TEXT("regular_standard"),TEXT("regular_evolved")};
const TCHAR* Labels[]={TEXT("ブラなし"),TEXT("スポブラ Standard"),TEXT("スポブラ Evolved"),TEXT("普通のブラ Standard"),TEXT("普通のブラ Evolved")};
const TCHAR* Sizes[]={TEXT("l"),TEXT("s"),TEXT("m")};
const TCHAR* Volumes[]={TEXT("770 mL"),TEXT("310 mL"),TEXT("515 mL")};
const TCHAR* Moves[]={TEXT("run"),TEXT("fast"),TEXT("jump"),TEXT("walk"),TEXT("up"),TEXT("down")};
const TCHAR* Actions[]={TEXT("走る"),TEXT("速く走る"),TEXT("ジャンプ"),TEXT("歩く"),TEXT("階段を上る"),TEXT("階段を下りる")};
const FColor Palette[]={FColor(143,220,242),FColor(85,183,189),FColor(169,201,92),FColor(240,189,69),FColor(245,139,69),FColor(255,95,77)};
FString LocalFile(const FString& Relative){
    return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/Relative);
}
template<class T> bool ReadBlock(FMemoryReader& R,TArray<T>& Out){
    int32 Bytes=0;
    R<<Bytes;
    if(R.IsError()||Bytes<0||Bytes%sizeof(T)||Bytes>R.TotalSize()-R.Tell())return false;
    Out.SetNumUninitialized(Bytes/sizeof(T));
    if(Bytes)R.Serialize(Out.GetData(),Bytes);
    return !R.IsError();
}
struct FLink { float Vertex,Node,U,W,Weight; };
struct FChest { FVector3f P; FQuat4f Q; };
struct FStoredPose { float X,Y,Z,I,J,K,W; };
struct FBodyData {
    TArray<FVector3f> Base;
    TArray<int32> Shoulders;
    TBitArray<> Arm;
    static int32 Bin(float X){return FMath::Clamp(FMath::FloorToInt(X*100)+32,0,63);}
    TArray<int32> Tri;
    TArray<FLink> Links;
    bool Load(){
        TArray<uint8> Bytes;
        if(!FFileHelper::LoadFileToArray(Bytes,*LocalFile(TEXT("Meshes/portrait.mesh"))))return false;
        FMemoryReader R(Bytes);
        if(!ReadBlock(R,Base)||!ReadBlock(R,Tri)||!ReadBlock(R,Links)||Base.IsEmpty())return false;
        for(int i=0;i<Base.Num();i++){
            auto& V=Base[i];
            if(V.Y>.205f){
                float K=FMath::Clamp(1-(V.Y-.205f)/.025f,0.f,1.f);
                V.X*=K;V.Z*=K;V.Y=.205f;
            }
            if(V.Y>.025f&&FMath::Abs(V.X)>.035f)Shoulders.Add(i);
        }
        // Follow the two open arm loops, stopping at the shoulder.
        Arm.Init(false,Base.Num());
        for(int i=Base.Num()-880;i<Base.Num();i++)Arm[i]=true;
        bool Changed=true;
        while(Changed){
            Changed=false;
            for(int i=0;i<Tri.Num();i+=3)for(int k=0;k<3;k++){
                int a=Tri[i+k],b=Tri[i+(k+1)%3];
                if(a<Base.Num()&&b<Base.Num()&&Arm[a]&&!Arm[b]&&Base[b].Y<.071f&&FMath::Abs(Base[b].X)>.125f){
                    Arm[b]=true;Changed=true;
                }
            }
        }
        for(auto L:Links)if(!Base.IsValidIndex(int(L.Vertex))||L.Node<0||L.Node+76>=4125)return false;
        return true;
    }
};
struct FNativeRun {
    LabFem::State Solver;
    TFuture<bool> Task;
    bool Failed=false;
    int32 Steps=0;
    TArray<FVector3f> Points;
    FChest Chest{};
    void Begin(FString Model,FString Motion){
        Task=Async(EAsyncExecution::ThreadPool,[this,Model,Motion]{
            return Solver.load(*Model,*Motion);
        });
    }
    ~FNativeRun(){if(Task.IsValid())Task.Wait();}
    void Pump(bool Play,int32 Count){
        if(Failed)return;
        if(Task.IsValid()){
            if(!Task.IsReady())return;
            if(!Task.Get()||int(Solver.x.size())!=Count+LabFem::State::off){Failed=true;return;}
            Task=TFuture<bool>();
            Steps=Solver.step;
            auto P=Solver.poses[Steps];
            Chest={FVector3f(P.p.x,P.p.y,P.p.z),FQuat4f(P.q.x,P.q.y,P.q.z,P.w)};
            Points.SetNumUninitialized(Count);
            for(int i=0;i<Count;i++){
                auto X=P.local(Solver.x[i+LabFem::State::off]);
                Points[i]=FVector3f(X.x,X.y,X.z);
            }
            if(Steps==0||Steps==20)UE_LOG(LogTemp,Display,TEXT("Native FEM %d steps, %d nodes"),Steps,Count+LabFem::State::off);
        }
        if(Play&&Steps+1<int(Solver.poses.size())){
            Task=Async(EAsyncExecution::ThreadPool,[this]{
                for(int i=0;i<4&&Solver.step+1<int(Solver.poses.size());i++)if(!Solver.advance())return false;
                return true;
            });
        }
    }
};
struct FPanel {
    FRunner Runner;
    TArray<int32> Bins[64];
    int32 Design=1,Size=0;
    UProceduralMeshComponent* Mesh=nullptr;
    TArray<float> Stats,Hardness;
    TArray<FChest> Chest;
    TArray<FVector3f> Offset,Local;
    TArray<uint16> Packed;
    TArray<int32> Cloth,Indices;
    TArray<FVector> Vertices,Normals;
    TArray<FColor> Colors,Heat;
    TArray<FVector2D> RestUV,Detail;
    TArray<float> Border,Occlusion;
    TArray<int32> Heads,Next;
    TArray<FVector> Smooth;
    // 16 mm buckets. Wrapped addresses only add candidates, never false shadows.
    static int Cell(FIntVector P){return (P.X&31)+32*(P.Y&31)+1024*(P.Z&31);}
    static FIntVector Bucket(FVector3f P){
        return FIntVector(FMath::FloorToInt(P.X*62.5f),FMath::FloorToInt(P.Y*62.5f),FMath::FloorToInt(P.Z*62.5f));
    }
    void ShadeBody(int SkinCount){
        // Resolve the distance to garment edges each frame in body coordinates.
        Heads.Init(-1,32768);
        Next.SetNumUninitialized(Local.Num());
        Occlusion.Init(0.f,SkinCount);
        for(int i=0;i<SkinCount;i++){
            int& Head=Heads[Cell(Bucket(Local[i]))];
            Next[i]=Head;Head=i;
        }
        for(int j=SkinCount;j<Local.Num();j++){
            if(Border[j]!=0)continue;
            FVector3f Center=Local[j]-FVector3f(.002f,.004f,0);
            FIntVector B=Bucket(Center);
            for(int x=-1;x<=1;x++)for(int y=-1;y<=1;y++)for(int z=-1;z<=1;z++){
                int k=Heads[Cell(B+FIntVector(x,y,z))];
                for(;k>=0;k=Next[k]){
                    float d=FVector3f::DistSquared(Local[k],Center);
                    Occlusion[k]=FMath::Max(Occlusion[k],1.f-d/.000256f);
                }
            }
        }
        // Smooth only shading normals, retaining all simulated positions.
        Smooth.Init(FVector::ZeroVector,SkinCount);
        for(int i=0;i<Indices.Num()-Cloth.Num();i+=3){
            int a=Indices[i],b=Indices[i+1],c=Indices[i+2];
            FVector sum=Normals[a]+Normals[b]+Normals[c];
            Smooth[a]+=sum;Smooth[b]+=sum;Smooth[c]+=sum;
        }
        for(int i=0;i<SkinCount;i++)Normals[i]=Normals[i]*6.+Smooth[i];
    }
    TUniquePtr<FNativeRun> Run;
    TArray<FVector3f> GpuPoints;
    FChest GpuChest{};
    bool Dirty=true;
    FString Key() const {return FString(Sizes[Size])+TEXT("-")+Designs[Design];}
    void Start(int Move){
        Run=MakeUnique<FNativeRun>();
        Run->Begin(LocalFile(TEXT("States/")+Key()+TEXT(".fem")),LocalFile(FString(TEXT("States/"))+Moves[Move]+TEXT(".motion")));
    }
    bool Load(const FBodyData& Body,int Move){
        Run.Reset();
        TArray<uint8> Bytes;
        FString Suffix=FString(Designs[Design])+TEXT("-")+Moves[Move];
        FString Path=TEXT("../web/data/");
        if(Size)Path+=FString(Sizes[Size])+TEXT("/");
        if(!FFileHelper::LoadFileToArray(Bytes,*LocalFile(Path+TEXT("moves/")+Suffix+TEXT(".bin")))||Bytes.Num()%2)return false;
        Packed.SetNumUninitialized(Bytes.Num()/2);
        FMemory::Memcpy(Packed.GetData(),Bytes.GetData(),Bytes.Num());
        Bytes.Reset();
        if(!FFileHelper::LoadFileToArray(Bytes,*LocalFile(FString(TEXT("Meshes/"))+Sizes[Size]+TEXT("-")+Suffix+TEXT(".mesh"))))return false;
        FMemoryReader R(Bytes);
        TArray<FStoredPose> Poses;
        if(!ReadBlock(R,Stats)||!ReadBlock(R,Poses)||!ReadBlock(R,Offset)||!ReadBlock(R,Cloth)||!ReadBlock(R,Hardness)
           ||Stats.Num()!=8||Poses.IsEmpty()||Offset.Num()<4125||Packed.Num()!=int64(Poses.Num())*Offset.Num()*3||Cloth.Num()!=3*Hardness.Num())return false;
        Chest.Reset();
        for(auto P:Poses)Chest.Add(FChest{FVector3f(P.X,P.Y,P.Z),FQuat4f(P.I,P.J,P.K,P.W).GetNormalized()});
        int N=Body.Base.Num()+Offset.Num();
        Local.SetNumUninitialized(N); Vertices.SetNumUninitialized(N); Normals.SetNumUninitialized(N);
        Colors.SetNumUninitialized(N); Heat.Init(Palette[0],N);
        for(int i=0;i<Cloth.Num();i++){
            if(!Heat.IsValidIndex(Cloth[i]))return false;
            float H=Hardness[i/3];
            Heat[Cloth[i]]=Palette[(H>.3f)+(H>.9f)+(H>1.45f)+(H>2.f)+(H>2.8f)];
        }
        Indices=Body.Tri; Indices.Append(Cloth);
        for(int i:Indices)if(!Local.IsValidIndex(i))return false;
        // Open garment edges drive the binding mask in M_Studio.
        RestUV.SetNumZeroed(N);Detail.SetNumZeroed(N);Border.Init(1.f,N);
        TSet<uint64> Open;
        for(int i=0;i<Cloth.Num();i+=3)for(int j=0;j<3;j++){
            int A=Cloth[i+j],B=Cloth[i+(j+1)%3];
            uint64 Edge=(uint64(FMath::Min(A,B))<<32)|uint32(FMath::Max(A,B));
            if(!Open.Remove(Edge))Open.Add(Edge);
        }
        for(uint64 Edge:Open){Border[int(Edge>>32)]=0;Border[int(uint32(Edge))]=0;}
        Dirty=true;
        UE_LOG(LogTemp,Display,TEXT("Native mesh %s: %d vertices %d triangles"),*Suffix,N,Indices.Num()/3);
        return true;
    }
    void Update(const FBodyData& Body,float Phase,bool Fixed,bool Analysis,FRotator ViewAngle,float Zoom,float Width,float Side,float Gait,float Seconds,int Move){
        bool Live=Run&&Run->Points.Num()==Offset.Num();
        int N=Body.Base.Num();
        float Frame=Phase*Chest.Num()+Chest.Num()-1;
        int A=int(Frame)%Chest.Num(),B=(A+1)%Chest.Num();
        float W=Frame-int(Frame);
        FQuat4f Q=!GpuPoints.IsEmpty()?GpuChest.Q:Live?Run->Chest.Q:FQuat4f::Slerp(Chest[A].Q,Chest[B].Q,W);
        FVector3f P=!GpuPoints.IsEmpty()?GpuChest.P:Live?Run->Chest.P:FMath::Lerp(Chest[A].P,Chest[B].P,W);
        FMemory::Memcpy(Local.GetData(),Body.Base.GetData(),N*sizeof(FVector3f));
        for(int i=0;i<Offset.Num();i++){
            FVector3f Point;
            if(!GpuPoints.IsEmpty())Point=GpuPoints[i];
            else if(Live)Point=Run->Points[i];
            else for(int j=0;j<3;j++){
                int K=i*3+j,Stride=Offset.Num()*3;
                Point[j]=-.35f+.7f/65535*FMath::Lerp(float(Packed[A*Stride+K]),float(Packed[B*Stride+K]),W);
            }
            if(i>=4125){
                FVector3f Out(Point.X,0,Point.Z);
                float Clearance=GpuPoints.IsEmpty()?.002f:.0035f;
                Clearance+=.005f*(1-FMath::SmoothStep(-.06f,-.025f,Point.Y));
                Point+=Out.GetSafeNormal()*Clearance;
            }
            Local[N+i]=Point+Offset[i];
        }
        for(auto L:Body.Links){
            int K=N+int(L.Node);
            Local[int(L.Vertex)]=FMath::Lerp(Local[int(L.Vertex)],FMath::Lerp(
                FMath::Lerp(Local[K],Local[K+1],L.U),FMath::Lerp(Local[K+75],Local[K+76],L.U),L.W),L.Weight);
        }
        // Shoulder vertices follow the skin. Refresh their X bins after
        // interpolation, once per panel, instead of scanning the whole torso.
        for(auto& Bin:Bins)Bin.Reset();
        for(int j:Body.Shoulders){
            int End=FBodyData::Bin(Local[j].X+.024f);
            for(int k=FBodyData::Bin(Local[j].X-.024f);k<=End;k++)Bins[k].Add(j);
        }
        // Fit display geometry to the shoulder contour without moving FEM nodes.
        for(int i=N+4125;i<Local.Num();i++){
            auto& V=Local[i];
            if(V.Y<.035f)continue;
            FVector3f D(0,V.Y-.079f,V.Z+.005f);
            float Radius=D.Size();
            if(Radius<.001f)continue;
            D/=Radius;
            float Total=0,Sum=0;
            const auto& Nearby=Bins[FBodyData::Bin(V.X)];
            for(int j:Nearby){
                auto S=Local[j];
                float DX=S.X-V.X;
                if(FMath::Abs(DX)>.024f)continue;
                S.Y-=.079f;S.Z+=.005f;
                float Along=S|D;
                if(Along<.035f)continue;
                float K=1-(DX*DX+FMath::Square(S.Y*D.Z-S.Z*D.Y))/.000576f;
                if(K<=0)continue;
                Total+=K*K*K;Sum+=K*K*K*Along;
            }
            if(Total>.025f)V+=D*FMath::Clamp(Sum/Total+.007f-Radius,0.f,.028f)*FMath::SmoothStep(.035f,.061f,V.Y);
            // The rendered transition to the collarbone also follows the skin
            // patch. Use that boundary as a second, front-facing clearance.
            if(V.Z>.04f&&V.Y<.135f){
                float Front=V.Z;
                for(int j:Nearby){
                    auto S=Local[j];
                    float Dist=FMath::Square(S.X-V.X)+FMath::Square(S.Y-V.Y);
                    if(Dist<.0004f)Front=FMath::Max(Front,S.Z+.011f-58*Dist);
                }
                V.Z+=FMath::Min(.022f,Front-V.Z)*FMath::SmoothStep(.035f,.055f,V.Y)
                    *(1-FMath::SmoothStep(.108f,.135f,V.Y));
            }
        }
        // Keep the display straps clear of the upper edge of the deformed skin.
        for(int j=N+4125;j<Local.Num();j++){
            auto& v=Local[j];
            if(v.Z>.05f && v.Y>.02f && v.Y<.14f)
                v.Z+=.0045f*FMath::SmoothStep(.02f,.052f,v.Y)*(1-FMath::SmoothStep(.09f,.14f,v.Y));
        }
        auto Rotation=ViewAngle.Quaternion();
        bool Full=!Runner.Bind.IsEmpty();
        float Framing=41.f-40.f*FMath::SmoothStep(.355f,.76f,Zoom);
        if(Full){
            Runner.Pose(Mesh,Rotation,Framing,Gait,Seconds,Move,Fixed?FQuat4f::Identity:Q,Fixed?FVector3f::ZeroVector:P*100,Design==0||Analysis);
            for(int j=0;j<N;j++){
                auto& v=Local[j];
                if(Body.Arm[j]){
                    v=Runner.ShoulderPatch(v);
                }else if(v.Y<-.172f){
                    float t=FMath::SmoothStep(-.27f,-.172f,v.Y);
                    v.X*=t;v.Z*=t;v.Y=FMath::Max(v.Y,-.257f);
                }
            }
        }
        for(int i=0;i<Local.Num();i++){
            auto V=Local[i];
            if(!Fixed)V=Q.RotateVector(V)+P;
            Vertices[i]=Rotation.RotateVector(FVector(-V.Z,V.X,V.Y+(Full?Framing*.01f:.068f))*100);
            Normals[i]=FVector::ZeroVector;
        }
        for(int i=0;i<Indices.Num();i+=3){
            int U=Indices[i],V=Indices[i+1],Z=Indices[i+2];
            FVector Normal=(Vertices[V]-Vertices[U])^(Vertices[Z]-Vertices[U]);
            Normals[U]+=Normal; Normals[V]+=Normal; Normals[Z]+=Normal;
        }
        const bool Worn=Design!=0 && !Cloth.IsEmpty() && !Analysis;
        if(Worn)ShadeBody(N+4125);
        const FColor Fabric=Design%2?FColor(52,26,152):FColor(4,88,85);
        for(int i=0;i<Vertices.Num();i++){
            Normals[i]=Normals[i].GetSafeNormal();
            bool Skin=i<N+4125;
            if(Dirty){
                RestUV[i]=FVector2D(Local[i].X,Local[i].Y);
                Detail[i].X=Local[i].Z;
            }
            // UV1.y: fabric [0,1], covered outfit's body [1.6,1.9], mannequin 2, analysis 3.
            Detail[i].Y=Analysis?3.f:!Skin?Border[i]:Worn?1.6f+.3f*Occlusion[i]:2.f;
            Colors[i]=Analysis?(Skin?FColor(36,48,64):Heat[i]):Skin?FColor(81,94,110):Fabric;
        }
        Mesh->SetWorldLocation(FVector(0,Width*Side*.25f,0));
        Mesh->SetWorldScale3D(FVector(Zoom));
        if(Dirty){
            Mesh->CreateMeshSection(0,Vertices,Indices,Normals,RestUV,Detail,{},{},Colors,{},false);
            Dirty=false;
        }else Mesh->UpdateMeshSection(0,Vertices,Normals,RestUV,Detail,{},{},Colors,{});
    }
};
}
struct FLabView {
    FBodyData Body;
    TFuture<void> Verification;
    FPanel Panels[2];
    ACameraActor* Camera=nullptr;
    int Move=0;
    int32 CompletedCycles=0;
    float Phase=0,Speed=.25f,Yaw=-23,Pitch=0,Zoom=.338f,LastX=0,LastY=0;
    bool Play=true,Fixed=false,Heat=false,Live=false,Ready=false,Dragging=false,Seeking=false;
    void Reload(){
        Live=false;
        Ready=Panels[0].Load(Body,Move)&&Panels[1].Load(Body,Move);
        if(!Ready)UE_LOG(LogTemp,Error,TEXT("Missing native mesh data"));
    }
    TUniquePtr<FLabGpu> Gpu;
    TArray<LabFem::Pose> Motion;
    FLabGpuFrame Frame;
    int32 Submitted=0,SampleStep=0,Batch=8;
    double Last=0,SampleStart=0,Rate=0,Fps=0;
    int32 SampleFrames=0;
    bool GpuError=false;
    int32 Mode=0;
    bool Benchmark=false,CheckAll=false;
    int32 TestIndex=0,Passed=0;
    double StartTime=0,InitTime=0;
    bool Captured=false;
    int32 FirstStep=0,Frames=0,Surfaces=0;
    struct FSample {
        int Step;
        TArray<FVector3f> Points[2];
    };
    TArray<FSample> Samples;
    bool CycleTest=false;
    double ReplayStart=0;

    void Capture(int Step){
        auto& Sample=Samples.AddDefaulted_GetRef();
        Sample.Step=Step;
        for(int i=0;i<2;i++)Sample.Points[i]=Panels[i].GpuPoints;
    }
    void Replay(){
        // Use the solver's timestamps, including when the GPU has delivered
        // several batches between consecutive redraws.
        const float Time=Phase*Samples.Last().Step;
        int B=1;
        while(B<Samples.Num()-1&&Samples[B].Step<Time)++B;
        auto& Left=Samples[B-1];
        auto& Right=Samples[B];
        float W=(Time-Left.Step)/(Right.Step-Left.Step);
        auto Pose=Motion[FMath::Clamp(FMath::RoundToInt(Time),0,Motion.Num()-1)];
        for(int i=0;i<2;i++){
            auto& P=Panels[i];
            P.GpuChest={FVector3f(Pose.p.x,Pose.p.y,Pose.p.z),FQuat4f(Pose.q.x,Pose.q.y,Pose.q.z,Pose.w)};
            for(int j=0;j<P.GpuPoints.Num();j++)
                P.GpuPoints[j]=FMath::Lerp(Left.Points[i][j],Right.Points[i][j],W);
        }
        if(CycleTest&&FPlatformTime::Seconds()-ReplayStart>2){
            UE_LOG(LogTemp,Display,TEXT("Nonlinear cycle replay verified %d samples, %d steps"),Samples.Num(),Samples.Last().Step);
            FPlatformMisc::RequestExit(false);
        }
    }

    void SetMode(int Which){
        CompletedCycles=0;
        if(Which==3)Which=2;
        Samples.Reset();
        Gpu.Reset();
        for(auto& P:Panels){P.Run.Reset();P.GpuPoints.Reset();}
        Live=Which!=0; Mode=Which; GpuError=false; Play=true; Phase=0;
        if(Which==1){
            for(auto& P:Panels)P.Start(Move);
        }else if(Which==2){
            FLabGpuModel Models[2];
            for(int i=0;i<2;i++){
                auto& P=Panels[i];
                LabFem::State S;
                if(!S.load(*LocalFile(TEXT("States/")+P.Key()+TEXT(".fem")),
                       *LocalFile(FString(TEXT("States/"))+Moves[Move]+TEXT(".motion")))||
                   int(S.x.size())!=P.Offset.Num()+S.off||S.poses.size()<22){
                    UE_LOG(LogTemp,Error,TEXT("Invalid nonlinear FEM input for %s"),*P.Key());
                    GpuError=true;return;
                }
                if(i==0){
                    Motion.SetNumUninitialized(int(S.poses.size()));
                    FMemory::Memcpy(Motion.GetData(),S.poses.data(),S.poses.size()*sizeof(LabFem::Pose));
                }
                Models[i]=PackGpu(S);
                P.GpuPoints.SetNumUninitialized(P.Offset.Num());
                P.GpuChest={FVector3f::ZeroVector,FQuat4f::Identity};
                for(int j=0;j<P.Offset.Num();j++)P.GpuPoints[j]=Models[i].State[2*(S.off+j)];
            }
            Gpu=MakeUnique<FLabGpu>(MoveTemp(Models[0]),MoveTemp(Models[1]));
            Submitted=0; SampleStep=0; SampleFrames=0;
            Frame=FLabGpuFrame(); Rate=0; Fps=0; Speed=1;
            Last=SampleStart=0;
            InitTime=FPlatformTime::Seconds();
            Capture(0);
            Batch=12;
            FParse::Value(FCommandLine::Get(),TEXT("FemBatch="),Batch);
            Batch=FMath::Clamp(Batch,1,64);
        }
    }
    bool Compare(int i){
        LabFem::Reader R(*LocalFile(TEXT("States/")+Panels[i].Key()+TEXT(".check")));
        std::vector<LabFem::V> X,V;
        if(!R.read(X,V)||int(X.size())*2!=Frame.State[i].Num()||V.size()!=X.size())return false;
        float DX=0,DV=0;
        int Worst=0;
        double Sum=0;
        for(int j=0;j<int(X.size());j++){
            auto Distance=[](LabFem::V A,FVector3f B){return (FVector3f(A.x,A.y,A.z)-B).Size();};
            float D=Distance(V[j],Frame.State[i][2*j+1]);
            DX=FMath::Max(DX,Distance(X[j],Frame.State[i][2*j]));
            if(D>DV){DV=D;Worst=j;}
            Sum+=D*D;
        }
        bool Ok=DX<=1.e-5f&&DV<=.01f;
        UE_LOG(LogTemp,Display,TEXT("GPU nonlinear check %s %s: %.8f mm, %.8f m/s RMS %.8f m/s node %d"),
            *Panels[i].Key(),Ok?TEXT("PASS"):TEXT("FAIL"),DX*1000,DV,FMath::Sqrt(Sum/X.size()),Worst);
        return Ok;
    }
    void NextTest(){
        if(TestIndex>=15){
            UE_LOG(LogTemp,Display,TEXT("GPU nonlinear total %d/15"),Passed);
            FPlatformMisc::RequestExit(false);return;
        }
        for(int i=0;i<2;i++){
            int k=(TestIndex+i)%15;
            Panels[i].Size=k/5;Panels[i].Design=k%5;
        }
        Reload();
        if(Ready)SetMode(2);else GpuError=true;
    }
    void TickGpu(){
        const double Now=FPlatformTime::Seconds();
        if(Last==0)Last=SampleStart=Now;
        // Throttle only when the hardware could advance faster than real time.
        // Never skip a nonlinear update or inflate its 40 us step.
        const double Elapsed=Now-Last;
        Last=Now;
        int Limit=CheckAll?20:Motion.Num()-1;
        int Steps=Play?FMath::Min(Batch,Limit-Submitted):0;
        if(Submitted<20)Steps=FMath::Min(Steps,20-Submitted);
        if(!Benchmark&&!CheckAll)Steps=FMath::Min(Steps,FMath::Max(1,int(Elapsed*25000.)));
        if(Gpu->Submit(Submitted,Steps))Submitted+=Steps;
        if(Gpu->Receive(Frame)){
            auto Pose=Motion[Frame.Step];
            for(int i=0;i<2;i++){
                auto& P=Panels[i];
                auto& X=Frame.State[i];
                if(X.Num()!=2*(LabFem::State::off+P.Offset.Num())){GpuError=true;Gpu.Reset();return;}
                P.GpuChest={FVector3f(Pose.p.x,Pose.p.y,Pose.p.z),FQuat4f(Pose.q.x,Pose.q.y,Pose.q.z,Pose.w)};
                for(int j=0;j<X.Num()/2;j++){
                    FVector3f World=X[2*j];
                    if(World.ContainsNaN()||X[2*j+1].ContainsNaN()||World.SizeSquared()>100){
                        UE_LOG(LogTemp,Error,TEXT("Nonlinear GPU divergence at step %d node %d"),Frame.Step,j);
                        GpuError=true;Gpu.Reset();return;
                    }
                    if(j>=LabFem::State::off)
                        P.GpuPoints[j-LabFem::State::off]=P.GpuChest.Q.UnrotateVector(World-P.GpuChest.P);
                }
            }
            if(Frame.Step==20&&(Benchmark||CheckAll)){
                for(int i=0;i<2&&TestIndex+i<15;i++)Passed+=Compare(i);
                if(CheckAll){TestIndex+=2;NextTest();return;}
            }
            if(Frame.Step-Samples.Last().Step>=100||Frame.Step==Limit)Capture(Frame.Step);
            if(Frame.Step==Limit&&!Benchmark){
                ReplayStart=Now;
                UE_LOG(LogTemp,Display,TEXT("GPU cycle complete: %d steps, %.6f s simulated, %.3f s wall"),
                    Frame.Step,Frame.Step*.00004,Now-InitTime);
                Gpu.Reset();
                Mode=3;Live=false;Play=true;Phase=0;Speed=1;
                return;
            }
            if(Benchmark&&FirstStep)++Surfaces;
        }
        ++SampleFrames;
        if(Now-SampleStart>=1.){
            Fps=SampleFrames/(Now-SampleStart);
            Rate=(Frame.Step-SampleStep)*.00004/(Now-SampleStart);
            SampleFrames=0;SampleStep=Frame.Step;SampleStart=Now;
        }
        if(Benchmark){
            if(!FirstStep&&Frame.Step>=100){
                StartTime=Now;FirstStep=Frame.Step;
            }
            if(FirstStep){
                ++Frames;
                if(!Captured&&Now-StartTime>=3.){
                    FScreenshotRequest::RequestScreenshot(TEXT("NonlinearGpu.png"),false,false);
                    Captured=true;
                }
                if(Now-StartTime>=8.||Frame.Step==Limit){
                    const double Wall=Now-StartTime, Sim=(Frame.Step-FirstStep)*.00004;
                    UE_LOG(LogTemp,Display,TEXT("GPU FEM benchmark wall=%.4f simulated=%.6f ratio=%.6f fps=%.1f surfaces/s=%.1f steps/s=%.1f submitted=%d completed=%d"),
                        Wall,Sim,Sim/Wall,Frames/Wall,Surfaces/Wall,(Frame.Step-FirstStep)/Wall,Submitted,Frame.Step);
                    FPlatformMisc::RequestExit(false);
                }
            }
        }
    }
};

ALabMode::ALabMode(){
    DefaultPawnClass=nullptr;
    HUDClass=ALabHUD::StaticClass();
}
void ALabHUD::BeginPlay(){
    Super::BeginPlay();
    View=MakeShared<FLabView>();
    FLabView& L=*View;
    L.Camera=GetWorld()->SpawnActor<ACameraActor>(FVector(-1000,0,0),FRotator::ZeroRotator);
    auto* C=L.Camera->GetCameraComponent();
    C->bConstrainAspectRatio=false;
    C->SetFieldOfView(10);
    C->PostProcessSettings.bOverride_AutoExposureMethod=true;
    C->PostProcessSettings.AutoExposureMethod=AEM_Manual;
    C->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure=true;
    C->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure=false;
    C->PostProcessSettings.bOverride_AutoExposureBias=true;
    C->PostProcessSettings.AutoExposureBias=-.65f;
    C->PostProcessSettings.bOverride_BloomIntensity=true;
    C->PostProcessSettings.BloomIntensity=.16f;
    PlayerOwner->bAutoManageActiveCameraTarget=false;
    PlayerOwner->SetViewTarget(L.Camera);
    PlayerOwner->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
    PlayerOwner->bShowMouseCursor=true;
    auto* Material=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/M_Studio.M_Studio"));
    if(!Material||!L.Body.Load()){UE_LOG(LogTemp,Error,TEXT("Cannot initialize native geometry"));return;}
    auto* Studio=GetWorld()->SpawnActor<AActor>();
    auto* Wall=NewObject<UProceduralMeshComponent>(Studio);
    Studio->SetRootComponent(Wall);
    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Wall->RegisterComponent();
    Wall->SetMaterial(0,Material);
    TArray<FVector> Corners;
    TArray<FVector2D> UV,Mask;
    for(int z:{-1,1})for(int y:{-1,1}){
        Corners.Add(FVector(200,y*210,z*210));
        UV.Add(FVector2D(y*2,z*2));
        Mask.Add(FVector2D(0,4));
    }
    Wall->CreateMeshSection(0,Corners,{0,1,2,2,1,3},{},UV,Mask,{},{},{},{},false);
    L.Panels[1].Design=2;
    for(auto& Panel:L.Panels){
        auto* Actor=GetWorld()->SpawnActor<AActor>();
        Panel.Mesh=NewObject<UProceduralMeshComponent>(Actor);
        Actor->SetRootComponent(Panel.Mesh);
        Panel.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Panel.Mesh->RegisterComponent();
        Panel.Mesh->SetMaterial(0,Material);
        Panel.Mesh->SetMaterial(1,Material);
        if(!Panel.Runner.Init())L.Zoom=1.6f;
    }
    L.Reload();
    if(FParse::Param(FCommandLine::Get(),TEXT("VerifyFem"))){
        const FString Root=LocalFile(TEXT("States"));
        L.Verification=Async(EAsyncExecution::Thread,[Root]{
            int Passed=0;
            for(auto Size:Sizes)for(auto Design:Designs){
                FString Key=FString(Size)+TEXT("-")+Design;
                LabFem::Check Check;
                Check.run(*(Root/Key),*(Root/TEXT("run.motion")));
                Passed+=Check.passed();
                UE_LOG(LogTemp,Display,TEXT("FEM check %s %s: %.8f mm, %.8f m/s at %d, RMS %.8f m/s"),
                    *Key,Check.passed()?TEXT("PASS"):Check.complete?TEXT("FAIL"):TEXT("INCOMPLETE"),
                    Check.position*1000,Check.velocity,int(Check.worst),Check.rms);
            }
            UE_LOG(LogTemp,Display,TEXT("FEM check total %d/15"),Passed);
        });
    }
    L.Benchmark=FParse::Param(FCommandLine::Get(),TEXT("GpuBench"));
    L.CycleTest=FParse::Param(FCommandLine::Get(),TEXT("GpuCycle"));
    L.CheckAll=FParse::Param(FCommandLine::Get(),TEXT("GpuCheck"));
    if(L.CheckAll){L.NextTest();return;}
    if(L.Ready&&!L.Verification.IsValid()){
        if(FParse::Param(FCommandLine::Get(),TEXT("NativeFem")))L.SetMode(1);
        else if(!FParse::Param(FCommandLine::Get(),TEXT("Replay")))L.SetMode(2);
    }
}
void ALabHUD::EndPlay(const EEndPlayReason::Type Reason){
    if(View&&View->Verification.IsValid())View->Verification.Wait();
    if(View)for(auto& Panel:View->Panels)if(IsValid(Panel.Mesh))Panel.Mesh->GetOwner()->Destroy();
    View.Reset();
    Super::EndPlay(Reason);
}
void ALabHUD::DrawHUD(){
    Super::DrawHUD();
    if(!View||!Canvas)return;
    auto& L=*View;
    if((L.Benchmark||L.CheckAll||(L.CycleTest&&L.Mode!=3))&&(L.GpuError||!L.Gpu||FPlatformTime::Seconds()-L.InitTime>180)){
        UE_LOG(LogTemp,Error,TEXT("GPU benchmark failed to complete"));
        FPlatformMisc::RequestExit(false);
        return;
    }
    if(L.Verification.IsValid()&&L.Verification.IsReady())FPlatformMisc::RequestExit(false);
    // The portrait is held over several strides to capture a full breath and blink.
    // Explicit phase sampling makes the recording independent of render load.
    if(FParse::Param(FCommandLine::Get(),TEXT("RunnerClip"))&&L.Mode==0){
        static int32 Frame=-12;
        if(Frame>288){FPlatformMisc::RequestExit(false);return;}
        L.Play=false;
        L.Speed=1;
        L.CompletedCycles=FMath::Max(0,Frame)/36;
        int Shot=L.CompletedCycles==0?0:L.CompletedCycles==1?1:L.CompletedCycles<7?2:0;
        L.Phase=FMath::Max(0,Frame)%36/36.f;
        L.Yaw=Shot==2?-12.f:Shot==1?83.f:-28.f;
        L.Zoom=Shot==2?.695f:.338f;
        if(Frame>0)FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Rin%03d.png"),Frame-1),false,false);
        ++Frame;
    }
    // Reproducible replay poses for checking the contact, flight and portrait views.
    if(FParse::Param(FCommandLine::Get(),TEXT("RunnerShots"))&&L.Mode==0){
        static int32 TestFrame=0;
        L.Play=false;
        int32 Index=TestFrame/16;
        if(Index>=5){FPlatformMisc::RequestExit(false);return;}
        L.Phase=Index==4?.16f:.03f+.17f*Index;
        L.Yaw=Index==4?-9:Index==3?85:-26;
        L.Zoom=Index==4?.73f:.338f;
        if(TestFrame%16==13)FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Runner%d.png"),Index),false,false);
        ++TestFrame;
    }
    static int32 ScreenshotFrame=0;
    if(FParse::Param(FCommandLine::Get(),TEXT("LabShot"))){
        ++ScreenshotFrame;
        if(ScreenshotFrame==75)FScreenshotRequest::RequestScreenshot(TEXT("NativeLab.png"),false,false);
        if(ScreenshotFrame>=100&&(L.Mode!=1||L.Panels[0].Run->Failed||L.Panels[1].Run->Failed||
            (L.Panels[0].Run->Steps>=20&&L.Panels[1].Run->Steps>=20)))FPlatformMisc::RequestExit(false);
    }
    if(!L.Ready){DrawText(TEXT("Mesh load failed. Run Unreal/mesh.py"),FLinearColor::Red,32,32);return;}
    float Scale=FMath::Min(Canvas->SizeX/1400.f,Canvas->SizeY/760.f);
    if(Scale<=0)return;
    float W=Canvas->SizeX/Scale,H=Canvas->SizeY/Scale;
    float X=-1,Y=-1;
    PlayerOwner->GetMousePosition(X,Y); X/=Scale;Y/=Scale;
    bool Press=PlayerOwner->WasInputKeyJustPressed(EKeys::LeftMouseButton);
    bool Held=PlayerOwner->IsInputKeyDown(EKeys::LeftMouseButton);
    FLinearColor Ink(.006f,.012f,.022f),Accent(.16f,.96f,.79f),White(.86f,.93f,1),Muted(.48f,.63f,.73f);
    auto Box=[&](float A,float B,float D,float E,FLinearColor Color){DrawRect(Color,A*Scale,B*Scale,D*Scale,E*Scale);};
    auto Text=[&](FString Str,float A,float B,FLinearColor Color,float Size=1.25f){
        DrawText(Str,Color,A*Scale,B*Scale,GEngine->GetMediumFont(),Size*Scale);
    };
    auto Button=[&](FString Str,float A,float B,float D,bool On=false){
        bool Hover=X>=A&&X<A+D&&Y>=B&&Y<B+38;
        Box(A,B,D,38,On?Accent:Hover?FLinearColor(.10f,.18f,.23f):FLinearColor(.021f,.038f,.058f));
        Text(Str,A+12,B+8,On?Ink:White);
        return Hover&&Press;
    };
    Box(0,64,W,61,FLinearColor(.009f,.017f,.029f));
    Box(0,0,W,64,Ink);Box(W/2-1,64,2,H-138,Ink);
    Text(TEXT("evolved"),25,14,White,1.85f); Text(TEXT("bra"),134,14,Accent,1.85f);
    if(Button(TEXT("全身"),221,13,92,L.Zoom<.5f))L.Zoom=.338f;
    if(Button(TEXT("上半身"),322,13,105,L.Zoom>=.5f))L.Zoom=.73f;
    if(Button(TEXT("硬さ解析"),W-428,13,118,L.Heat))L.Heat=!L.Heat;
    if(Button(TEXT("胴を固定"),W-297,13,118,L.Fixed))L.Fixed=!L.Fixed;
    if(Button(L.Mode==3?TEXT("GPU 再計算"):TEXT("GPU FEM"),W-826,13,124,L.Mode==2))L.SetMode(2);
    if(Button(TEXT("CPU FEM"),W-692,13,124,L.Mode==1))L.SetMode(1);
    if(Button(TEXT("記録再生"),W-558,13,118,L.Mode==0))L.SetMode(0);
    if(Button(TEXT("リセット"),W-166,13,142))L.SetMode(L.Mode);
    bool Change=false;
    for(int i=0;i<2;i++){
        auto& Panel=L.Panels[i];
        float A=W*(i+.5f)/2;
        Text(i?TEXT("B"):TEXT("A"),A-223,82,Accent,1.7f);
        if(Button(FString(Labels[Panel.Design])+TEXT("   >"),A-176,79,232)){
            Panel.Design=(Panel.Design+1)%5;Change=true;
        }
        if(Button(FString(Volumes[Panel.Size])+TEXT("   >"),A+68,79,144)){
            Panel.Size=(Panel.Size+1)%3; Change=true;
        }
    }
    bool Limited=L.Panels[0].Size||L.Panels[1].Size;
    if(Limited)L.Move=0;
    Box(0,H-74,W,74,Ink);
    if(Button(FString(Actions[L.Move])+(Limited?TEXT(""):TEXT("   >")),22,H-56,153)&&!Limited){
        L.Move=(L.Move+1)%6;Change=true;
    }
    if(Change){L.Reload();if(L.Ready)L.SetMode(L.Mode);return;}
    if(Button(L.Play?TEXT("一時停止"):TEXT("再生"),187,H-56,115)||PlayerOwner->WasInputKeyJustPressed(EKeys::SpaceBar))L.Play=!L.Play;
    if(Button(L.Live?(L.Mode==1?TEXT("CPU"):TEXT("GPU")):L.Speed==1?TEXT("x 1"):TEXT("x 0.25"),315,H-56,95)&&!L.Live)L.Speed=L.Speed==1?.25f:1;
    if(Button(TEXT("正面"),422,H-56,80)){L.Yaw=0;L.Pitch=0;}
    if(Button(TEXT("側面"),514,H-56,80)){L.Yaw=90;L.Pitch=0;}
    if(Button(TEXT("背面"),606,H-56,80)){L.Yaw=180;L.Pitch=0;}
    if(Press){L.Dragging=Y>120&&Y<H-155;L.Seeking=!L.Live&&Y>H-66&&X>=710&&X<W-265;}
    if(!Held){L.Dragging=false;L.Seeking=false;}
    if(L.Dragging&&!Press){L.Yaw+=(X-L.LastX)*.45f;L.Pitch=FMath::Clamp(L.Pitch+(Y-L.LastY)*.35f,-70.f,70.f);}
    L.LastX=X;L.LastY=Y;
    L.Zoom=FMath::Clamp(L.Zoom+PlayerOwner->GetInputAnalogKeyState(EKeys::MouseWheelAxis)*.055f,.22f,2.4f);
    if(!L.Live){
        if(L.Seeking){L.Phase=FMath::Clamp((X-710)/(W-975),0.f,1.f);L.Play=false;}
        else if(L.Play){
            float Duration=L.Mode==3?L.Samples.Last().Step*.00004f:L.Panels[0].Stats[0];
            float Next=L.Phase+GetWorld()->GetDeltaSeconds()*L.Speed/Duration;
            L.CompletedCycles+=FMath::FloorToInt(Next);
            L.Phase=FMath::Frac(Next);
        }
        if(L.Mode==3)L.Replay();
        Box(710,H-39,W-975,5,Muted);Box(710,H-39,(W-975)*L.Phase,5,Accent);
        Box(705+(W-975)*L.Phase,H-44,14,15,Accent);
    }else if(L.Mode==2){
        if(L.Gpu)L.TickGpu();
        if(L.CheckAll)return;
        if(L.GpuError)Text(TEXT("GPU FEM エラー / ログを確認"),708,H-48,FLinearColor::Red);
        else if(!L.Fps)Text(TEXT("GPU 計測中   /   40 µs"),708,H-48,Accent);
        else Text(FString::Printf(TEXT("GPU   %.0f FPS    実時間比 %.4f ×    40 µs"),L.Fps,L.Rate),708,H-48,Accent);
    }else Text(TEXT("着用後の初期状態から計算中  /  40 µs 刻み"),708,H-48,Accent);
    Text(TEXT("ドラッグで回転 • ホイールで拡大"),W-246,H-46,Muted,1.f);
    float Width=174.9773f;
    if(L.Mode==1){
        // Publish snapshots together so A and B always represent the same instant.
        bool Ready=true;
        for(auto& Panel:L.Panels){
            auto& Task=Panel.Run->Task;
            if(Task.IsValid()&&!Task.IsReady())Ready=false;
        }
        if(Ready)for(auto& Panel:L.Panels)Panel.Run->Pump(L.Play,Panel.Offset.Num());
    }
    for(int i=0;i<2;i++){
        auto& Panel=L.Panels[i];
        float Gait=L.Phase;
        if(L.Mode==2)Gait=float(L.Frame.Step)/FMath::Max(1,L.Motion.Num()-1);
        if(L.Mode==1&&Panel.Run)Gait=Panel.Run->Steps*.00004f/Panel.Stats[0];
        Panel.Update(L.Body,L.Phase,L.Fixed,L.Heat,FRotator(L.Pitch,L.Yaw,0),L.Zoom*FMath::Min(1.02f,Width*H/W*.0094f),Width,i?1:-1,Gait,(L.CompletedCycles+Gait)*Panel.Stats[0],L.Move);
        float A=W*(i+.5f)/2;
        const auto& S=Panel.Stats;
        FString Line;
        if(L.Mode==2){
            Line=FString::Printf(TEXT("非線形 GPU FEM   %d steps    %.2f ms    %d 節点"),L.Frame.Step,L.Frame.Step*.04,Panel.Offset.Num()+LabFem::State::off);
        }else if(L.Mode==3){
            Line=FString::Printf(TEXT("GPU 計算結果の再生    ×%.2f     %.3f / %.3f s"),L.Speed,L.Phase*L.Samples.Last().Step*.00004,L.Samples.Last().Step*.00004);
        }else if(Panel.Run){
            if(Panel.Run->Failed)Line=TEXT("FEM 入力の不足または計算エラー  /  prepare.py を確認");
            else if(!Panel.Run->Points.Num())Line=TEXT("FEM 初期状態を読み込み中");
            else Line=FString::Printf(TEXT("CPU FEM    %d steps     %.2f ms"),Panel.Run->Steps,Panel.Run->Steps*.04);
        }else if(Panel.Design){
            Line=FString::Printf(TEXT("揺れ  %+.1f%%      負荷  %+.1f%%      肩  %.2f kPa      きつさ  %.2f"),-S[1],-S[2],S[3],S[4]);
        }else Line=FString::Printf(TEXT("揺れ     左右 %.1f     上下 %.1f     前後 %.1f mm"),S[5],S[6],S[7]);
        Box(A-290,H-141,580,48,Ink);Box(A-290,H-141,3,48,i?Accent:FLinearColor(.54f,.42f,1));Text(Line,A-268,H-128,White);
        if(L.Heat){
            Text(TEXT("MPa"),A-242,140,Muted);
            for(int j=0;j<6;j++){
                Box(A-180+64*j,138,59,5,FLinearColor::FromSRGBColor(Palette[j]));
                Text(TArray<FString>{TEXT("≤0.3"),TEXT("≤0.9"),TEXT("≤1.45"),TEXT("≤2.0"),TEXT("≤2.8"),TEXT(">2.8")}[j],A-180+64*j,147,White,1.f);
            }
        }
    }
}





