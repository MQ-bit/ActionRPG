// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/GASPCharacterMovementComponent.h"
#include "ARCharacterMovementComponent.generated.h"

/**
 * The GASP movement component with a switch. Off (the default): its gait rules and retuned defaults are skipped, so MaxWalkSpeed,
 * RotationRate, the rotation flags and the engine's default tuning behave as on a plain UCharacterMovementComponent. AGASPCharacter
 * requires a UGASPCharacterMovementComponent, so characters without GASP locomotion (enemies) run it this way. On: the GASP rules
 * drive speed (MovementSettings per gait) and rotation.
 */
UCLASS()
class ACTIONROGUELIKE_API UARCharacterMovementComponent : public UGASPCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UARCharacterMovementComponent();

	bool UsesGaspLocomotion() const { return bGaspLocomotion; }

	/**
	 * Limits the ground speed until set back to 0. Use it for a temporary slow-down instead of writing MaxWalkSpeed: GASP locomotion
	 * rewrites MaxWalkSpeed on every walking step.
	 */
	void SetWalkSpeedCap(float CapCmPerSecond) { WalkSpeedCap = CapCmPerSecond; }

	virtual float GetMaxSpeed() const override;

protected:
	UPROPERTY(EditDefaultsOnly, Category = "GASP")
	bool bGaspLocomotion = false;

	float WalkSpeedCap = 0.f;

	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;
	virtual void PhysWalking(float DeltaTime, int32 Iterations) override;
	virtual void PhysNavWalking(float DeltaTime, int32 Iterations) override;
	virtual void UpdateRotationMode() override;
};
