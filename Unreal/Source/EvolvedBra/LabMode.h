#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "LabMode.generated.h"

UCLASS()
class ALabMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    ALabMode();
    UFUNCTION(BlueprintCallable, Category="Runner")
    static bool BakeRunner();
};

UCLASS()
class ALabHUD : public AHUD
{
    GENERATED_BODY()
public:
    virtual void BeginPlay() override;
    virtual void DrawHUD() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    TSharedPtr<struct FLabView> View;
};
