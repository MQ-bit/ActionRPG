// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGE_StunGunCooldown.h"

#include "GAS/ARGameplayTags.h"
#include "GameplayEffectComponents/TargetTagsGameplayEffectComponent.h"

UARGE_StunGunCooldown::UARGE_StunGunCooldown()
{
	FSetByCallerFloat Seconds;
	Seconds.DataTag = TAG_Data_Cooldown.GetTag();
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(Seconds);

	UTargetTagsGameplayEffectComponent* TargetTags = CreateDefaultSubobject<UTargetTagsGameplayEffectComponent>(TEXT("TargetTags"));
	GEComponents.Add(TargetTags);
	FInheritedTagContainer Granted;
	Granted.AddTag(TAG_Cooldown_StunGun.GetTag());
	TargetTags->SetAndApplyTargetTagChanges(Granted);
}
