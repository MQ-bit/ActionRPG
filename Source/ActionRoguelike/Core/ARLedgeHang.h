// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Where a braced hang (hands on the ledge, toes on the wall) puts the body. Centimetres; heights are measured from the character's feet. */
namespace ARLedgeHang
{
	/** The hang pose on the player's mesh: the ledge above the feet, and the wall in front of the body's axis (ADR-33). */
	constexpr double LedgeAboveFeet = 198.0;
	constexpr double WallDistance = 33.0;
	constexpr double ToesBelowLedge = 150.0;

	/** How far behind the edge the climb clip ends; stretched further, the body goes through the edge. */
	constexpr double StandInside = 34.0;

	/** Lower than this the hanging feet would be in the floor. */
	constexpr double MinLedgeHeight = LedgeAboveFeet + 10.0;
	/** The grab clip jumps to GrabClipHeight; higher ledges stretch the jump. */
	constexpr double GrabClipHeight = 283.0;
	constexpr double MaxLedgeHeight = 320.0;

	inline bool CanGrab(double LedgeHeight)
	{
		return LedgeHeight >= MinLedgeHeight && LedgeHeight <= MaxLedgeHeight;
	}

	/** One move sideways along the ledge, as long as its clips: the step of a tap, and the reach of a held key. */
	constexpr double ShimmyStep = 52.0;
	constexpr double ShimmyReach = 104.0;
	/** The ledge has to reach this far to both sides of the body: the hands are at 18 cm. */
	constexpr double HandReach = 25.0;
	/** How much the edge may rise or fall over one step, and between the hands. */
	constexpr double MaxLedgeStep = 5.0;
	/** Cosine of the largest turn of the wall over one step (about 15 degrees); more is a corner. */
	constexpr double MinWallAlignment = 0.966;

	/** How far past a corner its clip ends: around the end of the wall, and on a wall across the way. */
	constexpr double PastOutsideCorner = 38.0;
	constexpr double PastInsideCorner = 70.0;
	/** The distance to the corner from which the clip cuts the feet through the wall the least (ADR-36). */
	constexpr double ToOutsideCorner = 32.0;
	constexpr double ToInsideCorner = 68.0;
	/** The steps before a corner adjust to end at that distance; longer than this the hands slide more than 8 cm. */
	constexpr double LongestStep = 54.0;
	/** Shorter than this a step looks like sliding on the spot; the corner clip covers the difference. */
	constexpr double ShortestStep = 15.0;

	/** The same limits for a reach. */
	constexpr double ShortestReach = 90.0;
	constexpr double LongestReach = ShimmyReach + ShortestStep;

	/** Length of the next move towards a corner that is Excess farther away than its clip wants; 0 to turn now. */
	inline double StepToCorner(double Excess, bool bReach)
	{
		if (Excess < ShortestStep)
		{
			return 0.0;
		}
		if (!bReach || Excess < ShortestReach)
		{
			return Excess / FMath::CeilToDouble(Excess / LongestStep);
		}
		const double Reach = Excess / FMath::Max(1.0, FMath::RoundToDouble(Excess / ShimmyReach));
		// No whole number of reaches fits: a short step first, so that the rest does.
		return Reach >= ShortestReach && Reach <= LongestReach ? Reach : FMath::Min(Excess - ShimmyReach, LongestStep);
	}

	/** A jump catches a ledge LedgeHeight above its feet by itself, once it is high enough for the clip or rises no more, unless the body moves or is pushed away from the wall. */
	inline bool CatchesInJump(double LedgeHeight, const FVector& Velocity, const FVector& Push, const FVector& Inward)
	{
		return (LedgeHeight <= GrabClipHeight || Velocity.Z <= 0.0) && FVector::DotProduct(Velocity, Inward) >= -1.0 && FVector::DotProduct(Push, Inward) >= -1.0;
	}

	/** To the right of a body that faces Inward. */
	inline FVector Rightward(const FVector& Inward)
	{
		return FVector::CrossProduct(FVector::UpVector, Inward);
	}

	/** Which way a push in Direction moves a body that faces Inward: 1 right, -1 left, 0 when it is mostly into or away from the wall. */
	inline int32 ShimmySide(const FVector& Direction, const FVector& Inward)
	{
		const double Along = FVector::DotProduct(Direction.GetSafeNormal2D(), Rightward(Inward));
		return FMath::Abs(Along) >= 0.7 ? (Along > 0.0 ? 1 : -1) : 0;
	}

	/** Feet of a body that hangs from Edge and faces Inward (horizontal unit vector into the wall). */
	inline FVector HangFeet(const FVector& Edge, const FVector& Inward)
	{
		return Edge - Inward * WallDistance - FVector::UpVector * LedgeAboveFeet;
	}
}
