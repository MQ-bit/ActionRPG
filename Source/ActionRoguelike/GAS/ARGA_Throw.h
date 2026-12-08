// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/ARGameplayAbility.h"
#include "ARGA_Throw.generated.h"

class UAnimMontage;

/**
 * Throws one bottle from the avatar's UARThrowComponent at its pending target. Holds State.Throwing (attack and parkour wait for it);
 * a crouched thrower stays crouched. The bottle leaves ReleaseDelaySeconds after the start, at the montage's release frame when there
 * is a montage; without one the ability ends right after the release (tests, missing animation).
 */
UCLASS()
class ACTIONROGUELIKE_API UARGA_Throw : public UARGameplayAbility
{
	GENERATED_BODY()

public:
	UARGA_Throw();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

protected:
	UFUNCTION()
	void OnRelease();

	UFUNCTION()
	void OnMontageDone();

	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	TObjectPtr<UAnimMontage> ThrowMontage;

	/** Seconds from the start of the throw to the bottle leaving the hand: the montage's release frame. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float ReleaseDelaySeconds = 0.2f;

private:
	FVector Target = FVector::ZeroVector;
	bool bReleased = false;
};
