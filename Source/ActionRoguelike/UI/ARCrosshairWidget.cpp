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
	const auto AddMark = [this, &AddImage](const FVector2D& Offset, const FVector2D& Size)
	{
		AddImage(Offset, Size + FVector2D(2.f * OutlineWidth), OutlineColor);
		Marks.Add(AddImage(Offset, Size, ReticleColor));
	};

	const float TickCentre = TickGap + TickLength * 0.5f;
	AddMark(FVector2D::ZeroVector, FVector2D(DotSize));
	AddMark(FVector2D(-TickCentre, 0.f), FVector2D(TickLength, TickWidth));
	AddMark(FVector2D(TickCentre, 0.f), FVector2D(TickLength, TickWidth));
	AddMark(FVector2D(0.f, -TickCentre), FVector2D(TickWidth, TickLength));
	AddMark(FVector2D(0.f, TickCentre), FVector2D(TickWidth, TickLength));
	WidgetTree->RootWidget = Canvas;
	SetVisibility(ESlateVisibility::Collapsed);
}
