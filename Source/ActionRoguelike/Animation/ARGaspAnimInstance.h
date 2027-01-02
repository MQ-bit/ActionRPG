// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/GASPAnimInstance.h"
#include "ARGaspAnimInstance.generated.h"

/**
 * Parent of the GASP locomotion anim blueprint (ABP_GASP_Character in /Game/GASP_Manny). Adds only what the plugin's anim
 * instance does not let us tune; the plugin itself stays untouched.
 */
UCLASS()
class ACTIONROGUELIKE_API UARGaspAnimInstance : public UGASPAnimInstance
{
	GENERATED_BODY()

public:
	UARGaspAnimInstance();

	/**
	 * The motion matching blend time: the plugin's GetMatchingBlendTime, except LandingBlendTime on the frame the character lands and
	 * MovingJumpBlendTime while a jump in motion rises.
	 */
	UFUNCTION(BlueprintPure, Category = "BlendStack", meta = (BlueprintThreadSafe))
	float GetMatchingBlendTimeWithLanding() const;

	/**
	 * The plugin's GetOffsetRootRotationMode, but a standing aim locks the legs' lag at AimMaxLegLag instead of 90 degrees. The lock
	 * waits for a turn-in-place clip to turn the body; the pistol stance has none, so there the body turns by itself.
	 */
	UFUNCTION(BlueprintPure, Category = "RootOffset", meta = (BlueprintThreadSafe))
	EOffsetRootBoneMode GetOffsetRootRotationModeWithAimLock() const;

	/** The root offset node's MaxRotationError: AimMaxLegLag while aiming, otherwise and in the pistol stance -1 (no limit, as the plugin leaves it). */
	UFUNCTION(BlueprintPure, Category = "RootOffset", meta = (BlueprintThreadSafe))
	float GetOffsetRootMaxRotationError() const;

protected:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;
	virtual void RefreshMotionMatchingMovement(const FAnimUpdateContext& Context, const FAnimNodeReference& Node) override;
	virtual FFloatInterval GetMatchingPlayRate() const override;
	virtual EOffsetRootBoneMode GetOffsetRootTranslationMode() const override;

	/**
	 * What a jump in motion is picked from while it rises: one take-off clip each, from where its foot has left the ground, with the left
	 * and with the right foot in front. The body leaves the ground on the press, so the plugin's pick played the rest of the stride in
	 * the air (ADR-61, ADR-70). Null (a clone without the git-ignored clips): the plugin's pick.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "BlendStack")
	TObjectPtr<UPoseSearchDatabase> LeftAheadJump;

	UPROPERTY(EditDefaultsOnly, Category = "BlendStack")
	TObjectPtr<UPoseSearchDatabase> RightAheadJump;

	UPROPERTY(EditDefaultsOnly, Category = "BlendStack")
	TObjectPtr<UPoseSearchDatabase> LeftAheadWalkJump;

	UPROPERTY(EditDefaultsOnly, Category = "BlendStack")
	TObjectPtr<UPoseSearchDatabase> RightAheadWalkJump;

	/** Forward speed (cm/s) from which a jump counts as a running one. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BlendStack", meta = (ClampMin = 0, Units = "cm/s"))
	float RunningJumpSpeed = 350.f;

	/** The same for a walking jump. A slower one is a jump from a stand, which the plugin picks well. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BlendStack", meta = (ClampMin = 0, Units = "cm/s"))
	float WalkingJumpSpeed = 50.f;

	/** Blend into a jump in motion. In the plugin's 0.15 s the legs snapped to its spread. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BlendStack", meta = (ClampMin = 0, Units = "s"))
	float MovingJumpBlendTime = 0.25f;

	/** The foot in front is judged this far ahead (s) of the press: a leg in full swing goes on instead of turning back. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BlendStack", meta = (ClampMin = 0, Units = "s"))
	float JumpLegLookahead = 0.033f;

	/**
	 * How far the legs may lag the aim. The upper body covers the lag, so a fast camera turn twisted the waist past 100 degrees at the
	 * plugin's 90; a person twists about 40. Clamped every frame, so a flick cannot outrun it.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "RootOffset", meta = (ClampMin = 0, ClampMax = 90, Units = "deg"))
	float AimMaxLegLag = 25.f;

	/** Lag at which the legs turn in place while aiming. Keep it below AimMaxLegLag, or the clamped legs never step and only slide. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "RootOffset", meta = (ClampMin = 0, ClampMax = 90, Units = "deg"))
	float AimTurnInPlaceAngle = 15.f;

	/**
	 * Highest stride warping scale (capsule speed / clip root motion speed). The plugin graph sets no limit, so a stop or pivot clip whose
	 * root motion nearly halts while the capsule still moves throws the feet out within a frame.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "StrideWarping", meta = (ClampMin = 1))
	float MaxStrideScale = 1.5f;

	/**
	 * Foot lock release distance while a pivot clip plays. The stride scale moves the animated foot under a planted one, and at the anim
	 * blueprint's 20 cm the lock lets go mid-turn and the foot slides along the ground.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "FootPlacement", meta = (ClampMin = 0, Units = "cm"))
	float PivotUnplantRadius = 50.f;

	/** Blend into the landing pick. The plugin's 0.2 s lets the legs scissor when the land clip leads with the other foot. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BlendStack", meta = (ClampMin = 0, Units = "s"))
	float LandingBlendTime = 0.35f;

private:
	/** In the pistol stance: the body is turning to the aim, from AimMaxLegLag of lag (or any while walking) until it is there. */
	bool bTurningToAim = false;

	/** The graph's own node, a member of this instance. */
	FAnimNode_FootPlacement* FootPlacement = nullptr;
	float AuthoredMaxPelvisOffset = 0.f;
	bool bAuthoredFootTrace = true;

	/** The player is in a landing roll. */
	bool bRolling = false;

	/** The graph's nodes that turn the legs the way the body moves, each with the clip speed (cm/s) from which it does. */
	TArray<TPair<FAnimNode_OrientationWarping*, float>> LegTurners;

	/** How far (cm) the left foot is in front of the right one, the way the body faces, and how fast (cm/s) that grows. */
	double LeftAheadCm = 0.0;
	double LeftAheadSpeed = 0.0;

	/** One of the four databases above while a jump in motion rises, otherwise null. */
	UPROPERTY(Transient)
	TObjectPtr<UPoseSearchDatabase> MovingJump;

	/** Whether the body moved up through the air at the last update. */
	bool bWasRising = false;

	/** Whether a montage had the body at the last update. */
	bool bWasInMontage = false;

	void RefreshMovingJump();

	bool IsInPistolStance() const;

	/** How far (degrees) the legs' facing is from the actor's. */
	float GetLegLag() const;
};
