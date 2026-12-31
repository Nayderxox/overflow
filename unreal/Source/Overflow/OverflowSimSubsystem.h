#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "overflow/c_api.h"
#include "OverflowSimSubsystem.generated.h"

/**
 * Thin UE5.5 GameInstanceSubsystem wrapping the pure C++20 overflow_core C ABI.
 * Zero simulation math is duplicated in Unreal.
 */
UCLASS()
class OVERFLOW_API UOverflowSimSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    UFUNCTION(BlueprintCallable, Category = "Overflow|Sim")
    void StepSimulation(double DeltaMinutes);

    UFUNCTION(BlueprintCallable, Category = "Overflow|Sim")
    void SetAutopilotEnabled(bool bEnabled);

    UFUNCTION(BlueprintCallable, Category = "Overflow|Sim")
    void TriggerSurge(double AmplitudePerHr, double SigmaMin);

    UFUNCTION(BlueprintCallable, Category = "Overflow|Sim")
    FString ExecuteCommandJson(const FString& CommandJson);

    UFUNCTION(BlueprintCallable, Category = "Overflow|Sim")
    FString GetSnapshotJson();

    UFUNCTION(BlueprintCallable, Category = "Overflow|Sim")
    FString RunBenchmarkJson(int64 Seed, double DurationHours);

private:
    overflow_sim_handle* SimHandle = nullptr;
};
