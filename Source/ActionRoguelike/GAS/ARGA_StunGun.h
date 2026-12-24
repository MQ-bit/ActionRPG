// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/ARGameplayAbility.h"
#include "ARGA_StunGun.generated.h"

class AARCharacterBase;
class UAnimSequenceBase;
class UNiagaraSystem;
class USoundBase;

enum class EARStunShot : uint8
{
	/** Nobody is hit, or one who is out already. */
	NoEffect,
	Stagger,
	KnockOut,
};

/**
 * Stun gun, active from the trigger press to just after the shot. While active it holds State.GunAiming, which the player's camera,
 * facing and reticle follow; ReleaseTrigger shoots, a cancel does not. A hit takes no health: an enemy that is surprised (not hunting,
 * shot from outside its sight cone) is knocked out, any other hostile character staggers; an enemy then searches where the shot came
 * from. One charge: a shot starts Cooldown.StunGun; the gun can be aimed while it recharges but does not shoot.
 */
UCLASS()
class ACTIONROGUELIKE_API UARGA_StunGun : public UARGameplayAbility
{
	GENERATED_BODY()

public:
	UARGA_StunGun();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;

	/** Always passes: the charge gates the shot (IsCharged), not the aim. */
	virtual bool CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual void ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override;

	/** Shoots as soon as the gun is up (RaiseSeconds after the press). */
	void ReleaseTrigger();

	bool IsCharged() const;

	/**
	 * The hostile character a shot would hit now, or null. The shot flies from the shoulder toward the point under the camera's centre,
	 * up to Range, and stops at the first thing in its way (OutHit).
	 */
	AARCharacterBase* TraceShot(FHitResult& OutHit) const;

	/** What a charged shot would do now. */
	EARStunShot PredictShot() const;

protected:
	UFUNCTION()
	void Shoot();

	UFUNCTION()
	void EndAim();

	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun", meta = (ClampMin = "0"))
	float Range = 800.f;

	/** Seconds until a shot is ready again. Longer than StaggerSeconds, or one enemy could be held in place forever. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun", meta = (ClampMin = "0.1"))
	float RechargeSeconds = 4.f;

	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun", meta = (ClampMin = "0"))
	float StaggerSeconds = 1.f;

	/** How long a surprised enemy is out, falling (1.6 s) and getting up (2 s) included. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun", meta = (ClampMin = "4"))
	float KnockOutSeconds = 10.f;

	/** How far (cm) enemies hear a shot. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun", meta = (ClampMin = "0"))
	float NoiseRadius = 400.f;

	/** A quick tap still raises the gun this long before it shoots. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun", meta = (ClampMin = "0"))
	float RaiseSeconds = 0.2f;

	/** The aim view stays this long after the shot. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun", meta = (ClampMin = "0.01"))
	float FollowThroughSeconds = 0.35f;

	/** Height (cm) of the held gun above the capsule's centre; a crouched shot clears 1 m cover. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun")
	float ShoulderHeight = 50.f;

	/** Radius (cm) of the swept shot. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun", meta = (ClampMin = "0"))
	float ShotRadius = 5.f;

	/** Recoil baked onto the pistol hold (Tools/Gasp/bake_stun_gun_recoil.py); an additive clip would weaken the hold in the shared slot. Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun")
	TObjectPtr<UAnimSequenceBase> FireAnim;

	/** Bolt from the muzzle along the component's X to its vector parameter User.BeamEnd. Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun|Effects")
	TObjectPtr<UNiagaraSystem> BoltEffect;

	/** Where the bolt ends, unless it hits nothing within Range. Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun|Effects")
	TObjectPtr<UNiagaraSystem> HitEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun|Effects")
	TObjectPtr<USoundBase> FireSound;

	/** Plays when the next shot is ready. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun|Effects")
	TObjectPtr<USoundBase> ReadySound;

private:
	static EARStunShot EffectOn(const AARCharacterBase* Victim, const FHitResult& Hit);
	void PlayShotEffects(const FVector& Muzzle, const FHitResult& Hit);
	void OnCooldownChanged(const FGameplayTag Tag, int32 Count);

	double PressTime = 0.0;
	bool bTriggerReleased = false;
};
