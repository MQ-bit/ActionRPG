// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ARThrownBottle.generated.h"

class UProjectileMovementComponent;
class USphereComponent;
class UStaticMeshComponent;

/**
 * A thrown decoy bottle. It flies under world gravity (the same arc UARThrowComponent previews) and breaks on the first thing it hits:
 * a noise of NoiseRadius at that point, reported for its Instigator so enemies hear it as the thrower's noise. No damage.
 */
UCLASS()
class ACTIONROGUELIKE_API AARThrownBottle : public AActor
{
	GENERATED_BODY()

public:
	AARThrownBottle();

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

	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0"))
	float NoiseRadius = 1500.f;

	bool bBroken = false;
};
