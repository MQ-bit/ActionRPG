// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Core/ARWallKick.h"
#include "CoreMinimal.h"
#include "GAS/ARGA_ClipMove.h"
#include "GAS/ARParkourProbe.h"
#include "ARGA_LedgeHang.generated.h"

class UAnimMontage;
class UAnimSequenceBase;
class UPoseSearchDatabase;

/** What the body does as it grabs a ledge. */
UENUM()
enum class EARGrabFrom : uint8
{
	Stand,
	Move,
	/** Runs at a ledge above a standing jump and takes two steps up its wall. */
	WallRun,
	Rise,
	Fall
};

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

	/**
	 * Turns around and climbs down to hang from the edge the character stands at, when Push (world) goes over it. False where it cannot hang there.
	 * A moving character brakes instead, Stop is where (cm before the edge), and has to call again every frame until Stop is unset.
	 */
	bool DropIn(const FVector& Push, TOptional<double>& Stop);

	/**
	 * Up: climbs onto the ledge, or leaps to the hold above where there is no top to stand on. Down: drops to the hold below, or lets go. To a side: leaps across
	 * the gap there, from the end of the ledge, or climbs. During another move the last call waits until the hands hold again; ignored during the climb, and while something is in the way.
	 */
	void Go(ARLedgeHang::EWay Way);

	/** Drops from the ledge, on the way to one as soon as the hands hold it. Ignored during the climb. */
	void LetGo();

	/**
	 * Moves one step along the ledge towards Direction (world), or around its corner, up to where the ledge goes on. Where it ends at a gap that can be leapt, the body gets ready for
	 * the leap. Ignored during any other move: call it as long as the key is held.
	 */
	void Shimmy(const FVector& Direction);

	/**
	 * The key held when the hands take the ledge out of a jump: into the wall climbs on without a stop. Push is in world space; call it as long as the key is held.
	 * @return It went on: the same press must not count again.
	 */
	bool ClimbOn(const FVector& Push, bool bForwardHeld);

	/** In a jump from the floor at FloorZ: a ledge that is too high to climb from there is within reach. */
	bool CanCatchInJump(double FloorZ) const;

	/** Off the floor at FloorZ: there is a ledge within reach, and it is not too high for a jump from there. */
	bool IsInReachFrom(double FloorZ) const;

	/** A body at Speed gets to a ledge this high (cm) over the floor. */
	bool IsHeightInReach(double LedgeHeight, double Speed) const;

	/** In a jump from the floor at FloorZ: a body about to reach the wall under a ledge that the jump does not get to kicks it. False when there is nothing to kick yet. */
	bool KickWall(double FloorZ);

	/** ADR-90, off with ar.Parkour.MoveNeeds 0: a press that falls short of what a move needs (ARMoveNeeds) goes on a little, takes an easier move, or reaches for a wall too high for it and falls. */
	static bool TriesShortOfNeeds();

	float GetReach() const { return Reach; }
	bool RunsUpWalls() const { return GrabDatabases.FindRef(EARGrabFrom::WallRun) != nullptr; }
	/** Moves at a wall too high to hold and is at most RunUp (cm) short of where a run steps up it, or WalkUp short of where a slower body reaches up. */
	bool WillMissWall(double RunUp, double WalkUp) const;

	/** Hangs or moves along the ledge: not on the way to it or onto it. */
	bool IsOnLedge() const { return Phase == EPhase::Shimmying || CanMoveOn(); }

	/** Waits at the end of the ledge, pulled back for the leap from there. */
	bool IsReadyToLeap() const { return Phase == EPhase::Readying; }

	/** The view turns with the body, but not on the way to the first ledge or onto it. */
	bool TurnsView() const { return IsOnLedge() || Phase == EPhase::Leaping; }
	/** Where the view should look. In a leap to the wall behind it starts to turn before the body does, or the body would jump past the camera. */
	float GetViewYaw() const;
	/** How far (cm) the view should rise: in a leap to the wall behind the head would leave the picture. */
	float GetViewRise() const;

	/** A leap would reach the wall behind. */
	bool HasWallBehind() const;

	/** The way a body on the ledge faces. */
	FRotator GetHangRotation() const { return Ledge.Inward.Rotation(); }

protected:
	/** Distance (cm) to the wall from which a ledge can be grabbed. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float Reach = ARMoveNeeds::Hang.MaxDistance;

	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> GrabAnim;

	/**
	 * Clips to grab with instead of GrabAnim: motion matching picks the one, and the moment in it, closest to the body's pose. Each clip has to end
	 * in the hang and hold the ledge as long as GrabAnim does. Without a WallRun database nobody runs up a wall.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TMap<EARGrabFrom, TObjectPtr<UPoseSearchDatabase>> GrabDatabases;

	/** From a step on the wall to the hang: the left foot steps in [0], the right one in [1]. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> KickAnim[2];

	/** Loops while hanging. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> HangAnim;

	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> ClimbAnim;

	/** From standing on top to hanging. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> DropAnim;

	/** One step along the ledge to the left [0] and to the right [1] (ARLedgeHang::ShimmyStep). */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> ShimmyAnim[2];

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

	/** In the clips of the leaps to a side (s): when the last hand leaves the hold, and when the first one has the next. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float SideLeapLeaves = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float SideLeapHolds = 0.867f;

	/** From here on in those clips (s) a key pressed since the leap began cuts the rest. 0: they play to their end. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float SideLeapPressCuts = 0.f;

	/** The same for a direction key held since before the leap (s). Later, or nobody who holds it sees the body swing. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float SideLeapHeldCuts = 0.f;

	/**
	 * From here on in the clips of the leap up (s) it goes on up, and a key held into the wall leaps on from ledge to ledge. Any other way waits for its end: the body hangs down first.
	 * 0: up waits as well, and for a new press.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float UpLeapCuts = 0.f;

	/** Where the clip of a leap up starts right after another leap (s): before that the body only hangs. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float UpLeapFlowStart = 0.f;

	/** At the end of the ledge, before a leap to the left [0] and to the right [1]: pulled back under one hand. Without these the body just hangs there. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> ReadyAnim[2];

	/** From when on those clips wait in that pose (s); they start over from here. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float ReadyWaits = 0.f;

	/** The leap out of that pose. The times of the leaps to a side hold for it too: it starts at ReadyLeapStart (s) instead of 0. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> ReadyLeapAnim[2];

	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float ReadyLeapStart = 0.f;

	/** Time (s) in GrabAnim at which the hands are on the ledge and the body has stopped rising. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float GrabContactTime = 0.73f;

	/** Time (s) in GrabAnim at which the feet push off. A moving body starts here: the crouch before it would stop the run dead. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float GrabTakeoffTime = 0.4f;

	/** A body in the air has as long to the ledge as GrabAnim takes from here (s): the feet are off the floor. The clip itself starts later, with the arms on their way up. */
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
		/** At the end of the ledge, about to leap. */
		Readying,
		Leaping,
		Climbing
	};

	enum class EApproach : uint8
	{
		InReach,
		WallRun,
		/** Up a wall too high for that: the hands miss and the body falls. */
		Miss,
		/** The same for a body too slow to run up: it only reaches up. */
		ReachMiss
	};

	struct FGrabStart
	{
		UAnimSequenceBase* Clip = nullptr;
		float Time = 0.f;
	};

	virtual void OnMoveDone() override;

	/** The ledge to grab from here: one in reach, or else one to run up to or to miss. */
	bool FindLedge(const ACharacter& Character, FARHangLedge& Out, EApproach& OutApproach) const;
	/** From how far (cm) Character starts a grab: nearer than Reach while it is slow and on the floor (ARMoveNeeds::GetHangDistance). */
	double GetGrabDistance(const ACharacter& Character) const;
	/** A wall at most MaxDistance (cm) away that a slow body only reaches up at; how much farther than GetGrabDistance it is, unset without one. */
	TOptional<double> FindReachMiss(const ACharacter& Character, double MaxDistance, FARHangLedge& Out) const;
	void Grab();
	void WallRun();
	void Kick();
	/** What to grab with; Fixed without a database or a pose to compare. At: only this moment (s) of the clips. */
	FGrabStart PickGrab(EARGrabFrom From, const FGrabStart& Fixed, TOptional<float> At = {}) const;
	/** Time (s) in a grab clip at which the hands hold. */
	float GetContactTime(const UAnimSequenceBase* Clip) const;
	/** Stops the body and plays the grab. */
	UAnimMontage* PlayGrab(const FGrabStart& Start, float Rate);
	bool Misses() const { return Approach == EApproach::Miss || Approach == EApproach::ReachMiss; }
	/** When this Misses: lets go after Seconds. */
	void MissAfter(float Seconds);
	void Drop();
	void Hang(float BlendIn = BlendSeconds);
	/** Moves Ledge one step to Side, or around the corner there, and picks StepClip; false when there is no way on. */
	bool TakeNextLedge(int32 Side);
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
	/** The lower of the two edges (world Z) and the way between the walls (cm). */
	double LeapViewTop = 0.0;
	double LeapViewGap = 0.0;
	/** How far (s) that leap is; at its end without a clip. */
	float GetLeapTime() const;
	/** From the body's yaw to the one the view follows: a view that already looks at the wall behind stays when the body turns. */
	float ViewYawOffset = 0.f;
	/** Steps to the end of the ledge when a leap goes on from there. */
	bool StepToLeap(ARLedgeHang::EWay Way);
	void PlayStep(int32 Side);
	/** Pulls the body back for a leap to Side, if there is one from here. */
	void GetReady(int32 Side);
	void PlayReady(float StartTime, float BlendIn);
	/** Hangs from both hands again once the key is up. */
	void StayReady();
	/** How long (s) the direction of the last Shimmy has been held; 0 once it is not. */
	double GetPushedSeconds() const;
	void GoAfterMove(ARLedgeHang::EWay Way);
	void GoWhenReady();
	void FinishClimb();

	bool HasReachedLedge() const;
	/** The ledge holds the body and the next move can start: hangs, or the rest of the grab, the step or the leap can be cut. */
	bool CanMoveOn(bool bUp = false) const;

	FARHangLedge Ledge;
	/** Set while a kick starts. */
	TOptional<ARWallKick::FPath> KickPath;
	/** Where the step under way began. */
	FARHangLedge StepStart;
	int32 StepSide = 0;
	bool bStepTurnsCorner = false;
	EPhase Phase = EPhase::None;
	/** Where in the clip (s) of a grab, a step or a leap CanMoveOn starts. 0 in a leap: nowhere. */
	float MoveOnTime = 0.f;
	/** Of the direction key: to which side, since when and until when (s) it is held. */
	int32 PushSide = 0;
	double PushStartTime = 0.0;
	double LastPushTime = 0.0;
	double LeapStartTime = 0.0;
	bool bLeapsUp = false;
	/** Pressed during a move. */
	TOptional<ARLedgeHang::EWay> PressedWay;
	/** From a grab, or a leap up that can be cut, until the first push while the hands hold the ledge. */
	bool bJustGrabbed = false;
	/** On only while DropIn starts the ability. */
	bool bDroppingIn = false;
	EApproach Approach = EApproach::InReach;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> IgnoredWalls;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> StepClip;
};
