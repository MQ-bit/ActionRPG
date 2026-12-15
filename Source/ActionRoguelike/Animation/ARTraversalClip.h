// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class ACharacter;
class UAnimMontage;
class UMotionWarpingComponent;

/** Hand contacts and root heights relative to FrontLedge, with times in montage seconds (End <= Start: never). */
struct FARTraversalClip
{
	/** Longest contact per hand and its mean position relative to the warp point. */
	float HandStart[2] = {0.f, 0.f};
	float HandEnd[2] = {0.f, 0.f};
	FVector HandOffset[2] = {FVector::ZeroVector, FVector::ZeroVector};
	/** The FrontLedge warp window's end, its warp point bone, and how high the ledge is above the root there (cm). */
	float WarpEnd = 0.f;
	FName WarpBone;
	float LedgeAboveRootAtWarpEnd = 0.f;
	/** When the root has finished rising onto the ledge. */
	float RiseEnd = 0.f;
	/** Ledge height above the root in cm, sampled every ARTraversalClip::SampleSeconds. */
	TArray<float> LedgeAboveRoot;

	/** First sustained contact, or a brief approach contact for body warping only. Zero disables the warp. */
	float GetReachTime() const;

	/** The hand holds the ledge long enough in the clip to be put back there in the game. */
	bool HasHandContact(int32 Side) const;
};

/** Reads GASP traversal montages: the pose is sampled from the montage asset, in the character's mesh space. */
namespace ARTraversalClip
{
	inline const FName FrontLedgeName(TEXT("FrontLedge"));
	constexpr float SampleSeconds = 1.f / 30.f;

	/** Samples the whole clip; empty when the montage has no FrontLedge window warping to a bone, or lacks the hand bones. */
	FARTraversalClip Read(const ACharacter& Character, const UAnimMontage& Montage);

	/** Motion warping pulls the root itself to the target when the mesh lacks the montage's warp point bone (ADR-17). */
	void OffsetWarpTargetsForMissingBones(const ACharacter& Character, UMotionWarpingComponent& Warping, const UAnimMontage& Montage);

	/** GASP's traversal montages mark where they may be left early with a MontageBlendOut notify state; the plugin leaves there on move input. */
	bool InBlendOutWindow(const UAnimMontage& Montage, float Position);
}
