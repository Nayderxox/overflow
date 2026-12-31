#include "OverflowIsometricCameraPawn.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"

AOverflowIsometricCameraPawn::AOverflowIsometricCameraPawn()
{
    PrimaryActorTick.bCanEverTick = false;

    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
    SpringArm->SetupAttachment(RootComponent);
    SpringArm->TargetArmLength = 2400.0f;
    SpringArm->SetRelativeRotation(FRotator(-35.264f, 45.0f, 0.0f));
    SpringArm->bDoCollisionTest = false;

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
}

void AOverflowIsometricCameraPawn::AdjustZoom(float DeltaArmLength)
{
    if (SpringArm)
    {
        SpringArm->TargetArmLength = FMath::Clamp(
            SpringArm->TargetArmLength + DeltaArmLength,
            MinArmLength,
            MaxArmLength
        );
    }
}

void AOverflowIsometricCameraPawn::PanCamera(FVector2D InputAxis, float DeltaSeconds)
{
    if (!SpringArm || InputAxis.IsNearlyZero())
    {
        return;
    }
    const FRotator YawOnly(0.0f, SpringArm->GetRelativeRotation().Yaw, 0.0f);
    const FVector Forward = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::X);
    const FVector Right = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::Y);
    const FVector Delta = (Forward * InputAxis.Y + Right * InputAxis.X) * PanSpeedCmPerSec * DeltaSeconds;
    AddActorWorldOffset(Delta, false);
}

void AOverflowIsometricCameraPawn::RotateCamera90(bool bClockwise)
{
    if (!SpringArm)
    {
        return;
    }
    FRotator Rot = SpringArm->GetRelativeRotation();
    Rot.Yaw = FMath::UnwindDegrees(Rot.Yaw + (bClockwise ? 90.0f : -90.0f));
    SpringArm->SetRelativeRotation(Rot);
}
