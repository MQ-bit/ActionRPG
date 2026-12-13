// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARPlainMovementComponent.h"

UARPlainMovementComponent::UARPlainMovementComponent()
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
	bCanWalkOffLedgesWhenCrouching = Engine->bCanWalkOffLedgesWhenCrouching;
	NavAgentProps.bCanCrouch = Engine->GetNavAgentPropertiesRef().bCanCrouch;
	NavMovementProperties.bUseAccelerationForPaths = Engine->UseAccelerationForPathFollowing();
	SetCrouchedHalfHeight(Engine->GetCrouchedHalfHeight());
}

// Each override skips the GASP level on purpose: that level overwrites RotationRate (mode change) and MaxWalkSpeed (every walking step).

void UARPlainMovementComponent::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
	UCharacterMovementComponent::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
}

void UARPlainMovementComponent::PhysWalking(float DeltaTime, int32 Iterations)
{
	UCharacterMovementComponent::PhysWalking(DeltaTime, Iterations);
}

void UARPlainMovementComponent::PhysNavWalking(float DeltaTime, int32 Iterations)
{
	UCharacterMovementComponent::PhysNavWalking(DeltaTime, Iterations);
}
