// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/ARParkour.h"
#include "GAS/ARGameplayAbility.h"
#include "GAS/ARParkourClip.h"
#include "TimerManager.h"
#include "ARGA_Parkour.generated.h"

class UARParkourIKComponent;
class UMotionWarpingComponent;
class UPrimitiveComponent;
class USpringArmComponent;

/**
 * Vault over a low obstacle or mantle onto a ledge in front of the character. CanActivate runs the probe, so the
 * ability is only available when ARParkour::Classify finds a move; the jump input tries it first and jumps otherwise.
 * Holds State.Parkouring while moving (blocks and is blocked by State.Attacking).
 *
 * The motion is a montage with Motion Warping when Clips has an entry for the move, obstacle height and speed and the
 * avatar has a UMotionWarpingComponent (the warp target "ParkourTarget" is the capsule's feet position). Otherwise, or
 * when the montage cannot be played, it is UARAbilityTask_ParkourMove (lift, cross, settle, swept).
 */
UCLASS()
class ACTIONROGUELIKE_API UARGA_Parkour : public UARGameplayAbility
{
	GENERATED_BODY()

public:
	UARGA_Parkour();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** Montages by move, obstacle height and speed. Empty: the interpolated move is used. Set in the data-only Blueprint. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Parkour|Montage")
	TArray<FARParkourClip> Clips;

	/**
	 * For the jump input buffer: a running character pressed jump with a wall ahead that is still too far for the clip. The caller
	 * keeps the input and tries to activate every frame until the character has run up to the clip's distance. Only when it gets there within
	 * MaxWaitSeconds at its speed now: a press it cannot reach in time is a plain jump, not a lost input.
	 */
	bool ShouldBufferJump(float MaxWaitSeconds) const;

protected:
	/** What the probe decided: the move, where the capsule ends up, and which way to face. */
	struct FProbeResult
	{
		ARParkour::EMove Move = ARParkour::EMove::None;
		FVector Target = FVector::ZeroVector;
		/** Height the capsule centre rises to before crossing; clears the obstacle top. */
		float ApexZ = 0.f;
		FRotator Facing = FRotator::ZeroRotator;
		/** Height of the obstacle top above the feet, used to pick the clip. */
		float Height = 0.f;
		float HalfHeight = 0.f;
		/** Distance from the capsule centre to the wall surface, along the move direction. */
		float WallDistance = 0.f;
		/** Mantle: how deep the top is behind the front edge, measured as far as the capsule needs (cm); 0 for a vault. */
		float TopDepth = 0.f;
		TWeakObjectPtr<AActor> Obstacle;
		/** The obstacle's front top edge at the point the probe hit, the direction into it, and the component that has the top. */
		FVector FrontEdgePoint = FVector::ZeroVector;
		FVector Inward = FVector::ForwardVector;
		TWeakObjectPtr<UPrimitiveComponent> ObstacleComponent;
	};

	/** Traces in front of the avatar and classifies what it finds. False when there is no move. */
	bool Probe(const FGameplayAbilityActorInfo* ActorInfo, FProbeResult& Out) const;

	/** The clip the move would play, or INDEX_NONE. */
	int32 PickClipIndex(const FProbeResult& Result, const ACharacter* Character) const;
	/** The clip for this obstacle whose speed variant is closest to Variant, or INDEX_NONE. */
	int32 PickClipIndex(const FProbeResult& Result, ARParkour::EVariant Variant) const;

	/**
	 * The clip's distance from the wall where it starts (cm): its reference distance, or for a clip that starts at the takeoff at this
	 * speed (ARParkour::StartsAtTakeoff) the distance left when its approach ends.
	 */
	float StartReferenceCm(const FARParkourClip& Clip, float Speed) const;

	/** Whether a clip entered at this speed starts at its takeoff (ARParkour::StartsAtTakeoff). */
	bool SkipsApproach(const FARParkourClip& Clip, float Speed) const;

	/** The wall is more than the approach warp can absorb beyond the clip's reference distance. */
	bool IsTooFar(const FProbeResult& Result, const FGameplayAbilityActorInfo* ActorInfo) const;

	/**
	 * Pose matching, small: the start time of the clip's approach (before ApproachEnd) whose remaining root travel and root speed fit the wall
	 * distance and the speed now best (ARParkour::ChooseStart), with the reference distance for that start. False when the clip has no approach.
	 */
	bool MatchStart(const FARParkourClip& Clip, UAnimMontage* Montage, const FProbeResult& Result, const ACharacter* Character,
		float& OutStart, float& OutReference, float& OutCost, float& OutFootError) const;

	/**
	 * The clip of the same move and obstacle height with the cheapest matched start, among the variants allowed at this speed; below a tall
	 * mantle a clip of the character's own pace wins over a cheaper slower one. Index when none is better.
	 */
	int32 BestMatchedClip(const FProbeResult& Result, const ACharacter* Character, int32 Index) const;

	/** Plays the matching montage with a warp target; false (and nothing changed) when there is none or it cannot play. */
	bool TryStartMontage(const FProbeResult& Result);

	/** Plays clip Index with its warp targets set for this wall. False (and nothing changed) when the montage cannot play. */
	bool PlayClip(const FProbeResult& Result, int32 Index);


	void StartInterpolatedMove(const FProbeResult& Result);

	void OnMontageEnded(UAnimMontage* Montage, bool bInterrupted, int32 PlaybackId);

	/**
	 * The montage has played to its last frame and starts to blend out (its blend-out trigger time is 0): the warp has put the capsule on
	 * the target. While the character is still Flying the anim blueprint shows the in-air pose under the fading montage, and the feet
	 * drop to the ground in one frame when the movement mode finally changes: switch to Walking now, finish the move at the montage end.
	 */
	void OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, int32 PlaybackId);

	/** Arrival check and clean-up, one tick after the montage ended. */
	void FinishMontageMove(int32 PlaybackId);

	/**
	 * The move is on its target with no direction held: plays the clip's exit (FARParkourClip::ExitTailMontage, then ExitStopMontage) on the
	 * ground, so the stride the montage ends in comes to a stand in steps. False, and nothing changed, without an exit for the clip, with a
	 * direction held, or when the way ahead is blocked or has no floor. True: the move is cleaned up and the ability ends with the exit.
	 */
	bool TryBeginExit();
	bool PlayExitMontage(UAnimMontage* Montage, float StartPosition);
	void OnExitMontageEnded(UAnimMontage* Montage, bool bInterrupted, int32 PlaybackId);
	/** A direction or a jump press during the exit gives the character back at once. */
	void CheckExitCancel();
	/** No wall within DistanceCm ahead of Start and floor under the way, so the exit's root motion (or a coast) neither pushes into a wall nor goes off an edge. */
	bool ExitPathClear(const ACharacter* Character, const FVector& Start, const FVector& Forward, float DistanceCm) const;
	/** The move's noise, once: when the exit starts or, without one, when the ability ends. */
	void ReportMoveNoise();
	bool bExitActive = false;
	bool bExitStopPending = false;
	int32 ActiveClipIndex = INDEX_NONE;
	FTimerHandle ExitCancelTimer;

	/** Remembers the last capsule position that overlapped nothing, as the spot to return to when the montage is cut short. */
	void SampleSafeLocation();

	/** Inset shrinks the capsule (cm), so touching a surface does not count as overlapping it. */
	bool CapsuleBlockedAt(const FVector& Location, float Inset = 0.f) const;

	/** Ends the move early when the clip allows it, the player holds a direction and the capsule is on the target (ARParkour::MoveCancelAllowed). */
	void CheckMoveCancel();

	/** Starts the camera override and the montage (or the interpolated move) from a probe. */
	void BeginMove(const FProbeResult& Result);

	/** ar.Parkour.CloseWall 2: a tall mantle too close to the wall first steps the capsule back, then starts the move from a fresh probe. */
	void BeginStepBack(const FProbeResult& Result);
	void StepBackTick();
	/** Gives the character back what the step back changed (turn to the movement, walk speed, input). */
	void EndStepBack();
	FTimerHandle StepBackTimer;
	FVector StepBackDirection = FVector::ZeroVector;
	FVector StepBackFrom = FVector::ZeroVector;
	float StepBackTotal = 0.f;
	bool bSavedOrientToMovement = false;
	bool bStepBackActive = false;
	int32 StepBackTicks = 0;

	FTimerHandle MoveCancelTimer;
	TWeakObjectPtr<UAnimMontage> ActiveMontage;
	float ActiveMoveCancelFrom = 0.f;
	float ActiveExitLocomotionPhase = -1.f;
	/** Montage time (s) at which CheckMoveCancel ends a clip played as made on a top too short for its end (a run-through). 0 = not a run-through. */
	float RunThroughEnd = 0.f;
	/** The run-through goes over the top's far edge and the character drops to the floor behind. */
	bool bRunsOffTop = false;
	/** The run-through ends with the entry speed carried and no direction held: the movement component brakes the character on the top. */
	bool bCoastsToStop = false;

	/** Ground speed when the clip started (cm/s): a held direction resumes it when the move ends on its target. */
	float EntrySpeed = 0.f;

	/** The move started by BeginMove, for its noise at the end; None before that (also during the step back). */
	ARParkour::EMove ActiveMove = ARParkour::EMove::None;

	/** Undoes everything TryStartMontage set up. Safe to call twice. */
	void CleanUpMontageMove(bool bArrived);

	/** Mantle: puts a validated target on the ledge edge for each hand that has a window in the clip (hand IK). */
	void BeginHandIK(const FProbeResult& Result, const FARParkourClip& Clip, UAnimMontage* Montage, ACharacter* Character);
	void EndHandIK();

	/** Camera boom without collision and with lag for the length of the move; EndCameraOverride restores the old values. */
	void BeginCameraOverride(AActor* Avatar, float RaiseCm = 0.f);
	void EndCameraOverride();
	void TryRestoreCameraCollision();

	UFUNCTION()
	void OnMoveFinished();

	UFUNCTION()
	void OnMoveBlocked();

	UPROPERTY(EditDefaultsOnly, Category = "Parkour")
	float VaultDuration = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Parkour")
	float MantleDuration = 0.7f;

	/**
	 * How far in front of the capsule an obstacle is looked for when standing (cm): past the longest clip reference distance plus the
	 * glide. Moving adds DetectLookAheadSeconds of travel, so a faster character finds the wall earlier.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour")
	float DetectDistance = 380.f;

	/** How early (s) a jump press counts at any speed: the detect distance grows by the distance covered in this time. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0"))
	float DetectLookAheadSeconds = 0.3f;

	/** The montage counts as arrived when the capsule ends within this distance of the target (cm); it is then snapped onto it. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Montage")
	float ArrivalTolerance = 25.f;

	/** The arrival overlap test uses a capsule this much smaller (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Montage")
	float ArrivalInset = 4.f;

	/** A move started from a crouch blends its montage in over at least this long (s), so the body rises from the crouch into the clip. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Montage", meta = (ClampMin = "0"))
	float CrouchBlendInSeconds = 0.3f;

	/** From this speed (cm/s) a move counts as entered at a sprint: no clip is made for it (ARParkour::StartsAtTakeoff). */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Montage", meta = (ClampMin = "0"))
	float SprintMinSpeed = 550.f;

	/** One cycle of the run loop the clips' ExitLocomotionPhase refers to (s): A_Sprint_Loop (2 s) at its blend space rate 0.94. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Montage", meta = (ClampMin = "0.1"))
	float ExitRunCycleSeconds = 2.128f;

	/** A hand target lies on the ledge edge, this far onto the top and to the side of the body centre line (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Hand IK")
	float HandInwardCm = 5.f;

	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Hand IK")
	float HandLateralCm = 20.f;

	/** The hand bone sits this far above the top surface (cm): about the thickness of the hand, so the palm rests on it instead of sinking in. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Hand IK")
	float HandHeightCm = 4.f;

	/** While parkouring, the camera boom does not collide (it would be pulled into the character by walls) and follows with this lag. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Camera", meta = (ClampMin = "0"))
	float CameraLagSpeed = 12.f;

	/**
	 * A mantle raises the camera pivot by this much for the move (cm, smoothed by the camera lag, back down at the end). A camera behind the
	 * wall at the height of the top has the block's edge in front of the legs while the character crawls over it.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Camera", meta = (ClampMin = "0"))
	float MantleCameraRaiseCm = 60.f;

private:
	bool bMontageMove = false;

	/** Flying braking of the character before the montage move; flying has none, so the last root-motion velocity would slide the capsule on. */
	float SavedBrakingDecelerationFlying = 0.f;
	int32 MontagePlaybackId = 0;
	FVector MontageTarget = FVector::ZeroVector;
	FVector SafeLocation = FVector::ZeroVector;
	TWeakObjectPtr<AActor> IgnoredObstacle;
	TWeakObjectPtr<UMotionWarpingComponent> WarpComponent;
	TWeakObjectPtr<UARParkourIKComponent> HandIKComponent;
	FTimerHandle SafeLocationTimer;

	/**
	 * The collision test is switched back on after this long at the latest, if the camera's spot never clears (s). Until then
	 * the camera can sit inside a wall; the player's own mesh hides when the boom then pulls the camera to its back.
	 */
	static constexpr float MaxCameraRestoreSeconds = 1.f;
	/** The camera lag and collision test come back no sooner than this after the move: the camera needs it to glide back from a raised pivot (s). */
	static constexpr float MinCameraRestoreSeconds = 0.5f;

	FTimerHandle CameraRestoreTimer;
	float CameraRestoreElapsed = 0.f;
	TWeakObjectPtr<USpringArmComponent> OverriddenBoom;
	bool bSavedCollisionTest = true;
	bool bSavedCameraLag = false;
	float SavedLagSpeed = 10.f;
	FVector SavedTargetOffset = FVector::ZeroVector;
};
