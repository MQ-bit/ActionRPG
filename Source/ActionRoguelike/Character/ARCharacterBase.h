// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "ActiveGameplayEffectHandle.h"
#include "Core/ARTeam.h"
#include "Engine/TimerHandle.h"
#include "Actors/GASPCharacter.h"
#include "GenericTeamAgentInterface.h"
#include "ARCharacterBase.generated.h"

class AARCharacterBase;
class UAnimMontage;
class UARAbilitySystemComponent;
class UARAttributeSet;
class UARGameplayAbility;

DECLARE_MULTICAST_DELEGATE_OneParam(FAROnCharacterDied, AARCharacterBase*);

/** Shared base for player and enemy characters. Owns the ASC and attributes (single-player: no PlayerState ownership). */
UCLASS(Abstract)
class ACTIONROGUELIKE_API AARCharacterBase : public AGASPCharacter, public IAbilitySystemInterface, public IGenericTeamAgentInterface
{
	GENERATED_BODY()

public:
	explicit AARCharacterBase(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	virtual FGenericTeamId GetGenericTeamId() const override { return FGenericTeamId(TeamId); }
	virtual void SetGenericTeamId(const FGenericTeamId& InTeamId) override { TeamId = InTeamId.GetId(); }
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

	bool IsDead() const { return bDead; }

	/** Read access for UI (see UARHealthBarWidget). Change attributes only through Gameplay Effects. */
	UARAttributeSet* GetAttributeSet() const { return AttributeSet; }

	/** Broadcast once, when Health reaches 0. */
	FAROnCharacterDied OnDied;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Extra death handling for subclasses (called once, after the shared handling). */
	virtual void OnDeath() {}

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Abilities")
	TObjectPtr<UARAbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY()
	TObjectPtr<UARAttributeSet> AttributeSet;

	/** Granted in BeginPlay. Set in the character's data-only Blueprint. */
	UPROPERTY(EditDefaultsOnly, Category = "Abilities")
	TArray<TSubclassOf<UARGameplayAbility>> StartupAbilities;

	/** See ARTeam::Player / ARTeam::Enemy. A character without a team is hostile to nobody. */
	UPROPERTY(EditDefaultsOnly, Category = "Team")
	uint8 TeamId = ARTeam::NoTeam;

	/** Played when the character dies. Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Death")
	TObjectPtr<UAnimMontage> DeathMontage;

	/** Seconds Energy must stay unspent before it starts to refill. */
	UPROPERTY(EditDefaultsOnly, Category = "Energy", meta = (ClampMin = "0.05"))
	float EnergyRegenDelay = 1.5f;

	/** Energy refilled per second once the delay has passed. 0 = it never refills. */
	UPROPERTY(EditDefaultsOnly, Category = "Energy", meta = (ClampMin = "0"))
	float EnergyRegenPerSecond = 25.f;

private:
	void HandleHealthChanged(float OldValue, float NewValue, float MaxHealth);
	void HandleEnergyChanged(float OldValue, float NewValue, float MaxEnergy);
	void StartEnergyRegen();
	void StopEnergyRegen();
	void Die();

	FTimerHandle EnergyRegenTimer;
	FActiveGameplayEffectHandle EnergyRegenHandle;

	bool bDead = false;
};
