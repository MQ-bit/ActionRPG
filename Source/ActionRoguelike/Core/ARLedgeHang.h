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
	/** The grab clip jumps to 283 cm; higher ledges stretch the jump. */
	constexpr double MaxLedgeHeight = 320.0;

	inline bool CanGrab(double LedgeHeight)
	{
		return LedgeHeight >= MinLedgeHeight && LedgeHeight <= MaxLedgeHeight;
	}

	/** Feet of a body that hangs from Edge and faces Inward (horizontal unit vector into the wall). */
	inline FVector HangFeet(const FVector& Edge, const FVector& Inward)
	{
		return Edge - Inward * WallDistance - FVector::UpVector * LedgeAboveFeet;
	}
}
