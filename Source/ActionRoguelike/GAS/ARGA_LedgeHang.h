// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/ARGA_ClipMove.h"
#include "GAS/ARParkourProbe.h"
#include "ARGA_LedgeHang.generated.h"

class UAnimMontage;
class UAnimSequenceBase;

/**
 * Jumps to a ledge too high to climb in one move, or climbs down to one from on top (DropIn), and hangs from it by the hands, moving along it, from hold to hold, until Go or LetGo leaves the ledge. Active the whole
 * time and holds State.Hanging and State.Parkouring, so everything a parkour move blocks stays blocked. Without the clips (git-ignored)
 * or an anim instance the capsule moves along the same way without an animation.
 */
UCLASS()
class ACTIONROGUELIKE_API UARGA_LedgeHang : public UARGA_ClipMove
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

	/**
	 * Up: climbs onto the ledge, or leaps to the hold above where there is no top to stand on. Down: drops to the hold below, or lets go. To a side: leaps across
	 * the gap there, from the end of the ledge, or climbs. Waits for the end of a step sideways; ignored during any other move, and while something is in the way.
	 */
	void Go(ARLedgeHang::EWay Way);

	/** Drops from the ledge. Ignored on the way to a ledge and during the climb. */
	void LetGo();

	/** Moves one step along the ledge towards Direction (world), or around its corner, up to where the ledge goes on. Ignored during any other move: call it as long as the key is held. */
	void Shimmy(const FVector& Direction);

	/** In a jump from the floor at FloorZ: a ledge that is too high to climb from there is within reach. */
	bool CanCatchInJump(double FloorZ) const;

	/** Hangs or moves along the ledge: not on the way to it or onto it. */
	bool IsOnLedge() const { return Phase == EPhase::Hanging || Phase == EPhase::Shimmying; }

	/** The view turns with the body, but not on the way to the first ledge or onto it. */
	bool TurnsView() const { return IsOnLedge() || Phase == EPhase::Leaping; }
	/** Where the view should look. In a leap to the wall behind it starts to turn before the body does, or the body would jump past the camera. */
	float GetViewYaw() const;

	/** A leap would reach the wall behind. */
	bool HasWallBehind() const;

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

	/** To the hold to the left, to the right, above, below and behind (ARLedgeHang::EWay). */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> LeapAnim[5];

	/** The leaps up, down and back with left and right swapped. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> MirroredLeapAnim[3];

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
		Leaping,
		Climbing
	};

	virtual void OnMoveDone() override;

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
	bool Climb();
	bool FindLeap(ARLedgeHang::EWay Way, FARHangLedge& Out) const;
	bool Leap(ARLedgeHang::EWay Way);
	/** In a leap to the wall behind: the view at its start and how far (degrees) it turns, right positive. */
	bool bLeapsBack = false;
	float LeapViewFrom = 0.f;
	float LeapViewTurn = 0.f;
	/** From the body's yaw to the one the view follows: a view that already looks at the wall behind stays when the body turns. */
	float ViewYawOffset = 0.f;
	/** Steps to the end of the ledge when a leap goes on from there. */
	bool StepToLeap(ARLedgeHang::EWay Way);
	void PlayStep(int32 Side, bool bChained);
	void FinishClimb();

	bool HasReachedLedge() const;
	/** The step under way to Side is near its end, where the clip slows down to a hang. */
	bool CanChainStep(int32 Side) const;

	FARHangLedge Ledge;
	/** Where the step under way began. */
	FARHangLedge StepStart;
	int32 StepSide = 0;
	bool bStepTurnsCorner = false;
	EPhase Phase = EPhase::None;
	/** Pressed during a step sideways. */
	TOptional<ARLedgeHang::EWay> AfterStep;
	/** On only while DropIn starts the ability. */
	bool bDroppingIn = false;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> IgnoredWalls;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> StepClip;
};
