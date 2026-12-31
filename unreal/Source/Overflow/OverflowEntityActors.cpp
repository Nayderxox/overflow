#include "OverflowEntityActors.h"

AOverflowPatientActor::AOverflowPatientActor()
{
    PrimaryActorTick.bCanEverTick = false;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("PatientRoot"));
}

AOverflowStaffActor::AOverflowStaffActor()
{
    PrimaryActorTick.bCanEverTick = false;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("StaffRoot"));
}
