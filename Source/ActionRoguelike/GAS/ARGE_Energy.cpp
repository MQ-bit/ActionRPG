// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGE_Energy.h"

#include "GAS/ARAttributeSet.h"
#include "GAS/ARGameplayTags.h"

namespace
{
	void AddEnergyModifier(UGameplayEffect& Effect)
	{
		FSetByCallerFloat SetByCaller;
		SetByCaller.DataTag = TAG_Data_Energy.GetTag();

		FGameplayModifierInfo Modifier;
		Modifier.Attribute = UARAttributeSet::GetEnergyAttribute();
		Modifier.ModifierOp = EGameplayModOp::Additive;
		Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
		Effect.Modifiers.Add(Modifier);
	}
}

UARGE_EnergyChange::UARGE_EnergyChange()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	AddEnergyModifier(*this);
}

UARGE_EnergyRegen::UARGE_EnergyRegen()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	Period.Value = PeriodSeconds;
	// The owner keeps the effect's handle to remove it when Energy is full; an execution inside the apply call would run before it has the handle.
	bExecutePeriodicEffectOnApplication = false;
	AddEnergyModifier(*this);
}
