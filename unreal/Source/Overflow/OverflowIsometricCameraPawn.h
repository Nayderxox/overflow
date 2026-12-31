#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "OverflowIsometricCameraPawn.generated.h"

class USpringArmComponent;
class UCameraComponent;

UCLASS()
class OVERFLOW_API AOverflowIsometricCameraPawn : public APawn
{
    GENERATED_BODY()

public:
    AOverflowIsometricCameraPawn();

    UFUNCTION(BlueprintCallable, Category = "Overflow|Camera")
    void AdjustZoom(float DeltaArmLength);

    UFUNCTION(BlueprintCallable, Category = "Overflow|Camera")
    void PanCamera(FVector2D InputAxis, float DeltaSeconds);

    UFUNCTION(BlueprintCallable, Category = "Overflow|Camera")
    void RotateCamera90(bool bClockwise);

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
    USpringArmComponent* SpringArm;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
    UCameraComponent* Camera;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
    float MinArmLength = 800.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
    float MaxArmLength = 4200.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
    float PanSpeedCmPerSec = 1800.0f;
};
