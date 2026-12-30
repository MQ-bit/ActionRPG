// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RootMotionModifier_SkewWarp.h"
#include "ARRiseWarp.generated.h"

/** Skew warp that changes the height only: along the ground the warps before it keep their say (ADR-75). */
UCLASS()
class ACTIONROGUELIKE_API UARRiseWarp : public URootMotionModifier_SkewWarp
{
	GENERATED_BODY()

public:
	virtual FTransform ProcessRootMotion(const FTransform& InRootMotion, float DeltaSeconds) override;
};
