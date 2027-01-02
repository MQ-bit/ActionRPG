// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Swinging from a bar. Places are those of the feet (the bottom of the capsule) seen from the bar between the hands, and speeds go the same ways: X ahead, Y up.
 * Centimetres and seconds.
 */
namespace ARBarSwing
{
	/** Component tag of a level, straight mesh about 6 cm thick whose longest side is the bar. Collision: QueryOnly and every channel ignored, or the ledge probes take it for a wall. */
	inline const FName BarTag(TEXT("SwingBar"));
	/** From the middle between the hands to the end of the bar at least. */
	constexpr double HandsAside = 30.0;
	/** Cosine of how far from straight on a body may come to a bar: 35 degrees. */
	constexpr double FacingBar = 0.82;

	/** Where the clips have the feet: in the hang, and as the hands open. */
	inline const FVector2D HangFeet(8.3, -216.6);
	inline const FVector2D ReleaseFeet(103.8, -176.4);
	/** What the swing gives the body as the hands open. */
	inline const FVector2D ReleaseVelocity(490.0, 350.0);

	/** A place where the hands get to the bar, and when the clip is there. */
	struct FPlace
	{
		float Time;
		FVector2D Feet;
	};

	/** On the way down and through under the bar; a body that comes lower or later takes one farther on. */
	inline const FPlace SwingCatches[] = {{0.4f, FVector2D(-74.5, -172.3)}, {0.433f, FVector2D(-58.9, -182.7)}, {0.467f, FVector2D(-43.8, -191.2)},
		{0.5f, FVector2D(-29.0, -197.8)}, {0.533f, FVector2D(-14.3, -202.4)}, {0.567f, FVector2D(0.4, -204.9)}};
	/** Straight up to a bar overhead. */
	inline const FPlace StillCatches[] = {{0.267f, FVector2D(8.3, -210.0)}};
	/** From this speed on towards the bar the catch swings on. */
	constexpr double SwingSpeed = 250.0;

	/** How far off such a place the body may fly by: the clip pulls it there. */
	inline const FVector2D CatchOff(45.0, 40.0);
	/** The hands come up so long before they hold; with less time than the other the arms would snap up. */
	constexpr double ReachSeconds = 0.33;
	constexpr double FastestReach = 0.12;
	/** A catch is looked for this far ahead. */
	constexpr double LookSeconds = 1.2;

	struct FCatch
	{
		FPlace Place;
		double Seconds = 0.0;
	};

	/** When and where a body that flies freely from Feet at Velocity comes nearest to one of Places. Unset when it passes too far off. */
	inline TOptional<FCatch> FindCatch(const FVector2D& Feet, const FVector2D& Velocity, double Gravity, TConstArrayView<FPlace> Places)
	{
		constexpr double Step = 1.0 / 60.0;
		TOptional<FCatch> Best;
		double BestOff = 1.0;
		for (double Seconds = FastestReach; Seconds <= LookSeconds; Seconds += Step)
		{
			const FVector2D At = Feet + Velocity * Seconds - FVector2D(0.0, 0.5 * Gravity * Seconds * Seconds);
			for (const FPlace& Place : Places)
			{
				const double Off = ((At - Place.Feet) / CatchOff).Size();
				if (Off < BestOff)
				{
					BestOff = Off;
					Best = FCatch{Place, Seconds};
				}
			}
		}
		return Best;
	}

	inline TConstArrayView<FPlace> CatchesAt(double Speed)
	{
		return Speed >= SwingSpeed ? MakeArrayView(SwingCatches) : MakeArrayView(StillCatches);
	}

	/** How long a flight to the next bar takes, and what the hands can give for it. */
	constexpr double ShortestFlight = 0.4;
	constexpr double LongestFlight = 0.75;
	inline const FVector2D SlowestRelease(250.0, 50.0);
	inline const FVector2D FastestRelease(650.0, 450.0);

	/** The velocity that takes the feet from the release at this bar to the catch at one that is Next away. Unset when the swing cannot give it. */
	inline TOptional<FVector2D> ReleaseTo(const FVector2D& Next, double Gravity)
	{
		const FVector2D Way = Next + SwingCatches[0].Feet - ReleaseFeet;
		const double Seconds = FMath::Clamp(Way.X / ReleaseVelocity.X, ShortestFlight, LongestFlight);
		const FVector2D Velocity = Way / Seconds + FVector2D(0.0, 0.5 * Gravity * Seconds);
		const bool bCan = Velocity.X >= SlowestRelease.X && Velocity.X <= FastestRelease.X && Velocity.Y >= SlowestRelease.Y && Velocity.Y <= FastestRelease.Y;
		return bCan ? Velocity : TOptional<FVector2D>();
	}
}
