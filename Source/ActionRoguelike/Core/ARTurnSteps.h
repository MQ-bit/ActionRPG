// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Steps for a body that turns on the spot without a turn clip: each foot stays planted while the animated foot turns away under the
 * body, then is lifted over to it, one foot at a time. World space, no engine state, so it can be unit tested.
 */
struct FARTurnSteps
{
	/** How far behind (degrees, cm) a foot may fall while the body turns before it steps, and once the body is still again. */
	static constexpr float TurningDegrees = 30.f;
	static constexpr float TurningCm = 15.f;
	static constexpr float SettledDegrees = 8.f;
	static constexpr float SettledCm = 4.f;
	/** A turn too fast for the steps drags the planted foot along at this lag: more would wring the leg. */
	static constexpr float MaxDegrees = 60.f;
	static constexpr float StepSeconds = 0.2f;
	static constexpr float LiftCm = 6.f;

	/** Where the feet are to be shown, left and right. */
	FTransform Foot[2];

	void Reset() { bStarted = false; }

	void Update(const FTransform (&Animated)[2], float DeltaSeconds)
	{
		if (!bStarted)
		{
			for (int32 Side = 0; Side < 2; ++Side)
			{
				Foot[Side] = Last[Side] = Animated[Side];
			}
			Stepping = INDEX_NONE;
			bStarted = true;
			return;
		}
		if (DeltaSeconds <= 0.f)
		{
			return;
		}
		float Need[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const bool bStill = Degrees(Last[Side], Animated[Side]) < 20.f * DeltaSeconds && Cm(Last[Side], Animated[Side]) < 10.f * DeltaSeconds;
			Last[Side] = Animated[Side];
			const float Lag = Degrees(Foot[Side], Animated[Side]);
			if (Side != Stepping)
			{
				if (Lag > MaxDegrees)
				{
					Foot[Side].Blend(Animated[Side], FTransform(Foot[Side]), MaxDegrees / Lag);
				}
				// Only the spot and the facing are held: a foot caught in the air or on its toes when the body stopped still comes down flat.
				FQuat Tilt;
				FQuat Facing;
				(Foot[Side].GetRotation() * Animated[Side].GetRotation().Inverse()).ToSwingTwist(FVector::UpVector, Tilt, Facing);
				const FVector Spot = Foot[Side].GetLocation();
				Foot[Side] = FTransform(Facing * Animated[Side].GetRotation(), FVector(Spot.X, Spot.Y, Animated[Side].GetLocation().Z));
			}
			Need[Side] = FMath::Max(Lag / (bStill ? SettledDegrees : TurningDegrees), Cm(Foot[Side], Animated[Side]) / (bStill ? SettledCm : TurningCm));
		}
		if (Stepping == INDEX_NONE)
		{
			const int32 Worse = Need[1] > Need[0] ? 1 : 0;
			if (Need[Worse] < 1.f)
			{
				return;
			}
			Stepping = Worse;
			Progress = 0.f;
			From = Foot[Worse];
		}
		Progress = FMath::Min(Progress + DeltaSeconds / StepSeconds, 1.f);
		Foot[Stepping].Blend(From, Animated[Stepping], FMath::SmoothStep(0.f, 1.f, Progress));
		Foot[Stepping].AddToTranslation(FVector(0.0, 0.0, LiftCm * FMath::Sin(UE_PI * Progress)));
		// Rounding would otherwise leave the landed foot following the body for one more frame.
		if (Progress >= 1.f - UE_KINDA_SMALL_NUMBER)
		{
			Stepping = INDEX_NONE;
		}
	}

private:
	static float Degrees(const FTransform& A, const FTransform& B) { return FMath::RadiansToDegrees(static_cast<float>(A.GetRotation().AngularDistance(B.GetRotation()))); }
	static float Cm(const FTransform& A, const FTransform& B) { return static_cast<float>(FVector::Dist2D(A.GetLocation(), B.GetLocation())); }

	FTransform Last[2];
	FTransform From;
	float Progress = 0.f;
	int32 Stepping = INDEX_NONE;
	bool bStarted = false;
};
