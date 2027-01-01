// Copyright Epic Games, Inc. All Rights Reserved.

#include "Dev/ARTestPanel.h"

#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	constexpr int32 FontSize = 11;
	const FMargin LinePadding(0.f, 2.f);
	const FMargin ButtonPadding(6.f, 2.f);
	const FMargin ButtonGap(4.f, 0.f, 0.f, 0.f);
	const FMargin TitleGap(0.f, 0.f, 16.f, 0.f);
	const FLinearColor PanelColor(0.02f, 0.02f, 0.03f, 0.8f);
	const FLinearColor ButtonColor(0.9f, 0.95f, 1.f);
	const FLinearColor ChosenColor(0.4f, 1.6f, 4.f);
}

UARTestPanel* UARTestPanel::Open(APlayerController* Player)
{
	UARTestPanel* Panel = Player ? CreateWidget<UARTestPanel>(Player) : nullptr;
	if (Panel)
	{
		Panel->AddToViewport();
		Panel->SetShown(true);
	}
	return Panel;
}

void UARTestPanel::SetShown(bool bShown)
{
	SetVisibility(bShown ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (APlayerController* Player = GetOwningPlayer())
	{
		Player->SetShowMouseCursor(bShown);
		if (bShown)
		{
			Player->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false));
		}
		else
		{
			Player->SetInputMode(FInputModeGameOnly());
		}
	}
}

void UARTestPanel::SetRows(const TArray<FARTestPanelRow>& Rows)
{
	if (!Lines)
	{
		return;
	}
	Lines->ClearChildren();
	for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
	{
		const FARTestPanelRow& Row = Rows[RowIndex];
		const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox);
		if (!Row.Title.IsEmpty())
		{
			Line->AddSlot().FillWidth(1.f).VAlign(VAlign_Center).Padding(TitleGap)[SNew(STextBlock).Text(FText::FromString(Row.Title)).Font(FCoreStyle::GetDefaultFontStyle("Regular", FontSize))];
		}
		for (int32 ButtonIndex = 0; ButtonIndex < Row.Buttons.Num(); ++ButtonIndex)
		{
			Line->AddSlot().AutoWidth().Padding(ButtonGap)[MakeButton(Row, RowIndex, ButtonIndex)];
		}
		Lines->AddSlot().AutoHeight().Padding(LinePadding)[Line];
	}
}

void UARTestPanel::Press(int32 Row, int32 Button)
{
	Pressed = FIntPoint(Row, Button);
}

bool UARTestPanel::TakePress(int32& Row, int32& Button)
{
	if (!Pressed)
	{
		return false;
	}
	Row = Pressed->X;
	Button = Pressed->Y;
	Pressed.Reset();
	return true;
}

TSharedRef<SWidget> UARTestPanel::MakeButton(const FARTestPanelRow& Row, int32 RowIndex, int32 ButtonIndex)
{
	// Not focusable: the keyboard stays with the game.
	return SNew(SButton)
		.IsFocusable(false)
		.ButtonColorAndOpacity(ButtonIndex == Row.Active ? ChosenColor : ButtonColor)
		.ContentPadding(ButtonPadding)
		.OnClicked_Lambda([WeakThis = TWeakObjectPtr<UARTestPanel>(this), RowIndex, ButtonIndex]
			{
				if (UARTestPanel* Panel = WeakThis.Get())
				{
					Panel->Press(RowIndex, ButtonIndex);
				}
				return FReply::Handled();
			})
		[
			SNew(STextBlock).Text(FText::FromString(Row.Buttons[ButtonIndex])).Font(FCoreStyle::GetDefaultFontStyle("Bold", FontSize)).ColorAndOpacity(FLinearColor::White)
		];
}

TSharedRef<SWidget> UARTestPanel::RebuildWidget()
{
	return SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(12.f)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(PanelColor).Padding(10.f)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SAssignNew(Lines, SVerticalBox)
				]
			]
		];
}

void UARTestPanel::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Lines.Reset();
}
