// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/ARAlert.h"
#include "ARAlertMarkerWidget.generated.h"

class UProgressBar;
class UTextBlock;

/** The alert marker above an enemy: '?' or '!' over a bar that shows the alert gauge. Built in code, so it needs no widget asset. */
UCLASS()
class ACTIONROGUELIKE_API UARAlertMarkerWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetMarker(const ARAlert::FMarker& Marker);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Glyph;

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> Bar;
};
