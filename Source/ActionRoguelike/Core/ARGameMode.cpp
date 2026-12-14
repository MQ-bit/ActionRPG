// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/ARGameMode.h"

#include "Character/ARCharacterBase.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "UI/ARStageClearWidget.h"

void AARGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	Super::HandleStartingNewPlayer_Implementation(NewPlayer);

	if (AARCharacterBase* Player = NewPlayer ? Cast<AARCharacterBase>(NewPlayer->GetPawn()) : nullptr)
	{
		Player->OnDied.AddUObject(this, &AARGameMode::HandlePlayerDied);
	}
}

void AARGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(RestartTimer);
	Super::EndPlay(EndPlayReason);
}

void AARGameMode::StageCleared(APawn* Player)
{
	if (bCleared || !Player)
	{
		return;
	}
	bCleared = true;
	ClearSeconds = GetWorld()->GetTimeSeconds();
	GetWorldTimerManager().ClearTimer(RestartTimer);

	if (APlayerController* PC = Cast<APlayerController>(Player->GetController()))
	{
		Player->DisableInput(PC);
		if (UARStageClearWidget* Widget = CreateWidget<UARStageClearWidget>(PC, UARStageClearWidget::StaticClass()))
		{
			Widget->SetResult(ClearSeconds, SpottedCount);
			Widget->AddToViewport(10);
		}
	}
	GetWorldTimerManager().SetTimer(RestartTimer, this, &AARGameMode::RestartLevel, ClearRestartDelay);
}

void AARGameMode::HandlePlayerDied(AARCharacterBase* Player)
{
	if (bCleared)
	{
		return;
	}
	// shortcut: reopens the level, no respawn or checkpoint; upgrade when a run/save flow exists.
	GetWorldTimerManager().SetTimer(RestartTimer, this, &AARGameMode::RestartLevel, RestartDelay);
}

void AARGameMode::RestartLevel()
{
	// The name without the PIE prefix, so it also works in the editor.
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
}
