// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ARThrowable.generated.h"

class UCameraShakeBase;
class UNiagaraSystem;
class USoundBase;
class UProjectileMovementComponent;
class USphereComponent;
class UStaticMeshComponent;
class UMaterialInterface;
class UARThrowPropData;

/**
 * A prop (see Prop) the player pulls to the hand and launches (UARThrowComponent). It rests without collision and follows the hand while held.
 * Launched, it flies under world gravity (the arc the component previews) and breaks on the first thing it hits: a noise of NoiseRadius
 * at that point, reported for its Instigator so enemies hear it as the thrower's noise, and Damage to a character hostile to the thrower.
 * An explosive prop explodes there instead (see Explode).
 */
UCLASS()
class ACTIONROGUELIKE_API AARThrowable : public AActor
{
	GENERATED_BODY()

public:
	AARThrowable();

	bool IsResting() const { return State == EState::Resting; }

	/** Taken off the ground by Holder, who moves it from then on; false when it is already held, flying or falling. */
	bool Grab(APawn* Holder);

	/**
	 * A held prop falls from where it is, makes a noise of DropNoiseRadius where it first lands and rests where it stops (it can be
	 * pulled again from there). One still at its resting place goes straight back to it.
	 */
	void Drop();

	/** Flies from here at Velocity under GravityScale times world gravity until it hits something. */
	void Launch(const FVector& Velocity, float GravityScale = 1.f);

	/** Radius (cm) of the collision sphere the flight sweeps; the preview sweeps the same. */
	float GetCollisionRadius() const;

	/** Hearing radius (cm) of the break. */
	float GetNoiseRadius() const { return NoiseRadius; }

	/**
	 * Makes this the prop NewProp describes: its mesh unscaled and centred on the root, a flight sphere about as big as the mesh, standing
	 * on the floor under it, breaking into its pieces. Placed props get it through the Prop property.
	 */
	UFUNCTION(BlueprintCallable, Category = "Throw")
	void SetProp(UARThrowPropData* NewProp);

	/** Its prop explodes where it breaks (UARThrowPropData::ExplosionRadius). */
	bool IsExplosive() const;

	/** Marks it as what a pull would take (UARThrowComponent::FindGrabTarget): GrabHighlightMaterial drawn over its mesh. */
	void SetHighlighted(bool bOn);
	bool IsHighlighted() const { return bHighlighted; }

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	void ApplyProp();

	/** Prop's pieces, where its mesh is (pushed out of the hit surface), flying apart from its middle at BurstSpeed and carried along Velocity. */
	void BreakIntoPieces(const FHitResult& Hit, const FVector& Velocity, float BurstSpeed) const;

	/** Damage, a stagger along Push and the damage sense for a character hostile to the thrower; false (nothing done) for anyone else. */
	bool DamageIfHostile(AActor* Victim, float Amount, const FVector& Push, const FVector& At) const;

	/**
	 * The blast at Centre (see UARThrowPropData::ExplosionRadius): damage, its noise, sound, flash and shake, and a fuse lit on every
	 * explosive prop resting within reach, which goes off ChainDelaySeconds later.
	 */
	void Explode(const FVector& Centre);

	/** A lit fuse burning down: explodes where it rests and breaks apart. */
	void GoOff();

	UFUNCTION()
	void OnHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	UFUNCTION()
	void OnFallStopped(const FHitResult& Hit);

	/** Ends a fall: upright, standing on what is under it, resting. */
	void Settle();

	/** Moves it up or down so its mesh's lowest point is on the floor under it (if any within 2 m). */
	void StandOnFloor();

	/** Null: the stand-in bottle (an engine cylinder) that vanishes where it breaks. */
	UPROPERTY(EditAnywhere, Category = "Throw")
	TObjectPtr<UARThrowPropData> Prop;

	/** Pieces fly off at this speed (cm/s) from the middle, plus PieceCarryShare of the prop's own velocity. */
	UPROPERTY(EditAnywhere, Category = "Feel", meta = (ClampMin = "0"))
	float PieceBurstSpeed = 350.f;

	UPROPERTY(EditAnywhere, Category = "Feel", meta = (ClampMin = "0", ClampMax = "1"))
	float PieceCarryShare = 0.3f;

	/** Pieces are removed this long (s) after the break. */
	UPROPERTY(EditAnywhere, Category = "Feel", meta = (ClampMin = "0.1"))
	float PieceLifeSeconds = 6.f;

	/** Hearing radius (cm) of a dropped prop landing. */
	UPROPERTY(EditAnywhere, Category = "Noise", meta = (ClampMin = "0"))
	float DropNoiseRadius = 500.f;

	/** How fast a launched prop tumbles (deg/s), about the axis across its flight. */
	UPROPERTY(EditAnywhere, Category = "Throw", meta = (ClampMin = "0"))
	float TumbleDegreesPerSecond = 420.f;

	UPROPERTY(VisibleAnywhere, Category = "Throw")
	TObjectPtr<USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere, Category = "Throw")
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, Category = "Throw")
	TObjectPtr<UProjectileMovementComponent> Movement;

	UPROPERTY(EditAnywhere, Category = "Noise", meta = (ClampMin = "0"))
	float NoiseRadius = 1500.f;

	/** Health taken from a hostile character it hits. */
	UPROPERTY(EditAnywhere, Category = "Throw", meta = (ClampMin = "0"))
	float Damage = 40.f;

	/**
	 * Camera shake where it breaks: heavy on a hostile character it damages, weak on anything else. Full within the inner radius (cm)
	 * of the camera, fading out to twice that.
	 */
	UPROPERTY(EditAnywhere, Category = "Feel")
	TSubclassOf<UCameraShakeBase> EnemyHitShake;

	UPROPERTY(EditAnywhere, Category = "Feel")
	TSubclassOf<UCameraShakeBase> SurfaceHitShake;

	UPROPERTY(EditAnywhere, Category = "Feel", meta = (ClampMin = "0"))
	float EnemyShakeInnerRadius = 2500.f;

	UPROPERTY(EditAnywhere, Category = "Feel", meta = (ClampMin = "0"))
	float SurfaceShakeInnerRadius = 1500.f;

	/** On a hostile it damages, the whole game runs at HitstopDilation for HitstopSeconds of real time. */
	UPROPERTY(EditAnywhere, Category = "Feel", meta = (ClampMin = "0"))
	float HitstopSeconds = 0.05f;

	UPROPERTY(EditAnywhere, Category = "Feel", meta = (ClampMin = "0.01", ClampMax = "1"))
	float HitstopDilation = 0.1f;

	/** A hostile character it damages is pushed along the flight (cm/s, plus a small hop) and staggered, see AARCharacterBase::Stagger. */
	UPROPERTY(EditAnywhere, Category = "Feel", meta = (ClampMin = "0"))
	float KnockbackSpeed = 450.f;

	UPROPERTY(EditAnywhere, Category = "Feel", meta = (ClampMin = "0"))
	float KnockbackLiftSpeed = 150.f;

	UPROPERTY(EditAnywhere, Category = "Feel", meta = (ClampMin = "0"))
	float StunSeconds = 1.f;

	/** Played where it breaks (any flight hit), additionally on a hostile it damages, and where a dropped prop first lands. */
	UPROPERTY(EditAnywhere, Category = "Sound")
	TObjectPtr<USoundBase> BreakSound;

	UPROPERTY(EditAnywhere, Category = "Sound")
	TObjectPtr<USoundBase> EnemyHitSound;

	UPROPERTY(EditAnywhere, Category = "Sound")
	TObjectPtr<USoundBase> DropSound;

	/** Spawned where it breaks. */
	UPROPERTY(EditAnywhere, Category = "Feel")
	TObjectPtr<UNiagaraSystem> ImpactEffect;

	/** Hearing radius (cm) of an explosion. */
	UPROPERTY(EditAnywhere, Category = "Explosion", meta = (ClampMin = "0"))
	float ExplosionNoiseRadius = 3000.f;

	/** A neighbour's fuse: long enough to see the chain go round, short enough to read as one blast. */
	UPROPERTY(EditAnywhere, Category = "Explosion", meta = (ClampMin = "0.01"))
	float ChainDelaySeconds = 0.2f;

	/** Speed (cm/s) at which an exploding prop's pieces fly apart. */
	UPROPERTY(EditAnywhere, Category = "Explosion", meta = (ClampMin = "0"))
	float ExplosionPieceSpeed = 800.f;

	/** Spawned at the blast at ExplosionEffectScale, together with ImpactEffect. */
	UPROPERTY(EditAnywhere, Category = "Explosion")
	TObjectPtr<UNiagaraSystem> ExplosionEffect;

	UPROPERTY(EditAnywhere, Category = "Explosion", meta = (ClampMin = "0"))
	float ExplosionEffectScale = 1.f;

	/** Hostile characters it damages are thrown away from the blast this fast (cm/s, plus the knockback hop). */
	UPROPERTY(EditAnywhere, Category = "Explosion", meta = (ClampMin = "0"))
	float ExplosionKnockbackSpeed = 750.f;

	/** An orange light at the blast (candelas) for FlashSeconds. */
	UPROPERTY(EditAnywhere, Category = "Explosion", meta = (ClampMin = "0"))
	float FlashCandelas = 4000.f;

	UPROPERTY(EditAnywhere, Category = "Explosion", meta = (ClampMin = "0.01"))
	float FlashSeconds = 0.15f;

	UPROPERTY(EditAnywhere, Category = "Sound")
	TObjectPtr<USoundBase> ExplosionSound;

	/** Overlay material while it is highlighted. */
	UPROPERTY(EditDefaultsOnly, Category = "Feel")
	TObjectPtr<UMaterialInterface> GrabHighlightMaterial;

private:
	enum class EState : uint8 { Resting, Held, Flying, Falling, Broken };

	EState State = EState::Resting;
	FTransform RestTransform;
	FQuat MeshRestRotation = FQuat::Identity;
	float FlightRadius = 5.f;
	float FallSeconds = 0.f;
	bool bFallHeard = false;
	bool bHighlighted = false;
	/** Where the thrower stood at the launch: what a hit enemy learns. */
	FVector LaunchOrigin = FVector::ZeroVector;
};
