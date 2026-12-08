// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/ARAlertMarkerWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

void UARAlertMarkerWidget::SetMarker(const ARAlert::FMarker& Marker)
{
	// The controller can push a value before Slate asks for the widget.
	BuildTree();
	Glyph->SetText(FText::FromString(FString::Chr(Marker.Glyph)));
	Glyph->SetColorAndOpacity(FSlateColor(Marker.Color));
	Bar->SetPercent(Marker.Fill);
	Bar->SetFillColorAndOpacity(Marker.Color);
}

TSharedRef<SWidget> UARAlertMarkerWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UARAlertMarkerWidget::BuildTree()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transactional);
	}
	if (WidgetTree->RootWidget)
	{
		return;
	}

	UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Box"));

	Glyph = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Glyph"));
	Glyph->SetJustification(ETextJustify::Center);
	Glyph->SetShadowOffset(FVector2D(1.f, 1.f));
	Glyph->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.8f));
	FSlateFontInfo Font = Glyph->GetFont();
	Font.Size = 22;
	Glyph->SetFont(Font);
	Box->AddChildToVerticalBox(Glyph)->SetHorizontalAlignment(HAlign_Center);

	USizeBox* BarSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("BarSize"));
	BarSize->SetWidthOverride(44.f);
	BarSize->SetHeightOverride(5.f);
	Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("Bar"));
	BarSize->AddChild(Bar);
	UVerticalBoxSlot* BarSlot = Box->AddChildToVerticalBox(BarSize);
	BarSlot->SetHorizontalAlignment(HAlign_Center);
	// Clears the health bar (10 px tall, centered on the same anchor) below.
	BarSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 9.f));

	WidgetTree->RootWidget = Box;
}
