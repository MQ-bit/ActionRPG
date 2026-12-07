// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ARAnimAssetLibrary.generated.h"

class UBlendSpace;

/** Editor-time helpers for animation assets built from Python. */
UCLASS()
class ACTIONROGUELIKE_API UARAnimAssetLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Rebuilds a blend space's triangulation after its samples were set from script. Setting SampleData does not do it,
	 * and stale triangles index past the new sample array (out-of-bounds assert when the blend space plays).
	 */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool ResampleBlendSpace(UBlendSpace* BlendSpace);
};
