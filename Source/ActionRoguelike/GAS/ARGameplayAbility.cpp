// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGameplayAbility.h"

#include "AbilitySystemComponent.h"
#include "GAS/ARAttributeSet.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARGE_Energy.h"

UARGameplayAbility::UARGameplayAbility()
{
	// A dead or staggered character cannot use abilities.
	ActivationBlockedTags.AddTag(TAG_State_Dead.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Stunned.GetTag());
}

bool UARGameplayAbility::CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CheckCost(Handle, ActorInfo, OptionalRelevantTags))
	{
		return false;
	}
	if (EnergyCost <= 0.f)
	{
		return true;
	}
	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	return ASC && ASC->GetNumericAttribute(UARAttributeSet::GetEnergyAttribute()) >= EnergyCost;
}

void UARGameplayAbility::ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	Super::ApplyCost(Handle, ActorInfo, ActivationInfo);

	UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (EnergyCost <= 0.f || !ASC)
	{
		return;
	}
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UARGE_EnergyChange::StaticClass(), 1.f, ASC->MakeEffectContext());
	if (Spec.IsValid())
	{
		Spec.Data->SetSetByCallerMagnitude(TAG_Data_Energy.GetTag(), -EnergyCost);
		ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}
}
