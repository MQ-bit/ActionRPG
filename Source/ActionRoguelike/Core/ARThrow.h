// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Ballistic path rules for thrown items (cm, cm/s), so they can be unit tested without a world. GravityZ is negative, e.g. -980. */
namespace ARThrow
{
	/** Closer than this horizontally counts as straight up; the angle formula divides by the horizontal distance. */
	constexpr double StraightUpDistance = 1.0;

	inline FVector PointAt(const FVector& Start, const FVector& Velocity, double GravityZ, double Time)
	{
		return Start + Velocity * Time + FVector(0.0, 0.0, 0.5 * GravityZ * Time * Time);
	}

	/** Lower-arc launch velocity that passes through Target at the given speed; false (OutVelocity zero) when out of range. */
	inline bool SolveLaunch(const FVector& Start, const FVector& Target, double Speed, double GravityZ, FVector& OutVelocity)
	{
		OutVelocity = FVector::ZeroVector;
		if (Speed <= 0.0 || GravityZ >= 0.0)
		{
			return false;
		}

		const double G = -GravityZ;
		const FVector Delta = Target - Start;
		const double Dist = FVector(Delta.X, Delta.Y, 0.0).Size();
		const double SpeedSq = Speed * Speed;

		if (Dist < StraightUpDistance)
		{
			// Going straight up reaches the apex at Speed^2 / 2G; anything higher is out of reach.
			if (Delta.Z > SpeedSq / (2.0 * G))
			{
				return false;
			}
			OutVelocity = FVector(0.0, 0.0, Speed);
			return true;
		}

		const double Discriminant = SpeedSq * SpeedSq - G * (G * Dist * Dist + 2.0 * Delta.Z * SpeedSq);
		if (Discriminant < 0.0)
		{
			return false;
		}

		const double Tan = (SpeedSq - FMath::Sqrt(Discriminant)) / (G * Dist);
		const double Cos = 1.0 / FMath::Sqrt(1.0 + Tan * Tan);
		const FVector Dir(Delta.X / Dist, Delta.Y / Dist, 0.0);
		OutVelocity = (Dir * Cos + FVector(0.0, 0.0, Tan * Cos)) * Speed;
		return true;
	}

	/** SolveLaunch's velocity, or, when Target is out of reach, a 45-degree throw in Target's direction (the farthest a throw at Speed goes). */
	inline FVector LaunchToward(const FVector& Start, const FVector& Target, double Speed, double GravityZ)
	{
		FVector Velocity;
		if (SolveLaunch(Start, Target, Speed, GravityZ, Velocity))
		{
			return Velocity;
		}
		const FVector Dir = FVector(Target.X - Start.X, Target.Y - Start.Y, 0.0).GetSafeNormal();
		if (Dir.IsZero())
		{
			return FVector(0.0, 0.0, Speed);
		}
		return (Dir + FVector::UpVector) * (Speed / FMath::Sqrt(2.0));
	}

	/**
	 * A full-body (standing) pose may stay only while its owner stands still and has turned at most ToleranceDegrees from the yaw it
	 * began at: past that the feet, locked in the pose, would pivot on the floor.
	 */
	inline bool KeepsStandingPose(bool bStandingStill, double StartYaw, double Yaw, double ToleranceDegrees)
	{
		return bStandingStill && FMath::Abs(FMath::FindDeltaAngleDegrees(StartYaw, Yaw)) <= ToleranceDegrees;
	}

	/** Share of a pull spent lifting the prop straight up before it flies to the hand. */
	constexpr double PullLiftShare = 0.35;

	/**
	 * Where a pulled prop is at Alpha (0..1) of the pull: it rises LiftCm with an ease-out, then arcs to To, passes it by up to
	 * OvershootCm and settles back on it (a heavy thing caught by force).
	 */
	inline FVector PullPoint(const FVector& From, const FVector& To, double Alpha, double LiftCm, double OvershootCm)
	{
		const double A = FMath::Clamp(Alpha, 0.0, 1.0);
		const FVector Lifted = From + FVector(0.0, 0.0, LiftCm);
		if (A <= PullLiftShare)
		{
			const double U = A / PullLiftShare;
			return From + FVector(0.0, 0.0, LiftCm * (1.0 - (1.0 - U) * (1.0 - U)));
		}
		const double U = (A - PullLiftShare) / (1.0 - PullLiftShare);
		// "Back" ease, s = 1.2: it peaks PeakOvershoot past 1 at U = 0.64 and comes back to 1.
		constexpr double S = 1.2;
		constexpr double PeakOvershoot = 0.0530;
		const double V = U - 1.0;
		const double Eased = 1.0 + (S + 1.0) * V * V * V + S * V * V;
		const FVector Control = (Lifted + To) * 0.5 + FVector(0.0, 0.0, 0.25 * FVector::Dist(Lifted, To));
		auto Bezier = [&](double T) { return Lifted * ((1.0 - T) * (1.0 - T)) + Control * (2.0 * T * (1.0 - T)) + To * (T * T); };
		// Past the end it goes on along the arrival direction, a fixed distance whatever the pull's length.
		return Eased <= 1.0 ? Bezier(Eased) : To + (To - Control).GetSafeNormal() * (OvershootCm * (Eased - 1.0) / PeakOvershoot);
	}

	/** Share of the time to the release spent drawing the prop back towards the body; the rest throws it forward to the release point. */
	constexpr double WindupBackShare = 0.55;

	/** How far back (0..1 of the pull-back) the prop is at T (0..1 of the time to the release): eased back, then accelerating forward to 0. */
	inline double WindupPull(double T)
	{
		const double A = FMath::Clamp(T, 0.0, 1.0);
		if (A <= WindupBackShare)
		{
			return FMath::SmoothStep(0.0, 1.0, A / WindupBackShare);
		}
		const double U = (A - WindupBackShare) / (1.0 - WindupBackShare);
		return 1.0 - U * U;
	}

	/** Slow drift (cm) of a held prop around its hold point at Seconds into the hold; each axis stays within AmplitudeCm. */
	inline FVector HoverDrift(double Seconds, double AmplitudeCm)
	{
		const double Tau = 2.0 * UE_DOUBLE_PI;
		return FVector(FMath::Sin(Seconds * 0.53 * Tau), FMath::Sin(Seconds * 0.41 * Tau + 1.3), FMath::Sin(Seconds * 0.67 * Tau + 2.1)) * AmplitudeCm;
	}

	/**
	 * How well a prop suits a pull, lower is better: degrees between the view direction and the prop, plus DegreesPerMeter for each meter
	 * between the puller and the prop. The prop nearest the screen centre wins unless it is much farther away.
	 */
	inline double GrabScore(const FVector& ViewLocation, const FVector& ViewDirection, const FVector& PullerLocation, const FVector& PropLocation,
		double DegreesPerMeter)
	{
		const double Cos = FVector::DotProduct((PropLocation - ViewLocation).GetSafeNormal(), ViewDirection.GetSafeNormal());
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Cos, -1.0, 1.0))) + DegreesPerMeter * FVector::Dist(PullerLocation, PropLocation) / 100.0;
	}

	/** Up to Count points every Step seconds, starting at Start; the last one is cut to GroundZ where the path crosses it (straight chord, so slightly short of the true landing). */
	inline void SamplePath(const FVector& Start, const FVector& Velocity, double GravityZ, int32 Count, double Step, double GroundZ, TArray<FVector>& OutPoints)
	{
		OutPoints.Reset();
		if (Count < 1)
		{
			return;
		}

		OutPoints.Add(Start);
		for (int32 Index = 1; Index < Count; ++Index)
		{
			const FVector Point = PointAt(Start, Velocity, GravityZ, Index * Step);
			if (Point.Z < GroundZ)
			{
				const FVector Prev = OutPoints.Last();
				if (Prev.Z >= GroundZ)
				{
					OutPoints.Add(FMath::Lerp(Prev, Point, (Prev.Z - GroundZ) / (Prev.Z - Point.Z)));
				}
				return;
			}
			OutPoints.Add(Point);
		}
	}
}
