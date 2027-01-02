// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ARCrosshairWidget.generated.h"

class UImage;
class UWidget;

enum class EARReticle : uint8
{
	Hidden,
	Normal,
	/** The stun gun would stop nobody: only the dot is left. */
	NoTarget,
	/** The stun gun would knock out what it points at. */
	KnockOut,
	/** The stun gun cannot shoot yet. */
	Recharging,
	/** First person without aiming: a still point for the eyes eases motion sickness. */
	Dot,
};

/**
 * Reticle at the screen centre, shown while aiming: a dot and four short ticks. First person always keeps the dot. The throw traces from the view centre
 * (UARThrowComponent::GetAimTarget), so the prop lands where the dot points. Built in code, so it needs no widget asset.
 */
UCLASS()
class ACTIONROGUELIKE_API UARCrosshairWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetReticle(EARReticle Reticle);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();

	/** The dot and the ticks, without their dark rims. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> Marks;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> Ticks;

	EARReticle Shown = EARReticle::Hidden;
};
