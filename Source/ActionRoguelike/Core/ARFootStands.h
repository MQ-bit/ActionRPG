// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** A place where a clip has a foot for a while, and where the foot is to be instead (both for its ball, in the world). */
struct FARFootStand
{
	/** When the foot is there (s). */
	FFloatInterval On{0.f, 0.f};
	FVector InClip = FVector::ZeroVector;
	FVector Point = FVector::ZeroVector;
	/** Off: the clip has the foot to itself. */
	bool bHeld = true;
};

namespace ARFootStands
{
	/** A held foot stays on its point while the clip's foot moves about by less than this (cm), and then trails it by no more. */
	constexpr double Slack = 4.0;

	/** How much of the way Away from its point a held foot does not go along. Its growth is never faster than that of Away, so the foot is never faster than the clip's. */
	inline FVector HeldBack(const FVector& Away)
	{
		const double Distance = Away.Size();
		return Distance > UE_DOUBLE_SMALL_NUMBER ? Away * (Slack * FMath::Tanh(Distance / Slack) / Distance) : FVector::ZeroVector;
	}

	/** Where the ball of the foot goes that the clip has at Ball at Time. From one of Stands (in the order of time) to the next it moves as in the clip, and what the two differ by is spread over the whole way. */
	inline FVector Place(TConstArrayView<FARFootStand> Stands, float Time, const FVector& Ball)
	{
		if (Stands.IsEmpty())
		{
			return Ball;
		}
		int32 Next = 1;
		while (Next < Stands.Num() && Stands[Next].On.Min <= Time)
		{
			++Next;
		}
		const FARFootStand& From = Stands[Next - 1];
		const FARFootStand& To = Stands[FMath::Min(Next, Stands.Num() - 1)];
		const double Share = Next < Stands.Num() ? FMath::SmoothStep(From.On.Max, To.On.Min, Time) : 0.f;
		const FVector Moved = Ball + FMath::Lerp(From.Point - From.InClip, To.Point - To.InClip, Share);
		const auto Back = [&Moved](const FARFootStand& Stand) { return Stand.bHeld ? HeldBack(Moved - Stand.Point) : FVector::ZeroVector; };
		return Moved - FMath::Lerp(Back(From), Back(To), Share);
	}
}
