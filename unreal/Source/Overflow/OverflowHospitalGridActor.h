#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OverflowHospitalGridActor.generated.h"

class UInstancedStaticMeshComponent;

UCLASS()
class OVERFLOW_API AOverflowHospitalGridActor : public AActor
{
    GENERATED_BODY()

public:
    AOverflowHospitalGridActor();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Overflow|Grid")
    int32 GridWidth = 32;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Overflow|Grid")
    int32 GridHeight = 20;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Overflow|Grid")
    float TileSizeCm = 150.0f;

    UFUNCTION(BlueprintCallable, Category = "Overflow|Grid")
    void RebuildGridInstances();

protected:
    virtual void BeginPlay() override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Overflow|Grid")
    UInstancedStaticMeshComponent* FloorInstances;
};
