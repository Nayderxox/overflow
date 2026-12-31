#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OverflowEntityActors.generated.h"

UCLASS()
class OVERFLOW_API AOverflowPatientActor : public AActor
{
    GENERATED_BODY()

public:
    AOverflowPatientActor();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Overflow|Entity")
    int32 PatientId = -1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Overflow|Entity")
    int32 News2Score = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Overflow|Entity")
    FString Pathology = TEXT("STABLE_OBSERVATION");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Overflow|Entity")
    bool bAutomationBiasMiss = false;
};

UCLASS()
class OVERFLOW_API AOverflowStaffActor : public AActor
{
    GENERATED_BODY()

public:
    AOverflowStaffActor();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Overflow|Entity")
    int32 StaffId = -1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Overflow|Entity")
    FString Role = TEXT("CLINICIAN");
};
