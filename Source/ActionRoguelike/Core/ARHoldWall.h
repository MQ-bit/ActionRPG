// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Climbing a wall from hold to hold. Ways and offsets lie in its plane: X to the right of a body that faces it, Y up. Centimetres. */
namespace ARHoldWall
{
	/** Component tag of a block that takes both hands: about 40 cm wide, its front HoldDepth out of the wall, with the collision of a ledge hold (IgnoreOnlyPawn). */
	inline const FName HoldTag(TEXT("ClimbHold"));
	/** The knees of the clips come 12 cm farther forward than the hands, and the capsule 13: with flatter holds they would be in the wall. */
	constexpr double HoldDepth = 14.0;

	/** Where the clips have the body: the top of the hold above the bottom of the capsule, and its front ahead of the axis. */
	constexpr double HoldAboveFeet = 198.0;
	constexpr double HoldDistance = 29.0;
	/** How far behind the front of the highest hold the clip onto the top ends. */
	constexpr double StandInside = 38.0;

	/** The first hold: how far aside and how high above the feet it may be, for a body on the floor and for one in the air. */
	constexpr double FirstHoldAside = 60.0;
	/** Lower, and the feet would end in the floor; a walking body floats 2 cm above it. */
	constexpr double FirstHoldLowest = HoldAboveFeet - 2.0;
	constexpr double FirstHoldHighest = 300.0;
	constexpr double AirHoldLowest = 150.0;
	constexpr double AirHoldHighest = 240.0;

	/** Farthest to the side and up that a hand reaches for the next hold, and that a leap carries the body; in between on an ellipse. The clips step 103 aside or 67 up, and leap 180 or 134. */
	inline const FVector2D StepReach(115.0, 90.0);
	inline const FVector2D LeapReach(210.0, 150.0);
	/** Cosine of how far a hold may be off the way pushed: for a step about 50 degrees, so that a wall without a hold straight that way is still climbed. */
	constexpr double StepFacing = 0.64;
	constexpr double LeapFacing = 0.9;
	/** From this part of a push on, it is up or down rather than aside. */
	constexpr double MostlyUpDown = 0.7;

	inline FVector HangFeet(const FVector& Hold, const FVector& Inward)
	{
		return Hold - Inward * HoldDistance - FVector::UpVector * HoldAboveFeet;
	}

	/** Where the move keys (X right, Y forward) lead on the wall: forward is up wherever the view looks, the sides are those of the view. */
	inline FVector2D WayOf(const FVector2D& Keys, const FVector& View, const FVector& Inward)
	{
		return FVector2D(FVector::DotProduct(View, Inward) < 0.0 ? -Keys.X : Keys.X, Keys.Y).GetSafeNormal();
	}

	inline bool IsInReach(const FVector2D& Offset, const FVector2D& Reach)
	{
		return (Offset / Reach).SizeSquared() <= 1.0;
	}

	/** Which of the holds at Offsets a push along Way (a unit vector) takes, by a step or by a leap past what a step reaches: the nearest, where one off the way counts as farther. There is no leap clip for a slanting way. INDEX_NONE without one. */
	inline int32 PickHold(TConstArrayView<FVector2D> Offsets, const FVector2D& Way, bool bLeap)
	{
		constexpr double SameHold = 10.0;
		constexpr double OffTheWay = 6.0;
		int32 Best = INDEX_NONE;
		double BestCost = UE_BIG_NUMBER;
		if (bLeap && Way.GetAbsMax() < LeapFacing)
		{
			return Best;
		}
		for (int32 Index = 0; Index < Offsets.Num(); ++Index)
		{
			const FVector2D& Offset = Offsets[Index];
			const double Distance = Offset.Size();
			const bool bInStep = IsInReach(Offset, StepReach);
			if (Distance < SameHold || bInStep == bLeap || (bLeap && !IsInReach(Offset, LeapReach)))
			{
				continue;
			}
			const double Along = FVector2D::DotProduct(Offset, Way) / Distance;
			const double Cost = Distance * (1.0 + OffTheWay * (1.0 - Along));
			if (Along >= (bLeap ? LeapFacing : StepFacing) && Cost < BestCost)
			{
				Best = Index;
				BestCost = Cost;
			}
		}
		return Best;
	}

	/** Which clip goes the way nearest to Offset. Of two that go the same way the one that is not Last: they start with different hands. */
	inline int32 PickClip(TConstArrayView<FVector2D> Travels, const FVector2D& Offset, int32 Last)
	{
		constexpr double Same = 1.0;
		int32 Best = INDEX_NONE;
		double BestOff = UE_BIG_NUMBER;
		for (int32 Index = 0; Index < Travels.Num(); ++Index)
		{
			const double Off = FVector2D::Distance(Travels[Index], Offset);
			if (Off < BestOff - Same || (Best == Last && Off < BestOff + Same))
			{
				Best = Index;
				BestOff = Off;
			}
		}
		return Best;
	}
}
