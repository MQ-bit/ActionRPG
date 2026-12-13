// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ARAnimAssetLibrary.generated.h"

class UAnimBlueprint;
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

	/**
	 * Puts an Inertialization node right before the output pose of the anim blueprint's AnimGraph, unless one is already there, and
	 * compiles it. Montages that blend by inertialization need one after their slot node; without it they log "No Inertialization
	 * node found" and start with a pop. The caller saves the asset.
	 */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool AddOutputInertialization(UAnimBlueprint* AnimBlueprint);

	/**
	 * Gives the anim blueprint a layered montage slot that it lacks (for example the upper-body slot of the throw montage): the slot
	 * node and the layered blend per bone it feeds are copied, settings included, from Reference's AnimGraph and put before the
	 * output pose. Does nothing when the blueprint already has a slot node of that name. Compiles; the caller saves the asset.
	 */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool AddLayeredSlot(UAnimBlueprint* AnimBlueprint, const UAnimBlueprint* Reference, FName SlotName);
};
