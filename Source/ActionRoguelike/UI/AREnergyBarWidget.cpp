// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/AREnergyBarWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Character/ARCharacterBase.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "GAS/ARAttributeSet.h"
#include "UI/ARHealthBarWidget.h"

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
	Super::NativeDestruct();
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
	Bar->SetFillColorAndOpacity(FLinearColor(0.9f, 0.95f, 1.f));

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
