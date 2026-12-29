// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/ARGA_ClipMove.h"
#include "ARGA_NarrowPath.generated.h"

class AARNarrowPath;
class UAnimSequenceBase;

/** The clips for one kind of path with the wall on one side of the body. A role the kind does not have is null. */
USTRUCT()
struct FARNarrowPathClips
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	TObjectPtr<UAnimSequenceBase> Enter;

	/** Loops while standing. */
	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	TObjectPtr<UAnimSequenceBase> Idle;

	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	TObjectPtr<UAnimSequenceBase> Step;

	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	TObjectPtr<UAnimSequenceBase> StepBack;

	/** To the idle that faces the other way, on the spot. */
	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	TObjectPtr<UAnimSequenceBase> Turn;

	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	TObjectPtr<UAnimSequenceBase> CornerIn;

	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	TObjectPtr<UAnimSequenceBase> CornerOut;

	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	TObjectPtr<UAnimSequenceBase> Leave;

	/** Backwards out of the end it came in at. */
	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	TObjectPtr<UAnimSequenceBase> LeaveBack;
};

/**
 * Walks along an AARNarrowPath, from Enter until the body steps off one of its ends. Active the whole time and holds State.NarrowPath and
 * State.Parkouring, so everything a parkour move blocks stays blocked. Without the clips (git-ignored) or an anim instance the capsule moves
 * along the same way without an animation.
 */
UCLASS()
class ACTIONROGUELIKE_API UARGA_NarrowPath : public UARGA_ClipMove
{
	GENERATED_BODY()

public:
	UARGA_NarrowPath();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** Starts along InPath when the character stands at one of its ends and Push (world) goes into it. A little before that it returns the distance (cm) left in OutLeft. */
	bool Enter(AARNarrowPath& InPath, const FVector& Push, TOptional<double>& OutLeft);

	/** Moves on towards Push (world): one step, around a corner, off the end, or turns around first. Ignored during any other move: call it as long as the key is held. */
	void Walk(const FVector& Push);

	/** Where the view should look, changing smoothly with the way covered: along the path, so that the held key goes on around corners, and on a ledge partly at the wall. */
	float GetViewYaw() const;
	/** Away from the wall of a ledge; zero elsewhere. */
	FVector GetAwayFromWall() const;

private:
	enum class EPhase : uint8
	{
		None,
		Entering,
		Idle,
		Stepping,
		Turning,
		Cornering,
		Leaving
	};

	virtual void OnMoveDone() override;

	void Idle();
	void TurnAround();
	void Advance(int32 Way, float BlendIn);
	/** Plays Clip to where the line is at InDistance, or moves there without it. */
	void MoveTo(EPhase InPhase, double InDistance, UAnimSequenceBase* Clip, float BlendIn = BlendSeconds);
	/** Lets the capsule overlap the walls beside the way between two places of the feet until the ability ends. */
	void IgnoreWalls(const FVector& From, const FVector& To);

	/** The move under way goes on in the direction Way and is near its end. */
	bool CanChain(int32 Way) const;
	bool HasReachedTarget() const;
	float ViewYawAt(double At) const;
	FVector GetFeet() const;
	const FARNarrowPathClips& GetClips() const;

	/** For a wall to the left [0] and to the right [1] of the way the body faces. */
	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	FARNarrowPathClips LedgeClips[2];

	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	FARNarrowPathClips GapClips[2];

	/** For the right [0] and the left [1] foot ahead at the start. */
	UPROPERTY(EditDefaultsOnly, Category = "Narrow Path")
	FARNarrowPathClips BeamClips[2];

	TWeakObjectPtr<AARNarrowPath> Path;
	EPhase Phase = EPhase::None;
	/** Along the path: where the move under way ends, and where it began. */
	double Distance = 0.0;
	double MoveStart = 0.0;
	/** Where the feet are at Distance. */
	FVector Target = FVector::ZeroVector;
	/** 1 towards the end of the path, -1 towards its start: how the body faces, and how it moves. They differ only backwards in a gap. */
	int32 FacingWay = 1;
	int32 MoveWay = 1;
	bool bLeftFootFirst = true;
	/** The way the view looks: up on the stick moves there. The body turning around does not change it. */
	int32 ViewWay = 1;
	/** Over the move under way, from where the feet were at its start. */
	FVector MoveFrom = FVector::ZeroVector;
	float ViewFrom = 0.f;
	float ViewTo = 0.f;
	/** In a gap: where the feet go when the ability is cut off, outside the nearer end. Kept here because the path may be gone by then. */
	TOptional<FVector> GapExit;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> IgnoredWalls;
};
