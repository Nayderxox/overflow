#include "OverflowHospitalGridActor.h"
#include "Components/InstancedStaticMeshComponent.h"

AOverflowHospitalGridActor::AOverflowHospitalGridActor()
{
    PrimaryActorTick.bCanEverTick = false;
    FloorInstances = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("FloorInstances"));
    RootComponent = FloorInstances;
}

void AOverflowHospitalGridActor::BeginPlay()
{
    Super::BeginPlay();
    RebuildGridInstances();
}

void AOverflowHospitalGridActor::RebuildGridInstances()
{
    if (!FloorInstances)
    {
        return;
    }
    FloorInstances->ClearInstances();
    for (int32 Y = 0; Y < GridHeight; ++Y)
    {
        for (int32 X = 0; X < GridWidth; ++X)
        {
            const FVector Loc(X * TileSizeCm, Y * TileSizeCm, 0.0f);
            FloorInstances->AddInstance(FTransform(Loc));
        }
    }
}
