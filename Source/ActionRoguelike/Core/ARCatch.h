// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** The way of a body in the air to a ledge it catches: it brakes from its own speed instead of being snatched there (ADR-78). Centimetres and seconds. */
namespace ARCatch
{
	/** Mean speed on the way as a share of the speed the body comes with: above two thirds the curve first speeds up. */
	constexpr double MeanSpeedShare = 2.0 / 3.0;
	/** A slower body is pulled at least this fast, or it would hang in the air. */
	constexpr double MinSpeed = 250.0;
	constexpr double MaxSeconds = 0.35;
	/** Hardest a fall is turned round (cm/s2), about six times gravity: a small rise in a clip's own 0.1 s throws a falling body up. */
	constexpr double MaxLift = 6000.0;
	/** With more speed than this many times the way, the curve would swing past the ledge and into the wall. */
	constexpr double MaxCarry = 2.5;

	inline double Seconds(const FVector& Way, const FVector& Velocity)
	{
		const double Speed = FMath::Max(FVector::DotProduct(Velocity, Way.GetSafeNormal()), MinSpeed);
		// Position() leaves with (6 Way - 4 Velocity * Seconds) / Seconds^2: the time at which that is MaxLift.
		const double Root = 4.0 * FMath::Square(Velocity.Z) + 6.0 * MaxLift * Way.Z;
		const double LiftSeconds = Root > 0.0 ? (FMath::Sqrt(Root) - 2.0 * Velocity.Z) / MaxLift : 0.0;
		return FMath::Min(FMath::Max(Way.Size() / (MeanSpeedShare * Speed), LiftSeconds), MaxSeconds);
	}

	/** What the body keeps of Velocity on Way: along the floor no more than it can brake. */
	inline FVector Carried(const FVector& Way, const FVector& Velocity, double Seconds)
	{
		const double Fastest = MaxCarry * Way.Size2D() / FMath::Max(Seconds, UE_KINDA_SMALL_NUMBER);
		const FVector Along = Velocity.GetClampedToMaxSize2D(Fastest);
		return FVector(Along.X, Along.Y, Velocity.Z);
	}

	/** Where the body is at Share (0 to 1) of Seconds: it leaves From at Velocity and gets to To at EndVelocity. */
	inline FVector Position(const FVector& From, const FVector& Velocity, const FVector& To, const FVector& EndVelocity, double Seconds, double Share)
	{
		return FMath::CubicInterp(From, Velocity * Seconds, To, EndVelocity * Seconds, FMath::Clamp(Share, 0.0, 1.0));
	}
}
