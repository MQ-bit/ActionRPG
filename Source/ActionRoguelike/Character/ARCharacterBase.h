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
class USkeletalMesh;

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

	/**
	 * Knocked back by LaunchVelocity, then staggered for StunSeconds: abilities are canceled and blocked (State.Stunned), an AI
	 * controller's behavior tree stops and restarts afterward, StunMontage plays if set. A new hit restarts the stun. Ignored once dead or while knocked out.
	 */
	void Stagger(const FVector& LaunchVelocity, float StunSeconds);
	bool IsStunned() const;

	/** Falls over and lies unconscious (State.KnockedOut on top of the stun) for Seconds, getting up included. Ignored once dead or while knocked out. */
	void KnockOut(float Seconds);
	bool IsKnockedOut() const;

	/** Read access for UI (see UARHealthBarWidget). Change attributes only through Gameplay Effects. */
	UARAttributeSet* GetAttributeSet() const { return AttributeSet; }

	/** Broadcast once, when Health reaches 0. */
	FAROnCharacterDied OnDied;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Landed(const FHitResult& Hit) override;
	virtual void OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode = 0) override;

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

	/** Clothes and gear drawn over the body mesh; each one follows the body's pose by bone name. Set in the data-only Blueprint. */
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TArray<TObjectPtr<USkeletalMesh>> FollowerMeshes;

	/** Played when the character dies. Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Death")
	TObjectPtr<UAnimMontage> DeathMontage;

	/** Seconds of DeathMontage before physics takes over. Later, the clip bends the spine past the joint limits and the body springs up. */
	UPROPERTY(EditDefaultsOnly, Category = "Death", meta = (ClampMin = "0.01"))
	float DeathRagdollDelay = 0.2f;

	/** Played while staggered (see Stagger) and stopped when it ends. Optional: the stun works without it. */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Reaction")
	TObjectPtr<UAnimMontage> StunMontage;

	/** Falling over, played by KnockOut. Auto blend out must be off: the body lies in its last pose. */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Reaction")
	TObjectPtr<UAnimMontage> KnockOutMontage;

	/** Getting up from the last pose of KnockOutMontage; ends with the knockout. */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Reaction")
	TObjectPtr<UAnimMontage> GetUpMontage;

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
	/** Physics takes the body over. A mesh without a physics asset stays as it is. */
	void StartRagdoll();
	void BeginStun(float Seconds, UAnimMontage* Montage);
	void EndStun();
	void GetUp();

	/** Props and shots hit the body where it lies, not the upright capsule. Only on the ground: it turns movement off. */
	void LieDownCollision();
	void StandUpCollision();
	/** A knocked out body can be walked through, until it is awake and nobody stands in it. */
	void BlockPawnsWhenClear();

	FTimerHandle EnergyRegenTimer;
	FTimerHandle StunTimer;
	FTimerHandle GetUpTimer;
	FTimerHandle StandUpTimer;
	FTimerHandle RagdollTimer;
	/** The stun stopped a running behavior tree, so its end restarts it. */
	bool bStunStoppedBrain = false;
	FActiveGameplayEffectHandle EnergyRegenHandle;

	bool bDead = false;
};
