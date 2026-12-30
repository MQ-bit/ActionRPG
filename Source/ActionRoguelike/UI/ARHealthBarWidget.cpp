// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/ARHealthBarWidget.h"

#include "Character/ARCharacterBase.h"
#include "Components/ProgressBar.h"
#include "GAS/ARAttributeSet.h"
#include "UI/ARBarPercent.h"

void UARHealthBarWidget::BindToCharacter(AARCharacterBase* Character)
{
	Unbind();

	UARAttributeSet* Set = Character ? Character->GetAttributeSet() : nullptr;
	if (!Set)
	{
		return;
	}

	BoundSet = Set;
	Set->OnHealthChanged.AddUObject(this, &UARHealthBarWidget::HandleHealthChanged);
	SetPercent(ARBar::Percent(Set->GetHealth(), Set->GetMaxHealth()));
}

void UARHealthBarWidget::NativeDestruct()
{
	Unbind();
	Super::NativeDestruct();
}

void UARHealthBarWidget::HandleHealthChanged(float OldValue, float NewValue, float MaxHealth)
{
	SetPercent(ARBar::Percent(NewValue, MaxHealth));
}

void UARHealthBarWidget::SetPercent(float Percent)
{
	if (HealthBar)
	{
		HealthBar->SetPercent(Percent);
	}
}

void UARHealthBarWidget::Unbind()
{
	if (UARAttributeSet* Set = BoundSet.Get())
	{
		Set->OnHealthChanged.RemoveAll(this);
	}
	BoundSet.Reset();
}
