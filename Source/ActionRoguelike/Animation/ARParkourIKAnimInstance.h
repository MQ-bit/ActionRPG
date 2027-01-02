// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "ARParkourIKAnimInstance.generated.h"

/**
 * Parent of the post-process anim blueprint that holds the hand IK Control Rig (ABP_ParkourIK). It runs after the main
 * anim instance, so the montage position it reads from the main instance is already this frame's. It only copies values:
 * the hand targets are world-space (the rig converts them to its own space while it evaluates, after root motion has moved
 * the character) and the weights follow the montage windows set by the parkour ability.
 */
UCLASS()
class ACTIONROGUELIKE_API UARParkourIKAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/**
	 * Heights (cm) of the ankle joint (foot bone) and the ball joint above the sole when the foot stands flat on the ground. They turn the bone
	 * heights into a sole height for the foot lift and plant. Measured per character: the mannequin 8.5 / 0.5, Paragon Wraith -0.4 / 3.8.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Foot")
	float AnkleHeightCm = 8.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Foot")
	float BallHeightCm = 0.5f;

public:
	/** Tag of the linked graph after the hand IK rig, which runs the mesh's own post-process blueprint. */
	static const FName MeshPostProcessTag;

	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	/** World-space hand targets (location only; the rig keeps the animated hand rotation). */
	UPROPERTY(BlueprintReadOnly, Category = "Parkour IK")
	FTransform HandTargetL;

	UPROPERTY(BlueprintReadOnly, Category = "Parkour IK")
	FTransform HandTargetR;

	/** 0 = animation only, 1 = hand on the target. */
	UPROPERTY(BlueprintReadOnly, Category = "Parkour IK")
	float WeightL = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Parkour IK")
	float WeightR = 0.f;

	/**
	 * Foot lift for the mantle ledge: the translation is an offset (0, 0, cm) the rig adds to the animated foot, just enough to
	 * keep the sole on top of the ledge. Weight is 0 when no lift is needed, so the animation keeps the leg.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Parkour IK")
	FTransform FootTargetL;

	UPROPERTY(BlueprintReadOnly, Category = "Parkour IK")
	FTransform FootTargetR;

	UPROPERTY(BlueprintReadOnly, Category = "Parkour IK")
	float FootWeightL = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Parkour IK")
	float FootWeightR = 0.f;

private:
	/** Share of each hand's window weight that is left because of how far its goal is, negative while nothing pulls the hand; see LimitHandReach. */
	float HandReach[2] = {-1.f, -1.f};

	/** Lets a hand go while its goal is out of the arm's reach, instead of pointing a straight arm at it. */
	void LimitHandReach(int32 Side, float DeltaSeconds);

	/** Offset (cm) applied to each hand last frame to keep it out of the obstacle; see UpdateHandPush. */
	FVector HandPush[2] = {FVector::ZeroVector, FVector::ZeroVector};

	/**
	 * A hand the animation puts inside the obstacle (an arm reaching up a wall that is too close) is pushed out through the nearest
	 * face. Only used where the ledge window does not already hold the hand (the window weight wins).
	 */
	void UpdateHandPush(int32 Side, const class UARParkourIKComponent* IK, float DeltaSeconds);

	/** Lift (cm) applied to each foot last frame; the new lift is worked out from the pose it produced. */
	float FootLiftCm[2] = {0.f, 0.f};

	/** Horizontal offset (cm, world) applied to each foot last frame to put it against the wall face; see UpdateFoot. */
	FVector FootWallCm[2] = {FVector::ZeroVector, FVector::ZeroVector};

	/** Ankle and ball joint of each foot as the animation had them last frame (world, without the lift and wall offset); see UpdateFoot. */
	FVector LastFootPos[2] = {FVector::ZeroVector, FVector::ZeroVector};
	FVector LastBallPos[2] = {FVector::ZeroVector, FVector::ZeroVector};
	bool bHasLastFoot[2] = {false, false};

	void UpdateFoot(int32 Side, const class UARParkourIKComponent* IK, float DeltaSeconds);

	/** Running and jumping in first person, the hands swing where the eyes see them. */
	void UpdateHandsInView(float DeltaSeconds);
	float EyeHandShare = 0.f;

	/** 0..1 weight of the locomotion wall clearance (lean back, limbs out), eased in and out; see UpdateWallClearance. */
	float WallAlpha = 0.f;

	/** Linear 0..1 progress of the first hand on the wall and of the second, which sets off later; eased before use. See UpdateWallTouch. */
	float LeadAlpha = 0.f;
	float TrailAlpha = 0.f;
	int32 LeadSide = 1;
	/** Running at a wall last frame, and how fast towards it: the hit when the body stops there. */
	bool bWasApproaching = false;
	float LastClosingSpeed = 0.f;
	/** Seconds since that hit (-1: none) and its strength 0..1. */
	float ImpactSeconds = -1.f;
	float ImpactAmount = 0.f;

	/**
	 * Hands on a wall the pawn braces on (standing at it and pushing straight in) or runs straight at (raised from 0.3 s before
	 * the body gets there), one hand first, with the elbows giving at a running hit. Character null: the hands ease off.
	 */
	void UpdateWallTouch(const class ACharacter* Character, float DeltaSeconds);

	/**
	 * On the ground outside parkour moves, montages and slides: finds a wall at head height towards the head and the hands (last frame's
	 * pose) and hands it to the proxy, which keeps the head, arms and legs of this frame's pose out of it.
	 */
	void UpdateWallClearance(bool bParkourActive, float DeltaSeconds);

	/** On the way out of the air to a hang the proxy spreads the unfolding of the body over that way; see ARCatch::UnfoldShift. */
	void UpdateUnfold(const class UARParkourIKComponent* IK, const UAnimInstance* Main, float DeltaSeconds);

	/** Keeps a foot that kicks a wall or stands on a hold on its point there (FARFootPin). */
	void UpdateFootPin(int32 Side, const class UARParkourIKComponent* IK, const UAnimInstance* Main, float DeltaSeconds);

	/** 0..1 weight of the smoothed legs while falling fast; see UpdateAirLegs. */
	float AirLegAlpha = 0.f;

	/**
	 * Falling faster than a jump lands, or higher above the floor than a jump gets (outside parkour moves): the proxy low-passes the
	 * leg joints, because GASP's fall loop kicks the feet 80 cm back and forth. Eases out right after landing.
	 */
	void UpdateAirLegs(bool bParkourActive, float DeltaSeconds);

	/** Seconds left in which a landing still counts for UpdateSoles. */
	float LandedFeetLeft = 0.f;

	/**
	 * While crouched on the ground (outside parkour moves and slides), the proxy puts the soles on the floor; see ARMovement::CrouchSoleHeight.
	 * Just after a landing it only lifts them out of it: landing at a sprint with the right leg ahead, the left one goes 22 cm through the floor.
	 */
	void UpdateSoles(bool bParkourActive, float DeltaSeconds);

	/** 0..1 weights of the waist twist limits, eased in and out; see UpdateWaistTwist. */
	float TwistAlpha = 0.f;
	float PistolTwistAlpha = 0.f;
	/** Added to the camera's aim so that the pistol itself, not only the hands, ends up on it. */
	FRotator PistolTrim = FRotator::ZeroRotator;
	/** How long (s) the pistol stance has been on. */
	float PistolSeconds = 0.f;

	/** While a throw aims, holds or throws, or a pistol is aimed (outside parkour moves), the proxy limits the chest's twist off the hips. */
	void UpdateWaistTwist(bool bParkourActive, float DeltaSeconds);
};
