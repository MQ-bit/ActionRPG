// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Patrol rules: which point an enemy walks to next and where it looks when it gets there. */
namespace ARPatrol
{
	/** Within this flat distance (cm) of its current point the enemy counts as arrived and moves on to the next one. */
	inline constexpr float ArriveRadius = 150.f;

	/**
	 * The point to walk to next. Arrived at Current: the next one (looping). Anywhere else (first call, or back from an
	 * investigation or a chase): the nearest one. INDEX_NONE without points.
	 */
	inline int32 NextIndex(const TArray<FVector>& Points, int32 Current, const FVector& Location)
	{
		if (Points.IsEmpty())
		{
			return INDEX_NONE;
		}
		if (Points.IsValidIndex(Current) && FVector::Dist2D(Location, Points[Current]) <= ArriveRadius)
		{
			return (Current + 1) % Points.Num();
		}
		int32 Nearest = 0;
		for (int32 i = 1; i < Points.Num(); ++i)
		{
			if (FVector::DistSquared2D(Location, Points[i]) < FVector::DistSquared2D(Location, Points[Nearest]))
			{
				Nearest = i;
			}
		}
		return Nearest;
	}

	/** Where to face at point Index: toward the following point, or along HomeForward for a guard with a single post. */
	inline FVector LookAt(const TArray<FVector>& Points, int32 Index, const FVector& HomeForward)
	{
		if (Points.Num() == 1)
		{
			// Far out, so a guard that stopped up to ~1 m beside its post still turns to within a degree of HomeForward.
		return Points[0] + HomeForward * 10000.f;
		}
		return Points[(Index + 1) % Points.Num()];
	}
}
