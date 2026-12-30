// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/GASPCharacterMovementComponent.h"
#include "ARCharacterMovementComponent.generated.h"

/** Only GASP stance slides use these phases. Root-motion slides follow the montage. */
enum class EARSlidePhase : uint8
{
	None,
	Glide,
	GetUp
};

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

	/** Slows a run so that it is down to EndSpeed (cm/s) after LeftCm. For the next walking step only: call it every frame. */
	void BrakeOver(float LeftCm, float EndSpeed);

	/** Limits the ground speed whenever this stance is on, apart from SetWalkSpeedCap: neither undoes the other. One stance only. */
	void SetStanceSpeedCap(const FGameplayTag& Stance, float CapCmPerSecond)
	{
		CappedStance = Stance;
		StanceSpeedCap = CapCmPerSecond;
	}

	/**
	 * Slide: outside None the body brakes by this constant deceleration (cm/s2) and without friction, so it glides to a stop
	 * instead of stopping like a walk; None (or a deceleration of 0) restores the normal braking. Motion matching predicts the path from the same values.
	 */
	void SetSlidePhase(EARSlidePhase Phase, float DecelerationCmPerSecondSquared = 0.f);
	EARSlidePhase GetSlidePhase() const { return SlidePhase; }

	/** Falling, but no lower for a while: caught between two walls, too narrow a gap for the capsule. */
	bool IsWedged() const;

	/** Lets a wedged body jump, and steer that jump: with the usual air control it would drop back into the gap. */
	void LeaveWedge();

	/** Gives a stance the gait settings of another one: a stance without settings of its own moves at the plugin's built-in speeds. */
	void CopyMovementSettings(const FGameplayTag& FromStance, const FGameplayTag& ToStance);

	virtual float GetMaxSpeed() const override;
	virtual float GetMaxBrakingDeceleration() const override;
	/**
	 * With GASP locomotion on the ground, against a wall the capsule touches (steps and walkable slopes excepted): standing there, a push
	 * near straight in braces straight in (ARMovement::BraceIntoWall); otherwise the input loses its push into the wall.
	 */
	virtual FVector ConstrainInputAcceleration(const FVector& InputAcceleration) const override;

protected:
	UPROPERTY(EditDefaultsOnly, Category = "GASP")
	bool bGaspLocomotion = false;

	float WalkSpeedCap = 0.f;
	FGameplayTag CappedStance;
	float StanceSpeedCap = 0.f;
	/** Speed limit (cm/s) while running straight at a wall, so the body stops at it instead of against it; negative: none. */
	float WallApproachCap = -1.f;
	/** Speed limit (cm/s) of the next walking step (BrakeOver); negative: none. */
	float BrakeCap = -1.f;
	EARSlidePhase SlidePhase = EARSlidePhase::None;
	float SlideDeceleration = 0.f;
	bool bSeparateBrakingFrictionBeforeSlide = false;
	float BrakingFrictionBeforeSlide = 0.f;

	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;
	virtual void PhysWalking(float DeltaTime, int32 Iterations) override;
	virtual void PhysNavWalking(float DeltaTime, int32 Iterations) override;
	virtual void PhysFalling(float DeltaTime, int32 Iterations) override;
	virtual FVector GetAirControl(float DeltaTime, float TickAirControl, const FVector& FallAcceleration) override;
	virtual void UpdateRotationMode() override;

private:
	/** The height at which the falling body stopped sinking, and for how long it has stayed there. */
	double WedgedHeight = 0.0;
	float WedgedSeconds = 0.f;
	bool bLeavesWedge = false;

	/**
	 * Sets WallApproachCap for this walking step. Running straight at a wall (a push the wall filter keeps), the body slows so that it
	 * comes to rest at it: a hit at speed stops the capsule in a frame and the stop clip then steps in place. A wall the parkour can
	 * climb brakes only inside ARParkour::TallMantleMinWallDistance, so the speed a jump press reads is not lowered before that.
	 * A slide brakes its speed into a wall ahead so that its feet, not the capsule, stop at it.
	 */
	void UpdateWallApproachCap();
};
