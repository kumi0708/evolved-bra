#pragma once
#include "CoreMinimal.h"

struct FLabGpuModel
{
    TArray<uint32> Table, Scratch;
    TArray<FVector3f> State;
};

struct FLabGpuFrame
{
    TArray<FVector3f> State[2];
    int32 Step=0;
};

class LABCOMPUTE_API FLabGpu
{
    struct FResources;
    TSharedPtr<FResources,ESPMode::ThreadSafe> Data;
public:
    explicit FLabGpu(FLabGpuModel&& A,FLabGpuModel&& B);
    bool Submit(int32 Start,int32 Steps);
    bool Receive(FLabGpuFrame& Frame);
};
