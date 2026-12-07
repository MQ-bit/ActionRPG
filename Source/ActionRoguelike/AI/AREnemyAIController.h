// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Core/ARNoise.h"
#include "AREnemyAIController.generated.h"

struct FAIStimulus;

/** Blackboard key names written by the controller. The behavior tree assets must define keys with these names. */
namespace ARBlackboard
{
	inline const FName TargetActor = TEXT("TargetActor");
	/** Where the noise to investigate was heard (Vector). Cleared by the tree when it has looked, and when the target is seen. */
	inline const FName NoiseLocation = TEXT("NoiseLocation");
}

namespace ARAI
{
	/** How long an enemy keeps its target after losing sight of it. */
	inline constexpr float TargetMemorySeconds = 5.f;
	/** How long a heard noise can still be replaced only by a stronger one (loudness - distance), see ARNoise::PickNoiseToInvestigate. */
	inline constexpr float NoiseMemorySeconds = 5.f;
}

/**
 * Runs the behavior tree set on the possessed AAREnemyCharacter and feeds it the perceived hostile target (sight) and the noise to
 * investigate (hearing; only while no target is seen). Hostile means a different team, see ARTeam.
 */
UCLASS()
class ACTIONROGUELIKE_API AAREnemyAIController : public AAIController
{
	GENERATED_BODY()

public:
	AAREnemyAIController();

	/**
	 * A hostile noise of RadiusCm was heard at Location. Ignored while a target is seen; otherwise it becomes the noise to investigate
	 * unless the current one (still waiting in the blackboard, younger than ARAI::NoiseMemorySeconds) is stronger. Public for tests.
	 */
	void HandleHeardNoise(const FVector& Location, float RadiusCm);

	/** The noise picked last by HandleHeardNoise; false if none was picked yet. */
	bool GetLastHeardNoise(ARNoise::FARNoiseEvent& OutNoise) const;

protected:
	virtual void BeginPlay() override;
	virtual void OnPossess(APawn* InPawn) override;

	UFUNCTION()
	void OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	/** Called when the sight stimulus of an actor has been lost for longer than ARAI::TargetMemorySeconds. */
	UFUNCTION()
	void OnTargetPerceptionForgotten(AActor* Actor);

	ARNoise::FARNoiseEvent LastHeardNoise;
	bool bHasHeardNoise = false;
};
