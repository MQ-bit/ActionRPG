// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ARStageClearWidget.generated.h"

class UTextBlock;

/** The result shown when the player reaches the goal. Built in code, so it needs no widget asset. */
UCLASS()
class ACTIONROGUELIKE_API UARStageClearWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** "ESCAPED", then the time as m:ss and the number of times enemies spotted the player. English: the default font has no Hangul. */
	static FString FormatResult(float Seconds, int32 Spotted);

	void SetResult(float Seconds, int32 Spotted);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Text;
};
