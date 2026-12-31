#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "overflow/c_api.h"
#include "OverflowSimSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnOverflowSnapshotUpdated, const FString&, SnapshotJson);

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

    UPROPERTY(BlueprintAssignable, Category = "Overflow|Sim")
    FOnOverflowSnapshotUpdated OnSnapshotUpdated;

    UFUNCTION(BlueprintCallable, Category = "Overflow|Sim")
    void AdvanceFixedStep(float DeltaSeconds, double SimMinutesPerRealSecond = 2.0);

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
    double TimeAccumulatorMin = 0.0;
};
