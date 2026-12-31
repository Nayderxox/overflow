#include "OverflowSimSubsystem.h"

void UOverflowSimSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    SimHandle = overflow_create(2026ULL, 1);
    TimeAccumulatorMin = 0.0;
}

void UOverflowSimSubsystem::Deinitialize()
{
    if (SimHandle)
    {
        overflow_destroy(SimHandle);
        SimHandle = nullptr;
    }
    Super::Deinitialize();
}

void UOverflowSimSubsystem::AdvanceFixedStep(float DeltaSeconds, double SimMinutesPerRealSecond)
{
    if (!SimHandle || DeltaSeconds <= 0.0f)
    {
        return;
    }
    constexpr double kFixedStepMin = 2.0;
    TimeAccumulatorMin += static_cast<double>(DeltaSeconds) * SimMinutesPerRealSecond;
    bool bStepped = false;
    while (TimeAccumulatorMin >= kFixedStepMin)
    {
        overflow_step(SimHandle, kFixedStepMin);
        TimeAccumulatorMin -= kFixedStepMin;
        bStepped = true;
    }
    if (bStepped)
    {
        OnSnapshotUpdated.Broadcast(GetSnapshotJson());
    }
}

void UOverflowSimSubsystem::StepSimulation(double DeltaMinutes)
{
    if (SimHandle)
    {
        overflow_step(SimHandle, DeltaMinutes);
        OnSnapshotUpdated.Broadcast(GetSnapshotJson());
    }
}

void UOverflowSimSubsystem::SetAutopilotEnabled(bool bEnabled)
{
    if (SimHandle)
    {
        overflow_set_autopilot(SimHandle, bEnabled ? 1 : 0);
    }
}

void UOverflowSimSubsystem::TriggerSurge(double AmplitudePerHr, double SigmaMin)
{
    if (SimHandle)
    {
        overflow_trigger_surge(SimHandle, AmplitudePerHr, SigmaMin);
    }
}

FString UOverflowSimSubsystem::ExecuteCommandJson(const FString& CommandJson)
{
    if (!SimHandle)
    {
        return TEXT("{\"ok\":false,\"error\":\"uninitialized\"}");
    }
    const char* Result = overflow_command_json(SimHandle, TCHAR_TO_UTF8(*CommandJson));
    return UTF8_TO_TCHAR(Result ? Result : "{}");
}

FString UOverflowSimSubsystem::GetSnapshotJson()
{
    if (!SimHandle)
    {
        return TEXT("{}");
    }
    const char* Result = overflow_snapshot_json(SimHandle);
    return UTF8_TO_TCHAR(Result ? Result : "{}");
}

FString UOverflowSimSubsystem::RunBenchmarkJson(int64 Seed, double DurationHours)
{
    const char* Result = overflow_run_benchmark_json(static_cast<uint64_t>(Seed), DurationHours);
    return UTF8_TO_TCHAR(Result ? Result : "{}");
}
