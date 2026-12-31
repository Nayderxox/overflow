#include "OverflowHospitalGridActor.h"
#include "Components/InstancedStaticMeshComponent.h"

AOverflowHospitalGridActor::AOverflowHospitalGridActor()
{
    PrimaryActorTick.bCanEverTick = false;
    FloorInstances = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("FloorInstances"));
    RootComponent = FloorInstances;

    WallInstances = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("WallInstances"));
    WallInstances->SetupAttachment(RootComponent);
}

void AOverflowHospitalGridActor::BeginPlay()
{
    Super::BeginPlay();
    RebuildGridInstances();
}

bool AOverflowHospitalGridActor::IsUclhWallTile(int32 X, int32 Y)
{
    if (X <= 0 || X >= 31 || Y <= 0 || Y >= 19)
    {
        return true;
    }
    if (Y == 8 && X >= 1 && X <= 30 && X != 5 && X != 14 && X != 22 && X != 28)
    {
        return true;
    }
    if (Y == 11 && X >= 1 && X <= 30 && X != 6 && X != 13 && X != 21 && X != 28)
    {
        return true;
    }
    if (Y >= 2 && Y <= 6 && (X == 9 || X == 19))
    {
        return true;
    }
    if (Y >= 13 && Y <= 17 && (X == 8 || X == 17 || X == 25))
    {
        return true;
    }
    return false;
}

void AOverflowHospitalGridActor::RebuildGridInstances()
{
    if (!FloorInstances || !WallInstances)
    {
        return;
    }
    FloorInstances->ClearInstances();
    WallInstances->ClearInstances();
    for (int32 Y = 0; Y < GridHeight; ++Y)
    {
        for (int32 X = 0; X < GridWidth; ++X)
        {
            const FVector FloorLoc(X * TileSizeCm, Y * TileSizeCm, 0.0f);
            FloorInstances->AddInstance(FTransform(FloorLoc));
            if (IsUclhWallTile(X, Y))
            {
                const FVector WallLoc(X * TileSizeCm, Y * TileSizeCm, WallHeightCm * 0.5f);
                WallInstances->AddInstance(FTransform(WallLoc));
            }
        }
    }
}
