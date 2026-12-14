// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ARGameMode.generated.h"

class AARCharacterBase;
class APawn;

/**
 * The default pawn is assigned in a data-only Blueprint subclass. Reopens the level a few seconds after the player dies, or after the
 * player reaches the goal (AARGoalZone), which shows the time taken and how many times enemies spotted the player.
 */
UCLASS()
class ACTIONROGUELIKE_API AARGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	/** An enemy started hunting the player. */
	void NotifySpotted() { ++SpottedCount; }

	/** The player reached the goal: shows the result, stops the player's input and reopens the level. Only the first call counts. */
	void StageCleared(APawn* Player);

	int32 GetSpottedCount() const { return SpottedCount; }
	bool IsCleared() const { return bCleared; }
	float GetClearSeconds() const { return ClearSeconds; }

protected:
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Seconds between the player's death and the level reopening. */
	UPROPERTY(EditDefaultsOnly, Category = "Death")
	float RestartDelay = 3.f;

	/** Seconds the result stays on screen before the level reopens. */
	UPROPERTY(EditDefaultsOnly, Category = "Goal")
	float ClearRestartDelay = 5.f;

private:
	void HandlePlayerDied(AARCharacterBase* Player);
	void RestartLevel();

	FTimerHandle RestartTimer;
	int32 SpottedCount = 0;
	bool bCleared = false;
	float ClearSeconds = 0.f;
};
