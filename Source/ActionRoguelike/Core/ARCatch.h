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

	/** A body that already falls this fast (cm/s) unfolds as the clip has it: spread out, it would shoot up at the end instead. */
	constexpr double UnfoldFallSpeed = 100.0;
	constexpr double NoUnfoldFallSpeed = 200.0;
	/** From this share of the way on the clip takes over again. */
	constexpr double UnfoldTail = 0.7;

	/**
	 * Upward shift of the pelvis on the way to a hang, so that the tucked body of a jump unfolds all the way there and not in the clip's short blend (ADR-81).
	 * Heights of the pelvis over the feet: Raw as animated now, From and Speed as the way began, To in the hang.
	 */
	inline double UnfoldShift(double Raw, double From, double Speed, double To, double Seconds, double Share)
	{
		const double At = FMath::Clamp(Share, 0.0, 1.0);
		return FMath::CubicInterp(From, Speed * Seconds, To, 0.0, At) - Raw + FMath::SmoothStep(UnfoldTail, 1.0, At) * (Raw - To);
	}

	inline double UnfoldWeight(double VelocityZ)
	{
		return FMath::GetMappedRangeValueClamped(FVector2d(-NoUnfoldFallSpeed, -UnfoldFallSpeed), FVector2d(0.0, 1.0), VelocityZ);
	}
}
