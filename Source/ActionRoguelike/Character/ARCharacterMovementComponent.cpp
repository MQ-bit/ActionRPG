// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARCharacterMovementComponent.h"

UARCharacterMovementComponent::UARCharacterMovementComponent()
{
	// The GASP constructor retunes these (acceleration 800, braking 1500, friction 5, ...). A Blueprint stores only what differs from
	// the defaults, so every value left alone there would silently become the GASP one: put the engine defaults back.
	const UCharacterMovementComponent* Engine = GetDefault<UCharacterMovementComponent>();
	bRunPhysicsWithNoController = Engine->bRunPhysicsWithNoController;
	bNetworkAlwaysReplicateTransformUpdateTimestamp = Engine->bNetworkAlwaysReplicateTransformUpdateTimestamp;
	RotationRate = Engine->RotationRate;
	BrakingFrictionFactor = Engine->BrakingFrictionFactor;
	BrakingFriction = Engine->BrakingFriction;
	BrakingDecelerationWalking = Engine->BrakingDecelerationWalking;
	GroundFriction = Engine->GroundFriction;
	MinAnalogWalkSpeed = Engine->MinAnalogWalkSpeed;
	MaxWalkSpeed = Engine->MaxWalkSpeed;
	MaxAcceleration = Engine->MaxAcceleration;
	PerchRadiusThreshold = Engine->PerchRadiusThreshold;
	bUseFlatBaseForFloorChecks = Engine->bUseFlatBaseForFloorChecks;
	bUseSeparateBrakingFriction = Engine->bUseSeparateBrakingFriction;
	// Not the engine default: a crouched character stopped at a ledge, perched with half its body over the drop.
	bCanWalkOffLedgesWhenCrouching = true;
	NavAgentProps.bCanCrouch = Engine->GetNavAgentPropertiesRef().bCanCrouch;
	NavMovementProperties.bUseAccelerationForPaths = Engine->UseAccelerationForPathFollowing();
	SetCrouchedHalfHeight(Engine->GetCrouchedHalfHeight());
}

float UARCharacterMovementComponent::GetMaxSpeed() const
{
	const float Speed = Super::GetMaxSpeed();
	return (WalkSpeedCap > 0.f && IsMovingOnGround()) ? FMath::Min(Speed, WalkSpeedCap) : Speed;
}

void UARCharacterMovementComponent::SetSlidePhase(EARSlidePhase Phase, float DecelerationCmPerSecondSquared)
{
	const bool bHadSlideBraking = SlideDeceleration > 0.f;
	SlidePhase = Phase;
	SlideDeceleration = Phase == EARSlidePhase::None ? 0.f : FMath::Max(0.f, DecelerationCmPerSecondSquared);
	const bool bUseSlideBraking = SlideDeceleration > 0.f;
	if (bUseSlideBraking == bHadSlideBraking)
	{
		return;
	}
	if (bUseSlideBraking)
	{
		bSeparateBrakingFrictionBeforeSlide = bUseSeparateBrakingFriction;
		BrakingFrictionBeforeSlide = BrakingFriction;
	}
	// Ground friction brakes in proportion to the speed and would stop the glide within a few steps.
	bUseSeparateBrakingFriction = bUseSlideBraking || bSeparateBrakingFrictionBeforeSlide;
	BrakingFriction = bUseSlideBraking ? 0.f : BrakingFrictionBeforeSlide;
}

void UARCharacterMovementComponent::CopyMovementSettings(const FGameplayTag& FromStance, const FGameplayTag& ToStance)
{
	if (const FGaitSettings* Settings = MovementSettings.Find(FromStance))
	{
		SetMovementSettings(ToStance, FGaitSettings(*Settings));
	}
}

float UARCharacterMovementComponent::GetMaxBrakingDeceleration() const
{
	return SlideDeceleration > 0.f ? SlideDeceleration : Super::GetMaxBrakingDeceleration();
}

// With GASP locomotion off each override skips the GASP level on purpose: that level overwrites RotationRate (mode change), MaxWalkSpeed
// (every walking step) and the rotation flags.

void UARCharacterMovementComponent::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
	if (bGaspLocomotion)
	{
		Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
		return;
	}
	UCharacterMovementComponent::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
}

void UARCharacterMovementComponent::PhysWalking(float DeltaTime, int32 Iterations)
{
	if (bGaspLocomotion)
	{
		Super::PhysWalking(DeltaTime, Iterations);
		return;
	}
	UCharacterMovementComponent::PhysWalking(DeltaTime, Iterations);
}

void UARCharacterMovementComponent::PhysNavWalking(float DeltaTime, int32 Iterations)
{
	if (bGaspLocomotion)
	{
		Super::PhysNavWalking(DeltaTime, Iterations);
		return;
	}
	UCharacterMovementComponent::PhysNavWalking(DeltaTime, Iterations);
}

void UARCharacterMovementComponent::UpdateRotationMode()
{
	if (bGaspLocomotion)
	{
		Super::UpdateRotationMode();
	}
}
