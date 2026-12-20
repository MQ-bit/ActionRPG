// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ARCrosshairWidget.generated.h"

/**
 * Aim reticle at the screen centre: a dot and four short ticks. The throw traces from the view centre (UARThrowComponent::GetAimTarget),
 * so the prop lands where the dot points. Built in code, so it needs no widget asset; the owner shows and hides it.
 */
UCLASS()
class ACTIONROGUELIKE_API UARCrosshairWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows the reticle while aiming and hides it otherwise. */
	void SetAiming(bool bAiming);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
};
