// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/ARCrosshairWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"

namespace
{
	const FLinearColor ReticleColor(1.f, 1.f, 1.f, 0.9f);
	const FLinearColor KnockOutColor(0.05f, 0.45f, 1.f, 1.f);
	constexpr float RechargingOpacity = 0.35f;
	// A dark rim under each mark keeps the reticle readable on the pale walls.
	const FLinearColor OutlineColor(0.f, 0.f, 0.f, 0.5f);
	constexpr float OutlineWidth = 1.f;
	constexpr float DotSize = 4.f;
	constexpr float TickLength = 8.f;
	constexpr float TickWidth = 2.f;
	constexpr float TickGap = 6.f;
}

void UARCrosshairWidget::SetReticle(EARReticle Reticle)
{
	if (Reticle == Shown)
	{
		return;
	}
	Shown = Reticle;
	// Hit-test invisible: the reticle must not take clicks meant for what is under it.
	SetVisibility(Reticle == EARReticle::Hidden ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	SetRenderOpacity(Reticle == EARReticle::Recharging ? RechargingOpacity : 1.f);
	if (Ticks)
	{
		Ticks->SetVisibility(Reticle == EARReticle::NoTarget || Reticle == EARReticle::Dot ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	for (UImage* Mark : Marks)
	{
		Mark->SetColorAndOpacity(Reticle == EARReticle::KnockOut ? KnockOutColor : ReticleColor);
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
	UCanvasPanel* TickPanel = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Ticks"));
	UCanvasPanelSlot* TickSlot = Canvas->AddChildToCanvas(TickPanel);
	TickSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
	TickSlot->SetOffsets(FMargin(0.f));
	Ticks = TickPanel;

	const auto AddImage = [this](UCanvasPanel* Panel, const FVector2D& Offset, const FVector2D& Size, const FLinearColor& Color)
	{
		UImage* Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		Image->SetColorAndOpacity(Color);
		UCanvasPanelSlot* ImageSlot = Panel->AddChildToCanvas(Image);
		ImageSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		ImageSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		ImageSlot->SetPosition(Offset);
		ImageSlot->SetSize(Size);
		return Image;
	};
	const auto AddMark = [this, &AddImage](UCanvasPanel* Panel, const FVector2D& Offset, const FVector2D& Size)
	{
		AddImage(Panel, Offset, Size + FVector2D(2.f * OutlineWidth), OutlineColor);
		Marks.Add(AddImage(Panel, Offset, Size, ReticleColor));
	};

	const float TickCentre = TickGap + TickLength * 0.5f;
	AddMark(Canvas, FVector2D::ZeroVector, FVector2D(DotSize));
	AddMark(TickPanel, FVector2D(-TickCentre, 0.f), FVector2D(TickLength, TickWidth));
	AddMark(TickPanel, FVector2D(TickCentre, 0.f), FVector2D(TickLength, TickWidth));
	AddMark(TickPanel, FVector2D(0.f, -TickCentre), FVector2D(TickWidth, TickLength));
	AddMark(TickPanel, FVector2D(0.f, TickCentre), FVector2D(TickWidth, TickLength));
	WidgetTree->RootWidget = Canvas;
	SetVisibility(ESlateVisibility::Collapsed);
}
