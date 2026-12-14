// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ARThrowable.generated.h"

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

	/** Taken off the ground by Holder, who moves it from then on; false when it is already held or flying. */
	bool Grab(APawn* Holder);

	/** A held prop goes back to where it lay. */
	void Drop();

	void Launch(const FVector& Velocity);

	/** Radius (cm) of the collision sphere the flight sweeps; the preview sweeps the same. */
	float GetCollisionRadius() const;

	/** Hearing radius (cm) of the break. */
	float GetNoiseRadius() const { return NoiseRadius; }

protected:
	UFUNCTION()
	void OnHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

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

private:
	enum class EState : uint8 { Resting, Held, Flying, Broken };

	EState State = EState::Resting;
	FTransform RestTransform;
};
