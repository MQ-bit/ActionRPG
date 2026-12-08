// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/ARStageClearWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/BorderSlot.h"
#include "Components/TextBlock.h"

FString UARStageClearWidget::FormatResult(float Seconds, int32 Spotted)
{
	const int32 Whole = FMath::Max(0, FMath::FloorToInt32(Seconds));
	return FString::Printf(TEXT("ESCAPED\nTime %d:%02d    Spotted %d"), Whole / 60, Whole % 60, Spotted);
}

void UARStageClearWidget::SetResult(float Seconds, int32 Spotted)
{
	BuildTree();
	Text->SetText(FText::FromString(FormatResult(Seconds, Spotted)));
}

TSharedRef<SWidget> UARStageClearWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UARStageClearWidget::BuildTree()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transactional);
	}
	if (WidgetTree->RootWidget)
	{
		return;
	}

	// A full-screen dim layer with the text centered on it.
	UBorder* Dim = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Dim"));
	Dim->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.55f));

	Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Result"));
	Text->SetJustification(ETextJustify::Center);
	Text->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 1.f, 0.85f)));
	FSlateFontInfo Font = Text->GetFont();
	Font.Size = 40;
	Text->SetFont(Font);

	UBorderSlot* TextSlot = Cast<UBorderSlot>(Dim->AddChild(Text));
	TextSlot->SetHorizontalAlignment(HAlign_Center);
	TextSlot->SetVerticalAlignment(VAlign_Center);
	WidgetTree->RootWidget = Dim;
}
