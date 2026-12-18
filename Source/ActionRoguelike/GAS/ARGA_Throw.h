// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/ARGameplayAbility.h"
#include "ARGA_Throw.generated.h"

class UAnimInstance;
class UAnimMontage;
class UARThrowStyle;

/**
 * Launches the prop the avatar's UARThrowComponent holds at its pending target, for EnergyCost. Holds State.Throwing (attack and parkour
 * wait for it); a crouched thrower stays crouched. Animation and timing come from the component's equipped UARThrowStyle: the prop leaves
 * its ReleaseDelaySeconds after the start; without a montage the ability ends right after the release (tests, missing animation). The energy is taken at the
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

	virtual void OnAvatarSet(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;

	/** Equips Styles[Index] on the avatar's throw component, from the next throw on. False mid-aim, mid-throw or when there is no such style. */
	bool EquipStyle(int32 Index);
	int32 GetStyleCount() const { return Styles.Num(); }

protected:
	UFUNCTION()
	void OnRelease();

	/** The ability follows Montage: its blend out ends the throw. */
	void WatchMontage(UAnimInstance& Anim, UAnimMontage* Montage);
	void OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 PlaybackId);

	/** True when the avatar stands still on the ground, uncrouched, with no move input. */
	bool IsStandingStill() const;
	/** Standing throw: on a move input or speed, hands the throw over to the style's UpperBodyMontage at the same position. */
	void UpdateStandingLegs();

	/**
	 * Ways to throw the player can switch between; the first is equipped when the ability is given. A style's StandingMontage plays
	 * instead of its UpperBodyMontage when the thrower stands still on the ground (not crouched): the legs and hips brace with the push.
	 * A move input or speed above StandingMaxSpeed hands over to UpperBodyMontage at the same position and blends the standing one out
	 * over LegsBlendOutSeconds, back to the legs of the locomotion. Both montages share a slot group, so only one plays at a time.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	TArray<TObjectPtr<UARThrowStyle>> Styles;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float StandingMaxSpeed = 10.f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float LegsBlendOutSeconds = 0.25f;

private:
	/** The style this activation plays, fixed at its start. */
	UPROPERTY(Transient)
	TObjectPtr<const UARThrowStyle> ActiveStyle;

	FVector Target = FVector::ZeroVector;
	bool bReleased = false;
	FTimerHandle StandingLegsTimer;
	uint32 MontagePlaybackId = 0;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> PlayingMontage;
};
