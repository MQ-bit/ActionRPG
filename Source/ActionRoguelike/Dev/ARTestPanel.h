// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ARTestPanel.generated.h"

class SVerticalBox;

/** One line of the panel: a title, which may be empty, and its buttons. */
USTRUCT(BlueprintType)
struct FARTestPanelRow
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Test Panel")
	FString Title;

	UPROPERTY(BlueprintReadWrite, Category = "Test Panel")
	TArray<FString> Buttons;

	/** The button shown as the chosen one. */
	UPROPERTY(BlueprintReadWrite, Category = "Test Panel")
	int32 Active = INDEX_NONE;
};

/** Test aid for practice maps: rows of buttons at the left of the screen. The map's own script fills it and does what a button stands for; the game's keys keep working meanwhile. */
UCLASS()
class UARTestPanel : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Test Panel")
	static UARTestPanel* Open(APlayerController* Player);

	UFUNCTION(BlueprintCallable, Category = "Test Panel")
	void SetRows(const TArray<FARTestPanelRow>& Rows);

	/** Shown, the mouse points at buttons; hidden, it turns the view again. */
	UFUNCTION(BlueprintCallable, Category = "Test Panel")
	void SetShown(bool bShown);

	UFUNCTION(BlueprintCallable, Category = "Test Panel")
	void Press(int32 Row, int32 Button);

	/** The last press, once. Asked for and not sent: garbage collection drops a script's delegate binding unless the script keeps the panel, and with it the level, alive. */
	UFUNCTION(BlueprintCallable, Category = "Test Panel")
	bool TakePress(int32& Row, int32& Button);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	TSharedRef<SWidget> MakeButton(const FARTestPanelRow& Row, int32 RowIndex, int32 ButtonIndex);

	TSharedPtr<SVerticalBox> Lines;
	TOptional<FIntPoint> Pressed;
};
