// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ARCrosshairWidget.generated.h"

class UImage;

/**
 * Reticle at the screen centre: a dot, always shown (a pull takes the prop nearest it), and four short ticks while aiming. The throw
 * traces from the view centre (UARThrowComponent::GetAimTarget), so the prop lands where the dot points. Built in code, so it needs no
 * widget asset.
 */
UCLASS()
class ACTIONROGUELIKE_API UARCrosshairWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows the ticks while aiming and hides them otherwise; the dot stays. */
	void SetAiming(bool bAiming);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> Ticks;
};
