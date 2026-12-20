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
};
