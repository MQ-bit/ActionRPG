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
	/** When the first hand passes over the front edge, before WarpEnd; 0: never. */
	float HandOverEdge = 0.f;
	/** The FrontLedge warp window, its warp point bone, whether it turns the body too, and how high above and how far ahead of the root the ledge is at its end (cm). */
	float WarpStart = 0.f;
	float WarpEnd = 0.f;
	FName WarpBone;
	bool bWarpTurns = false;
	float LedgeAboveRootAtWarpEnd = 0.f;
	float LedgeAheadAtWarpEnd = 0.f;
	/** When the root has finished rising onto the ledge; 0 for a clip that comes down again behind it. */
	float RiseEnd = 0.f;
	/** Ledge height above the root and distance ahead of it in cm, sampled every ARTraversalClip::SampleSeconds. */
	TArray<float> LedgeAboveRoot;
	TArray<float> LedgeAhead;
	/** The same height above the lowest of the root and the feet, which hang below the root while climbing. */
	TArray<float> LedgeAboveLowest;

	/** First sustained contact, or for body warping only a brief approach contact. Zero: the hands never stop at the edge. */
	float GetContactTime() const;

	/** The same, or when a hand passes over the edge to a hold further in. Zero disables the warp. */
	float GetReachTime() const;

	/**
	 * When the body can sit at the ledge as animated although the floor kept it too high at WarpEnd: once the clip has lifted the root to the
	 * floor under a ledge LedgeHeight cm up, for a climb the feet too and for good. A climb barely too high takes its whole rise. Zero: never.
	 */
	float GetSettleTime(float LedgeHeight) const;

	/** Speed (cm/s) towards the ledge as animated. */
	float GetApproachSpeed(float Time) const;

	/** How much the FrontLedge warp speeds the root up at Time with the ledge LedgeDistance cm ahead; 1 outside its window. */
	float GetWarpScale(float Time, float LedgeDistance) const;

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
