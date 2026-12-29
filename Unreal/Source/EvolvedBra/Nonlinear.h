#pragma once
#include "Fem.h"
#include "LabGpu.h"

// Keep floats as raw words. Integer indices must never pass through an FP unit.
inline FLabGpuModel PackGpu(const LabFem::State& S)
{
    static_assert(sizeof(LabFem::V)==12 && sizeof(LabFem::Pose)==52);
    FLabGpuModel Out;
    auto& T=Out.Table;
    const int32 Count=int32(S.x.size()), H=int32(S.hex.size());
    T.Reserve(10000000);
    T.SetNumZeroed(48);
    T[0]=Count; T[1]=H; T[2]=S.quad.size(); T[3]=S.edges.size();
    T[4]=S.idx.size(); T[5]=S.strap.size(); T[6]=S.back.size();
    T[7]=S.gir.size()/2;
    if(!S.shape.empty()){T[8]=S.shape[0];T[9]=S.shape[1];}
    auto Block=[&](int Field,const auto& A){
        int32 Words=int32(A.size()*sizeof(A[0])/4);
        int32 Start=T.AddUninitialized(Words);
        T[Field]=Start;
        if(Words)FMemory::Memcpy(T.GetData()+Start,A.data(),Words*4);
    };
    Block(10,S.mass); Block(11,S.fixed); Block(12,S.hex);
    // Corner-major gradient blocks give adjacent lanes consecutive reads.
    int32 G=T.AddUninitialized(H*64*3);
    T[13]=G;
    for(int e=0;e<H;e++)for(int a=0;a<8;a++)for(int q=0;q<8;q++)
        FMemory::Memcpy(T.GetData()+G+3*((a*H+e)*8+q),&S.grad[e*64+8*q+a],12);
    Block(14,S.weight); Block(15,S.mat); Block(16,S.fiber);
    Block(17,S.quad); Block(18,S.dg); Block(19,S.qweight);
    Block(20,S.qm); Block(21,S.comp); Block(22,S.pre);
    Block(23,S.edges); Block(24,S.spring); Block(25,S.idx); Block(26,S.area);
    Block(27,S.strap); Block(28,S.side); Block(29,S.center); Block(30,S.axis);
    Block(31,S.back); Block(32,S.backArea); Block(33,S.radii); Block(34,S.param);
    Block(35,S.poses); Block(36,S.gir); Block(37,S.girv); Block(39,S.x0);
    // Slot-major incidence list: no float atomics for the hexahedra or membranes.
    TArray<int32> Degree;
    Degree.SetNumZeroed(Count);
    int32 Max=0;
    auto Visit=[&](auto Fn){
        int32 Slot=0;
        for(const auto& Cell:S.hex)for(int I:Cell)Fn(I,Slot++);
        for(const auto& Cell:S.quad)for(int I:Cell)Fn(I,Slot++);
    };
    Visit([&](int I,int){Max=FMath::Max(Max,++Degree[I]);});
    int32 Slots=T.AddUninitialized(Count*Max);
    T[38]=Slots;T[40]=Max;
    FMemory::Memset(T.GetData()+Slots,255,Count*Max*4);
    Visit([&](int I,int Slot){T[Slots+I+(--Degree[I])*Count]=Slot;});
    Out.State.SetNumZeroed(Count*2);
    for(int i=0;i<Count;i++){
        auto X=S.x[i];
        Out.State[2*i]=FVector3f(X.x,X.y,X.z);
    }
    const int32 Near=40000+Count*3,Stick=Near+T[4],Output=Stick+T[5]*3;
    Out.Scratch.SetNumZeroed(Output+T[4]+2*T[5]+T[6]);
    for(int i=0;i<int(S.nearest.size());i++)
        Out.Scratch[Near+i]=S.off+S.nearest[i][0]+S.nx*S.nearest[i][1];
    if(!S.stick.empty())FMemory::Memcpy(Out.Scratch.GetData()+Stick,S.stick.data(),S.stick.size()*12);
    return Out;
}
