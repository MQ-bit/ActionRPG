// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/ARFootStands.h"
#include "GAS/ARGA_ClipMove.h"
#include "GAS/ARParkourProbe.h"
#include "ARGA_HoldWall.generated.h"

/** A place a foot pushes off from in the middle of a clip. */
USTRUCT()
struct FARFootStep
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	bool bRight = false;

	/** From when to when the foot is there (s). */
	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	FFloatInterval On{0.f, 0.f};

	/** The ball of the foot: towards the wall and to the right from where the clip ends, and up from the floor it starts on (cm). */
	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	FVector Ball = FVector::ZeroVector;
};

/** A clip from one hold to another, and the seconds of it that matter. */
USTRUCT()
struct FARHoldMove
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	TObjectPtr<UAnimSequenceBase> Clip;

	/** How far the clip itself goes: right and up (cm). */
	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	FVector2D Travel = FVector2D::ZeroVector;

	/** The body is bent towards the hold only between these two (s); both 0: all the way. */
	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	float Leaves = 0.f;

	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	float Holds = 0.f;

	/** The next move may start from here on (s); 0: shortly before the end. */
	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	float MoveOn = 0.f;

	/** When each foot leaves where it stands, and when it is where it stays at the next hold (s). */
	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	FFloatInterval LeftFoot{0.f, 0.f};

	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	FFloatInterval RightFoot{0.f, 0.f};

	/** In the order of time. */
	UPROPERTY(EditAnywhere, Category = "Hold Wall")
	TArray<FARFootStep> FootSteps;
};

/**
 * Climbs a wall of holds (ARHoldWall::HoldTag): grabs one from the floor or the air, goes on from hold to hold in any direction while a key is held,
 * leaps to one farther away, and climbs onto the top or steps back to the floor. Its clips are set in a Blueprint; without them the capsule moves alone.
 */
UCLASS()
class ACTIONROGUELIKE_API UARGA_HoldWall : public UARGA_ClipMove
{
	GENERATED_BODY()

public:
	UARGA_HoldWall();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/**
	 * Every frame a move key is held (X right, Y forward): takes the next hold that way, climbs onto the top or steps down to the floor. Up leaps to a hold past
	 * the reach of a step too. Down does so only for a new press, which also lets go where nothing is below: a held key must not end in a fall. At a gap to a side
	 * that only a leap gets over, the body gets ready for it and waits.
	 * @return It did something: the same press is not new any more.
	 */
	bool Climb(const FVector2D& Keys, bool bNewPress);

	/** To a hold past the reach of a step, or else what a new press of the keys alone does. During a move it waits for its end. */
	void Leap(const FVector2D& Keys);

	void LetGo();

	/** A hold to grab from the floor is at most RunUp (cm) farther ahead than the hands reach. */
	bool IsAhead(double RunUp) const;

protected:
	virtual void OnMoveDone() override;

	/** From the middle of the body to the front of the first hold (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall", meta = (ClampMin = "0"))
	float Reach = 90.f;

	/** Play rate of the steps: at 1 they take a second each. */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall", meta = (ClampMin = "0.1"))
	float StepRate = 1.4f;

	/** Speed away from the wall when letting go (cm/s). */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall", meta = (ClampMin = "0"))
	float ReleaseSpeed = 120.f;

	/** Loops while the body holds on. */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TObjectPtr<UAnimSequenceBase> HoldAnim;

	/** From a stand to the first hold; Travel is how far the body rises. */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TArray<FARHoldMove> Grabs;

	/** From a run to a hold that is too high for those: the approach up to Leaves, a step or two up the wall, and the hold. One clip for each foot to take off from. */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TArray<FARHoldMove> RunGrabs;

	/** The same to a hold that those of a stand reach too: one foot takes off and the other lands on the wall. A run that is already too near starts at Leaves. */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TArray<FARHoldMove> LowRunGrabs;

	/** A body in the air starts the highest grab clip here (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall", meta = (ClampMin = "0"))
	float GrabStartInAir = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TArray<FARHoldMove> Steps;

	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TArray<FARHoldMove> Leaps;

	/** At a gap, before a leap to the left [0] and to the right [1]: pulled back under one hand. Without these the body just holds on. */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TObjectPtr<UAnimSequenceBase> ReadyAnim[2];

	/** From when on those clips wait in that pose (s); they start over from here. */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall", meta = (ClampMin = "0"))
	float ReadyWaits = 0.f;

	/** The leaps out of that pose. */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TArray<FARHoldMove> ReadyLeaps;

	/** From the highest hold onto the top. */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TArray<FARHoldMove> TopOuts;

	/** From the lowest hold to a stand. */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TArray<FARHoldMove> StepsOff;

private:
	enum class EPhase : uint8
	{
		None,
		Moving,
		Holding,
		Leaving
	};

	/** How a run goes over into one of its clips. */
	struct FRunUp
	{
		int32 Clip = INDEX_NONE;
		float Time = 0.f;
		/** The feet at the take-off, and how long the way there takes. */
		FVector TakeOff = FVector::ZeroVector;
		float Seconds = 0.f;
	};

	/** The hold from Lowest to Highest above the feet that is nearest to HandHeight (cm above them too). */
	static bool FindHold(const ACharacter& Character, double MaxDistance, double Lowest, double Highest, double HandHeight, FARHangLedge& Out);
	bool FindFirstHold(const ACharacter& Character, double MaxDistance, FARHangLedge& Out) const;
	/** A hold that a run has the way to take off for, and the clips that go there; null without one. The high ones come first. */
	const TArray<FARHoldMove>* FindRunHold(const ACharacter& Character, double MaxDistance, FARHangLedge& Out) const;
	FVector2D OffsetTo(const FARHangLedge& Next) const;
	bool HasReachedHold() const;
	bool CanMoveOn() const;
	bool FindNextHold(const FVector2D& Way, bool bLeap, FARHangLedge& Out) const;
	bool TakeHold(const FVector2D& Way, bool bLeap);
	/** Pulls the body back for a leap to Side, if only that gets over a gap there. */
	void GetReady(int32 Side);
	void PlayReady(float StartTime);
	/** Holds on with both hands again once the key is up. */
	void StayReady();
	/** Up from the hold at the edge of the top, or down from the lowest one: a step to the floor, or for a new press straight down a fall. */
	bool Leave(const FVector2D& Way, bool bNewPress);
	bool ClimbOntoTop();
	bool StepOff();
	void Hold();
	void StopInAir();
	/** Keeps the feet where they are while the clip that plays now goes on. */
	void StandStill();
	/** Plays the clip of Moves that goes nearest to Offset, so that the feet end at Feet. A body that comes with a Velocity brakes from it on the way. */
	void PlayMove(const TArray<FARHoldMove>& Moves, const FVector2D& Offset, const FVector& Feet, float Rate, float StartTime = 0.f, const FVector& Velocity = FVector::ZeroVector);

	/** How far (cm) the feet of the body are from those of Clip at Time, seen from the hips. */
	static double FeetOff(const ACharacter& Character, const UAnimSequenceBase& Clip, float Time);
	/** The clip of Moves and the time in it whose feet are nearest to those of the body, and that has about the same way left to the take-off. The hips are this much (cm) Behind the capsule. */
	FRunUp PickRunUp(const ACharacter& Character, const TArray<FARHoldMove>& Moves, double Behind) const;
	void RunUp(const ACharacter& Character, const TArray<FARHoldMove>& Moves, const FVector& Velocity);
	/** Takes the body to Feet from WarpStart on, and the feet from hold to hold; the FootSteps of Move are over a floor at FloorZ. */
	void BeginMove(UAnimMontage& Montage, const FARHoldMove& Move, const FVector& Feet, float WarpStart, float WarpEnd, double FloorZ);
	void PinFeet(UAnimMontage& Montage, const FARHoldMove& Move, double FloorZ);
	/** Where a foot stands that the clip has at Ball: on a hold, or there without one the leg gets to. */
	FVector FindFoothold(const FVector& Ball) const;

	FARHangLedge Current;
	/** Where the feet are after the last move, on holds or against the wall; not held before the first one. */
	FARFootStand Footholds[2];
	EPhase Phase = EPhase::None;
	/** To which side the body is pulled back for a leap while it holds on; 0: not. */
	int32 ReadySide = 0;
	float MoveOnTime = 0.f;
	/** The clip that played last, to change hands. */
	int32 LastClip = INDEX_NONE;
	/** Keys of a leap pressed during a move. */
	TOptional<FVector2D> PressedLeap;
};
