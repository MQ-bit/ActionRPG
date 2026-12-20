// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/AREnergyBarWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Character/ARCharacterBase.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "GAS/ARAttributeSet.h"
#include "TimerManager.h"
#include "UI/ARHealthBarWidget.h"

namespace
{
	const FLinearColor FillColor(0.9f, 0.95f, 1.f);
	const FLinearColor InsufficientColor(1.f, 0.25f, 0.2f);
	constexpr float FlashStepSeconds = 0.12f;
}

void UAREnergyBarWidget::BindToCharacter(AARCharacterBase* Character)
{
	Unbind();
	BuildTree();

	UARAttributeSet* Set = Character ? Character->GetAttributeSet() : nullptr;
	if (!Set)
	{
		return;
	}

	BoundSet = Set;
	Set->OnEnergyChanged.AddUObject(this, &UAREnergyBarWidget::HandleEnergyChanged);
	HandleEnergyChanged(Set->GetEnergy(), Set->GetEnergy(), Set->GetMaxEnergy());
}

TSharedRef<SWidget> UAREnergyBarWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UAREnergyBarWidget::NativeDestruct()
{
	Unbind();
	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FlashTimer);
	}
	Super::NativeDestruct();
}

void UAREnergyBarWidget::FlashInsufficient()
{
	const UWorld* World = GetWorld();
	if (!Bar || !World)
	{
		return;
	}
	// Two blinks: red, back, red, back.
	FlashStepsLeft = 4;
	StepFlash();
	World->GetTimerManager().SetTimer(FlashTimer, this, &UAREnergyBarWidget::StepFlash, FlashStepSeconds, true);
}

void UAREnergyBarWidget::StepFlash()
{
	--FlashStepsLeft;
	const bool bRed = FlashStepsLeft % 2 == 1;
	Bar->SetFillColorAndOpacity(bRed ? InsufficientColor : FillColor);
	// The background too: an empty bar has no fill to colour.
	FProgressBarStyle Style = Bar->GetWidgetStyle();
	Style.BackgroundImage.TintColor = bRed ? FSlateColor(InsufficientColor) : BackgroundTint;
	Bar->SetWidgetStyle(Style);
	if (FlashStepsLeft <= 0)
	{
		if (const UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(FlashTimer);
		}
	}
}

void UAREnergyBarWidget::BuildTree()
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
	Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("EnergyBar"));
	Bar->SetFillColorAndOpacity(FillColor);
	BackgroundTint = Bar->GetWidgetStyle().BackgroundImage.TintColor;

	UCanvasPanelSlot* BarSlot = Canvas->AddChildToCanvas(Bar);
	BarSlot->SetAnchors(FAnchors(0.5f, 0.f));
	BarSlot->SetAlignment(FVector2D(0.5f, 0.f));
	BarSlot->SetPosition(FVector2D(0.f, 48.f));
	BarSlot->SetSize(FVector2D(260.f, 8.f));
	WidgetTree->RootWidget = Canvas;

	// The canvas covers the screen: it must not take clicks meant for what is under it.
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UAREnergyBarWidget::HandleEnergyChanged(float OldValue, float NewValue, float MaxEnergy)
{
	Bar->SetPercent(UARHealthBarWidget::ComputeHealthPercent(NewValue, MaxEnergy));
}

void UAREnergyBarWidget::Unbind()
{
	if (UARAttributeSet* Set = BoundSet.Get())
	{
		Set->OnEnergyChanged.RemoveAll(this);
	}
	BoundSet.Reset();
}
