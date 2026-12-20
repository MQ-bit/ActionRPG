// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ARCrosshairWidget.generated.h"

/**
 * Reticle at the screen centre, shown only while aiming: a dot and four short ticks. The throw traces from the view centre
 * (UARThrowComponent::GetAimTarget), so the prop lands where the dot points. Built in code, so it needs no widget asset.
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
