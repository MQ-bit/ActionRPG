// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/ARCrosshairWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"

namespace
{
	const FLinearColor ReticleColor(1.f, 1.f, 1.f, 0.9f);
	// A dark rim under each mark keeps the reticle readable on the pale walls.
	const FLinearColor OutlineColor(0.f, 0.f, 0.f, 0.5f);
	constexpr float OutlineWidth = 1.f;
	constexpr float DotSize = 4.f;
	constexpr float TickLength = 8.f;
	constexpr float TickWidth = 2.f;
	constexpr float TickGap = 6.f;
}

void UARCrosshairWidget::SetAiming(bool bAiming)
{
	const ESlateVisibility Wanted = bAiming ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	for (UImage* Tick : Ticks)
	{
		if (Tick->GetVisibility() != Wanted)
		{
			Tick->SetVisibility(Wanted);
		}
	}
}

TSharedRef<SWidget> UARCrosshairWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UARCrosshairWidget::BuildTree()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transactional);
	}
	if (WidgetTree->RootWidget)
	{
		return;
	}

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Canvas"));
	const auto AddImage = [this, Canvas](const FVector2D& Offset, const FVector2D& Size, const FLinearColor& Color)
	{
		UImage* Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		Image->SetColorAndOpacity(Color);
		UCanvasPanelSlot* ImageSlot = Canvas->AddChildToCanvas(Image);
		ImageSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		ImageSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		ImageSlot->SetPosition(Offset);
		ImageSlot->SetSize(Size);
		return Image;
	};
	const auto AddMark = [&AddImage](const FVector2D& Offset, const FVector2D& Size, TArray<TObjectPtr<UImage>>* Into)
	{
		UImage* Outline = AddImage(Offset, Size + FVector2D(2.f * OutlineWidth), OutlineColor);
		UImage* Mark = AddImage(Offset, Size, ReticleColor);
		if (Into)
		{
			Into->Add(Outline);
			Into->Add(Mark);
		}
	};

	const float TickCentre = TickGap + TickLength * 0.5f;
	AddMark(FVector2D::ZeroVector, FVector2D(DotSize), nullptr);
	AddMark(FVector2D(-TickCentre, 0.f), FVector2D(TickLength, TickWidth), &Ticks);
	AddMark(FVector2D(TickCentre, 0.f), FVector2D(TickLength, TickWidth), &Ticks);
	AddMark(FVector2D(0.f, -TickCentre), FVector2D(TickWidth, TickLength), &Ticks);
	AddMark(FVector2D(0.f, TickCentre), FVector2D(TickWidth, TickLength), &Ticks);
	WidgetTree->RootWidget = Canvas;
	// Hit-test invisible: the reticle must not take clicks meant for what is under it.
	SetVisibility(ESlateVisibility::HitTestInvisible);
	SetAiming(false);
}
