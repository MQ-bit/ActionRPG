// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ARThrowPropData.generated.h"

class UStaticMesh;

/** What a throwable prop looks like and what it breaks into (AARThrowable::SetProp). */
UCLASS(BlueprintType)
class ACTIONROGUELIKE_API UARThrowPropData : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Shown unscaled, centred on the prop; its bounds size the flight sphere. */
	UPROPERTY(EditAnywhere, Category = "Prop")
	TObjectPtr<UStaticMesh> Mesh;

	/** Pieces in Mesh's own frame (together they make it whole), thrown apart where it breaks. They need simple collision to simulate. */
	UPROPERTY(EditAnywhere, Category = "Prop")
	TArray<TObjectPtr<UStaticMesh>> Pieces;

	/** How fast it tumbles in flight (deg/s); a big prop turns slowly. */
	UPROPERTY(EditAnywhere, Category = "Prop", meta = (ClampMin = "0"))
	float TumbleDegreesPerSecond = 150.f;

	/**
	 * 0: it only breaks. Otherwise it explodes where it breaks: ExplosionDamage to every character hostile to the thrower within this radius
	 * (cm) that no wall shields, and other explosive props resting within it go off in turn.
	 */
	UPROPERTY(EditAnywhere, Category = "Explosion", meta = (ClampMin = "0"))
	float ExplosionRadius = 0.f;

	UPROPERTY(EditAnywhere, Category = "Explosion", meta = (ClampMin = "0"))
	float ExplosionDamage = 80.f;
};
