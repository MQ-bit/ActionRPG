// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "AREnergyBarWidget.generated.h"

class AARCharacterBase;
class UARAttributeSet;
class UProgressBar;

/** Energy bar at the top centre of the screen. Built in code, so it needs no widget asset. */
UCLASS()
class ACTIONROGUELIKE_API UAREnergyBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows the character's current Energy and follows its changes. Rebinding replaces the previous character. */
	void BindToCharacter(AARCharacterBase* Character);

	/** Blinks the bar red twice: a power was asked for without the energy it costs. */
	void FlashInsufficient();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeDestruct() override;

private:
	void BuildTree();
	void HandleEnergyChanged(float OldValue, float NewValue, float MaxEnergy);
	void Unbind();
	void StepFlash();

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> Bar;

	TWeakObjectPtr<UARAttributeSet> BoundSet;
	FTimerHandle FlashTimer;
	int32 FlashStepsLeft = 0;
	FSlateColor BackgroundTint;
};
