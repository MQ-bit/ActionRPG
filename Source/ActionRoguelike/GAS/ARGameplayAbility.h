// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayTagContainer.h"
#include "ARGameplayAbility.generated.h"

/** Ability base. InputTag links an input action to this ability through the ASC. */
UCLASS(Abstract)
class ACTIONROGUELIKE_API UARGameplayAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UARGameplayAbility();

	const FGameplayTag& GetInputTag() const { return InputTag; }
	float GetEnergyCost() const { return EnergyCost; }

	virtual bool CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual void ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override;

protected:
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	FGameplayTag InputTag;

	/** Energy the ability takes when it commits; it cannot start with less. 0 = free. */
	UPROPERTY(EditDefaultsOnly, Category = "Cost", meta = (ClampMin = "0"))
	float EnergyCost = 0.f;
};
