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
    SpringArm->SetRelativeRotation(FRotator(-48.0f, 45.0f, 0.0f));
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
