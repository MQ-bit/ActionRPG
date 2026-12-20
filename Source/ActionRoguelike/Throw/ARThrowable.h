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

/**
 * A small prop the player pulls to the hand and launches (UARThrowComponent). It rests without collision and follows the hand while held.
 * Launched, it flies under world gravity (the arc the component previews) and breaks on the first thing it hits: a noise of NoiseRadius
 * at that point, reported for its Instigator so enemies hear it as the thrower's noise, and Damage to a character hostile to the thrower.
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

	void Launch(const FVector& Velocity);

	/** Radius (cm) of the collision sphere the flight sweeps; the preview sweeps the same. */
	float GetCollisionRadius() const;

	/** Hearing radius (cm) of the break. */
	float GetNoiseRadius() const { return NoiseRadius; }

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void OnHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	UFUNCTION()
	void OnFallStopped(const FHitResult& Hit);

	/** Ends a fall: upright, standing on what is under it, resting. */
	void Settle();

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

private:
	enum class EState : uint8 { Resting, Held, Flying, Falling, Broken };

	EState State = EState::Resting;
	FTransform RestTransform;
	FQuat MeshRestRotation = FQuat::Identity;
	float FlightRadius = 5.f;
	float FallSeconds = 0.f;
	bool bFallHeard = false;
	/** Where the thrower stood at the launch: what a hit enemy learns. */
	FVector LaunchOrigin = FVector::ZeroVector;
};
