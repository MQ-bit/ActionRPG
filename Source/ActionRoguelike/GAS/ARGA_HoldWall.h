// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/ARGA_ClipMove.h"
#include "GAS/ARParkourProbe.h"
#include "ARGA_HoldWall.generated.h"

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

	/** Every frame a move key is held (X right, Y forward): takes the next hold that way, climbs onto the top or steps down to the floor. */
	void Climb(const FVector2D& Keys);

	/** To a hold past the reach of a step, or else to the next one; down lets go. During a move it waits for its end. */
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

	/** A body in the air starts the highest grab clip here (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall", meta = (ClampMin = "0"))
	float GrabStartInAir = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TArray<FARHoldMove> Steps;

	UPROPERTY(EditDefaultsOnly, Category = "Hold Wall")
	TArray<FARHoldMove> Leaps;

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

	bool FindFirstHold(const ACharacter& Character, double MaxDistance, FARHangLedge& Out) const;
	FVector2D OffsetTo(const FARHangLedge& Next) const;
	bool HasReachedHold() const;
	bool CanMoveOn() const;
	bool TakeHold(const FVector2D& Way, bool bLeap);
	/** From the hold at the edge of the top, if this is one. */
	void ClimbOntoTop();
	/** From the lowest hold: with the clip where the floor is right under the body, and by letting go where it is a little lower. */
	void StepOff();
	void Hold();
	void StopInAir();
	/** Plays the clip of Moves that goes nearest to Offset, so that the feet end at Feet. A body that comes with a Velocity brakes from it on the way. */
	void PlayMove(const TArray<FARHoldMove>& Moves, const FVector2D& Offset, const FVector& Feet, float Rate, float StartTime = 0.f, const FVector& Velocity = FVector::ZeroVector);

	FARHangLedge Current;
	EPhase Phase = EPhase::None;
	float MoveOnTime = 0.f;
	/** The clip that played last, to change hands. */
	int32 LastClip = INDEX_NONE;
	/** Keys of a leap pressed during a move. */
	TOptional<FVector2D> PressedLeap;
};
