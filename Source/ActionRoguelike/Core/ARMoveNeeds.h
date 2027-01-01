// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * What each parkour move needs of the wall and of the body, in one place (ADR-90). Heights are from the floor, distances from the body's
 * middle to the wall; cm, cm/s and s. The traversal table picks the clip of a move and has to keep to the same heights.
 */
namespace ARMoveNeeds
{
	struct FNeeds
	{
		double MinHeight = 0.0;
		double MaxHeight = 0.0;
		double MinDistance = 0.0;
		double MaxDistance = UE_BIG_NUMBER;
		double MinSpeed = 0.0;
	};

	/** Over a thin wall with floor behind it (ADR-46). Lower than this the capsule walks or jumps over it. */
	constexpr FNeeds Vault{50.0, 145.0};
	/** The vault clips cross about this much; a thicker obstacle is climbed onto instead. */
	constexpr double VaultMaxDepth = 59.0;

	inline bool IsVault(double Height, double Depth)
	{
		return Height >= Vault.MinHeight && Height <= Vault.MaxHeight && Depth <= VaultMaxDepth;
	}

	/** Below this speed the player's traversal table has only the standing vault for thin walls higher than this (ADR-46). */
	constexpr double StandingVaultMaxSpeed = 250.0;
	constexpr double StandingVaultMinHeight = 100.0;
	constexpr double StandingVaultMaxDistance = 95.0;
	constexpr double RunMantleMaxDistance = 340.0;

	/** Onto a thick wall: in one step, and with the hands first. Anything higher is a hang, or a plain jump. */
	constexpr FNeeds Mantle{50.0, 150.0};
	constexpr FNeeds Climb{150.0, 275.0};

	/** Up to a ledge by the hands. Lower than this the grab would pull a jumping body down; the height is also the limit from the take-off floor. */
	constexpr FNeeds Hang{208.0, 320.0, 0.0, 120.0};

	/**
	 * Up the wall in two steps to a higher ledge. Nearer the last foot is already past the take-off; farther, the run-up would stretch too much.
	 * A walking body floats about 2 cm, so a 300 cm wall measures a little less.
	 */
	constexpr FNeeds WallRun{295.0, 365.0, 128.0, 300.0, 350.0};

	/** A body short of a move runs on to it for this long at most, as far as it gets at its speed or at this one: it may still be speeding up. */
	constexpr double MaxRunUpSeconds = 0.45;
	constexpr double RunUpMinSpeed = 250.0;
	/** The same where it has to walk up to the take-off: the longest walk takes 1.0. Longer means something holds the body back. */
	constexpr double MaxTakeoffWaitSeconds = 1.2;
	/** It runs on until it is this much inside the distance: right at it GASP's sweep may still miss the wall. */
	constexpr double RunUpMarginCm = 3.0;

	/**
	 * From how far (cm) a body that moves at Speed reaches up to a ledge: from farther the grab clip drags it to the wall much faster than it came.
	 * At 75 cm the clip moves a walking body at 200 cm/s.
	 */
	inline double GetHangDistance(double Speed)
	{
		return FMath::GetMappedRangeValueClamped(FVector2D(200.0, WallRun.MinSpeed), FVector2D(75.0, Hang.MaxDistance), Speed);
	}

	/** Slower than this a run has only just begun: the capsule is already fast, the body is not, and a running clip drags it along. */
	constexpr double RunClipMinSpeed = 450.0;

	/** The speed to pick a clip for. A run that has only just begun gets that of a walk, but not at a fence over StandingVaultMinHeight: a walk has only the standing vault there, which is no gentler. */
	inline double GetClipSpeed(double Speed, double Height, double Depth)
	{
		const bool bEasier = Speed >= RunUpMinSpeed && Speed < RunClipMinSpeed && !(IsVault(Height, Depth) && Height > StandingVaultMinHeight);
		return bEasier ? RunUpMinSpeed - 1.0 : Speed;
	}

	/**
	 * How much farther (cm) the body has to go before GASP's clip for this wall takes off. Started from farther away than the clip was
	 * made for, its warp drags the body to the wall: at up to 1560 cm/s for the standing vault and 1240 for the running mantle.
	 */
	inline double TakeoffRunUp(double Speed, double Height, double Depth, double Distance)
	{
		const bool bVaults = IsVault(Height, Depth);
		if (Speed < StandingVaultMaxSpeed)
		{
			return bVaults && Height > StandingVaultMinHeight ? FMath::Max(Distance - StandingVaultMaxDistance, 0.0) : 0.0;
		}
		return !bVaults && Height <= Mantle.MaxHeight ? FMath::Max(Distance - RunMantleMaxDistance, 0.0) : 0.0;
	}
}
