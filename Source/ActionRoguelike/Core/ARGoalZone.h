// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ARGoalZone.generated.h"

class UBoxComponent;
class UTextRenderComponent;

/** The goal of a stage: the player walking in clears it (AARGameMode::StageCleared). Enemies and other actors are ignored. */
UCLASS()
class ACTIONROGUELIKE_API AARGoalZone : public AActor
{
	GENERATED_BODY()

public:
	AARGoalZone();

	/** Clears the stage if Actor is the player's pawn. True when it counted. */
	bool TryClear(AActor* Actor);

protected:
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;

	UPROPERTY(VisibleAnywhere, Category = "Goal")
	TObjectPtr<UBoxComponent> Zone;

	/** "EXIT" floating over the zone, so the goal is visible without a mesh. */
	UPROPERTY(VisibleAnywhere, Category = "Goal")
	TObjectPtr<UTextRenderComponent> Label;
};
