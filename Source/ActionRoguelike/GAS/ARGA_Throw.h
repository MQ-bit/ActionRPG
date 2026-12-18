// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/ARGameplayAbility.h"
#include "ARGA_Throw.generated.h"

class UAnimInstance;
class UAnimMontage;

/**
 * Launches the prop the avatar's UARThrowComponent holds at its pending target, for EnergyCost. Holds State.Throwing (attack and parkour
 * wait for it); a crouched thrower stays crouched. The prop leaves ReleaseDelaySeconds after the start, at the montage's release frame
 * when there is a montage; without one the ability ends right after the release (tests, missing animation). The energy is taken at the
 * release: an ability cut before it costs nothing and the prop goes back to where it lay.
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

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	UFUNCTION()
	void OnRelease();

	/** The ability follows Montage: its blend out ends the throw. */
	void WatchMontage(UAnimInstance& Anim, UAnimMontage* Montage);
	void OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 PlaybackId);

	/** True when the avatar stands still on the ground, uncrouched, with no move input. */
	bool IsStandingStill() const;
	/** Standing throw: on a move input or speed, hands the throw over to ThrowMontage at the same position. */
	void UpdateStandingLegs();

	/** Upper-body throw (UpperBody slot); the legs keep the locomotion. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	TObjectPtr<UAnimMontage> ThrowMontage;

	/**
	 * Same clip on a full-body slot, played instead of ThrowMontage when the thrower stands still on the ground (not crouched): the legs
	 * and hips brace with the push. A move input or speed above StandingMaxSpeed hands over to ThrowMontage at the same position and
	 * blends this one out over LegsBlendOutSeconds, back to the legs of the locomotion. Both montages share a slot group, so only one
	 * plays at a time. Optional.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	TObjectPtr<UAnimMontage> StandingThrowMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float StandingMaxSpeed = 10.f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float LegsBlendOutSeconds = 0.25f;

	/** Seconds from the start of the throw to the prop leaving the hand: the montage's release frame. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float ReleaseDelaySeconds = 0.2f;

private:
	FVector Target = FVector::ZeroVector;
	bool bReleased = false;
	FTimerHandle StandingLegsTimer;
	uint32 MontagePlaybackId = 0;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> PlayingMontage;
};
