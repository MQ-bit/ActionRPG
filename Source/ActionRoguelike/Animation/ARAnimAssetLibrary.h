// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/Skeleton.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ARAnimAssetLibrary.generated.h"

class UAnimBlueprint;
class UBlendSpace;
class UMirrorDataTable;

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

	/**
	 * Points every anim node pin bound through property access to From (a property or function of the anim instance) at To instead,
	 * and compiles when something changed. Returns how many bindings changed; the caller saves the asset.
	 */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static int32 RebindPropertyAccess(UAnimBlueprint* AnimBlueprint, const FString& From, const FString& To);

	/**
	 * Binds the property PropertyName of the anim node that already has a property access binding to NodeAnchor (for example
	 * MaxRotationError of the offset root node bound to GetOffsetRootRotationMode) to the anim instance function Function, replacing
	 * any binding it had. The pin may stay hidden. Compiles; the caller saves the asset. False when no node or function matches.
	 */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool BindNodePropertyToFunction(UAnimBlueprint* AnimBlueprint, const FString& NodeAnchor, FName PropertyName, FName Function);

	/**
	 * The translation retargeting mode of every bone of the skeleton, in bone order, as "bone=Mode" (the bone tree of the Skeleton
	 * editor, which Python cannot read). The first entry tells whether the skeleton takes the modes of a compatible skeleton.
	 */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static TArray<FString> GetTranslationRetargeting(const USkeleton* Skeleton);

	/** Sets the translation retargeting mode of a bone, and of all bones below it if asked. The caller saves the asset. */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool SetTranslationRetargeting(USkeleton* Skeleton, FName BoneName, TEnumAsByte<EBoneTranslationRetargetingMode::Type> Mode,
		bool bChildrenToo);

	/**
	 * Sets one cell of a float range column of a chooser table: the row passes when the input is within Min..Max. NestedTable names
	 * a table nested in ChooserTable (None: the table itself). Python cannot reach the cells. The caller saves the asset.
	 */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool SetChooserFloatRange(UObject* ChooserTable, FName NestedTable, int32 Column, int32 Row, float Min, float Max);

	/** The cells of a float range column, one "Min..Max" per row ("-inf"/"inf" for an open end): empty when it is not such a column. */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static TArray<FString> GetChooserFloatRanges(UObject* ChooserTable, FName NestedTable, int32 Column);

	/**
	 * Replaces the montage's first slot track with the given pieces played one after another: piece i is Animations[i] from
	 * StartTimes[i] to EndTimes[i] (s). Python cannot set where a segment starts. The caller saves the asset.
	 */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool SetMontageSegments(UAnimMontage* Montage, const TArray<UAnimSequenceBase*>& Animations, const TArray<float>& StartTimes, const TArray<float>& EndTimes);

	/**
	 * Replaces the animations of a Pose Search database: clip i is searched from StartTimes[i] to EndTimes[i] (s; 0 and 0: the whole
	 * clip). Then builds the search index and returns whether it built, so a clip the schema cannot use fails here. Python cannot
	 * make the entries. MirrorOption: 0 original only, 1 mirrored only, 2 both (EPoseSearchMirrorOption; mirroring needs a mirror
	 * table on the schema). The caller saves the asset.
	 */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool SetPoseSearchAnimations(UObject* Database, const TArray<UAnimSequenceBase*>& Animations, const TArray<float>& StartTimes, const TArray<float>& EndTimes,
		int32 MirrorOption = 0);

	/** Sets MirrorTable on every skeleton entry of a Pose Search schema (the entries are not exposed to scripts). The caller saves. */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool SetPoseSearchSchemaMirrorTable(UObject* Schema, UMirrorDataTable* MirrorTable);

	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool ReplacePoseSearchAnimationAssets(UObject* Database, const UObject* SourceDatabase, const TArray<UObject*>& NewAssets);

	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool BuildPoseSearchIndex(UObject* Database);

	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool IsPoseSearchIndexReady(UObject* Database);

	/** Swaps every reference to From[i] for To[i] inside Asset and its own subobjects (Blueprint graphs included, then recompiled). Returns the count. */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static int32 ReplaceAssetReferences(UObject* Asset, const TArray<UObject*>& From, const TArray<UObject*>& To);

	/** One line per Pose Search row: the animation asset's name, then every other row setting as exported text. */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static TArray<FString> GetPoseSearchRows(UObject* Database);

	/** Adds a bone row for every skeleton bone whose find/replace mirror name is also on the skeleton and has no row yet. Returns the added count, -1 on error. The caller saves. */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static int32 AddMissingMirrorRows(UMirrorDataTable* MirrorTable);

	/**
	 * Gives a chooser table a row that returns Asset, or updates the row that already returns it. TagsPerColumn has one entry per
	 * column: for a gameplay tag column the tags the row asks for, separated by commas (empty: any); for other columns the entry is
	 * ignored and a new cell keeps the column's default. The caller saves the asset.
	 */
	UFUNCTION(BlueprintCallable, Category = "AR|Animation|Editor")
	static bool SetChooserAssetRow(UObject* ChooserTable, const TArray<FString>& TagsPerColumn, UObject* Asset);
};
