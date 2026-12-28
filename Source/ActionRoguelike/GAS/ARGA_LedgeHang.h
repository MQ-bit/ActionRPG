// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/ARGameplayAbility.h"
#include "GAS/ARParkourProbe.h"
#include "ARGA_LedgeHang.generated.h"

class UAbilityTask_PlayMontageAndWait;
class UAnimMontage;
class UAnimSequenceBase;

/**
 * Jumps to a ledge too high to climb in one move, or climbs down to one from on top (DropIn), and hangs from it by the hands, moving along it, until ClimbUp or LetGo. Active the whole
 * time and holds State.Hanging and State.Parkouring, so everything a parkour move blocks stays blocked. Without the clips (git-ignored)
 * or an anim instance the capsule moves along the same way without an animation.
 */
UCLASS()
class ACTIONROGUELIKE_API UARGA_LedgeHang : public UARGameplayAbility
{
	GENERATED_BODY()

public:
	UARGA_LedgeHang();

	/** Also needs a ledge in reach, except from DropIn, which has found its own. */
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** Turns around and climbs down to hang from the edge the character stands at, when Push (world) goes over it. False where it cannot hang there. */
	bool DropIn(const FVector& Push);

	/** Climbs onto the ledge. Waits for the end of a step sideways; ignored during the grab, and while something is in the way. */
	void ClimbUp();

	/** Drops from the ledge. Ignored on the way to the ledge and during the climb. */
	void LetGo();

	/** Moves one step along the ledge towards Direction (world), or around its corner, up to where the ledge goes on. Ignored during any other move: call it as long as the key is held. */
	void Shimmy(const FVector& Direction);

	/** In a jump from the floor at FloorZ: a ledge that is too high to climb from there is within reach. */
	bool CanCatchInJump(double FloorZ) const;

	/** Hangs or moves along the ledge: not on the way to it or onto it. */
	bool IsOnLedge() const { return Phase == EPhase::Hanging || Phase == EPhase::Shimmying; }

	/** The way a body on the ledge faces. */
	FRotator GetHangRotation() const { return Ledge.Inward.Rotation(); }

protected:
	/** Distance (cm) to the wall from which a ledge can be grabbed. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float Reach = 120.f;

	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> GrabAnim;

	/** Loops while hanging. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> HangAnim;

	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> ClimbAnim;

	/** From standing on top to hanging. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> DropAnim;

	/** One step along the ledge to the left [0] and to the right [1] (ARLedgeHang::ShimmyStep), and the same with the key held (ShimmyReach). */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> ShimmyAnim[2];

	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> ReachAnim[2];

	/** Around a corner to the left [0] and to the right [1] (ARLedgeHang::PastOutsideCorner, PastInsideCorner). */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> OutsideCornerAnim[2];

	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> InsideCornerAnim[2];

	/** Time (s) in GrabAnim at which the hands are on the ledge and the body has stopped rising. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float GrabContactTime = 0.73f;

	/** Time (s) in GrabAnim at which the feet push off. A moving body starts here: the crouch before it would stop the run dead. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float GrabTakeoffTime = 0.4f;

	/** A body in the air starts GrabAnim here (s): the feet are off the floor. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float GrabStartInAir = 0.45f;

	/** Play rate of GrabAnim for a body in the air: at its own speed the clip pulls the body up faster than any jump. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0.1"))
	float GrabRateInAir = 0.8f;

	/** Speed (cm/s) away from the wall when the hang ends without a climb: the hanging capsule overlaps the wall. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float ReleaseSpeed = 120.f;

private:
	enum class EPhase : uint8
	{
		None,
		Grabbing,
		Dropping,
		Hanging,
		Shimmying,
		Climbing
	};

	UFUNCTION()
	void OnMoveDone();

	UFUNCTION()
	void OnMoveBroken();

	void Grab();
	void Drop();
	void Hang();
	/** Moves Ledge one step (or reach) to Side, or around the corner there, and picks StepClip; false when there is no way on. */
	bool TakeNextLedge(int32 Side, bool bReach);
	/** The ledge Length to Side; for a reach also with a hold half way. */
	bool FindHoldBeside(int32 Side, double Length, FARHangLedge& Out) const;
	/** Lets the capsule overlap the pieces of wall it hangs on and climbs over at Ledge, or Aside (cm) to the right of it, until the ability ends. */
	void IgnoreWalls(double Aside = 0.0);
	/** Keeps the legs out of the wall while Montage lifts the body. */
	void BeginClimbIK(UAnimMontage* Montage);
	void FinishClimb();

	/** Plays Clip from StartTime; returns null when it cannot play. OnMoveDone comes BlendOutTrigger (s) before its end. Needed when a clip follows: by default this one is gone up to a frame too soon, and the pose behind both shows. */
	UAnimMontage* PlayClip(UAnimSequenceBase* Clip, float StartTime = 0.f, float BlendIn = 0.2f, float BlendOutTrigger = -1.f, float Rate = 1.f);
	bool HasReachedLedge() const;
	/** The step under way to Side is near its end, where the clip slows down to a hang. */
	bool CanChainStep(int32 Side) const;
	/** Bends the root motion of Montage so that the feet are at Feet, facing Facing, at EndTime. Windows that follow each other need their own TargetName. */
	void WarpFeetTo(FName TargetName, const FVector& Feet, const FVector& Facing, UAnimMontage* Montage, float StartTime, float EndTime);
	void MoveWithoutClip(const FVector& Center);

	ACharacter* GetCharacter() const;

	FARHangLedge Ledge;
	/** Where the step under way began. */
	FARHangLedge StepStart;
	int32 StepSide = 0;
	bool bStepTurnsCorner = false;
	EPhase Phase = EPhase::None;
	bool bClimbAfterStep = false;
	/** On only while DropIn starts the ability. */
	bool bDroppingIn = false;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> IgnoredWalls;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> StepClip;

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_PlayMontageAndWait> ClipTask;
};
