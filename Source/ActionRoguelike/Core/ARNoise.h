// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Noise rules for sound-reacting enemies as plain numbers (cm, seconds), so they can be unit tested without a world. */
namespace ARNoise
{
	constexpr uint8 Footstep = 0;
	constexpr uint8 Gunshot = 1;
	constexpr uint8 Impact = 2;

	struct FARNoiseEvent
	{
		FVector Location = FVector::ZeroVector;
		/** Hearing radius in cm: the event is audible to anyone within it. */
		float Loudness = 0.f;
		double Time = 0.0;
		uint8 Kind = Footstep;
	};

	/**
	 * Upper bound of every enemy's hearing (cm). A noise is reported with Loudness = radius / HearingRangeCm, so the engine's hearing check
	 * (distance <= HearingRange * Loudness) uses the noise's own radius and the listener reads the radius back from the stimulus strength.
	 */
	constexpr float HearingRangeCm = 3000.f;

	inline float LoudnessForRadius(float RadiusCm) { return FMath::Clamp(RadiusCm / HearingRangeCm, 0.f, 1.f); }
	inline float RadiusForLoudness(float Loudness) { return Loudness * HearingRangeCm; }

	/**
	 * Footstep radius (cm) at a ground speed: 0 when standing or crouched, WalkRadius up to WalkSpeed, then linear up to JogRadius at
	 * JogSpeed, then (when SprintSpeed is above JogSpeed) linear up to SprintRadius at SprintSpeed.
	 */
	inline float FootstepRadius(float Speed, float WalkSpeed, float JogSpeed, float WalkRadius, float JogRadius, bool bCrouched,
		float SprintSpeed = 0.f, float SprintRadius = 0.f)
	{
		if (bCrouched || Speed < 10.f)
		{
			return 0.f;
		}
		if (Speed <= WalkSpeed)
		{
			return WalkRadius;
		}
		if (SprintSpeed > JogSpeed && Speed > JogSpeed)
		{
			return FMath::Lerp(JogRadius, SprintRadius, FMath::Clamp((Speed - JogSpeed) / (SprintSpeed - JogSpeed), 0.f, 1.f));
		}
		if (JogSpeed <= WalkSpeed)
		{
			return JogRadius;
		}
		return FMath::Lerp(WalkRadius, JogRadius, FMath::Clamp((Speed - WalkSpeed) / (JogSpeed - WalkSpeed), 0.f, 1.f));
	}

	/** Landing radius (cm) after a fall: 0 below MinHeight, then linear from MinRadius to MaxRadius at MaxHeight and above. */
	inline float LandingRadius(float FallHeight, float MinHeight, float MaxHeight, float MinRadius, float MaxRadius)
	{
		if (FallHeight < MinHeight)
		{
			return 0.f;
		}
		const float Alpha = MaxHeight > MinHeight ? FMath::Clamp((FallHeight - MinHeight) / (MaxHeight - MinHeight), 0.f, 1.f) : 1.f;
		return FMath::Lerp(MinRadius, MaxRadius, Alpha);
	}

	inline bool CanHear(const FVector& Listener, const FARNoiseEvent& Event, double Now, double MaxAgeSeconds)
	{
		return Event.Loudness > 0.f
			&& FVector::Dist(Listener, Event.Location) <= Event.Loudness
			&& Now - Event.Time <= MaxAgeSeconds;
	}

	/** Index of the audible event with the highest Loudness - distance (newest wins a tie, then the lower index); INDEX_NONE if nothing is audible. */
	inline int32 PickNoiseToInvestigate(const FVector& Listener, const TArray<FARNoiseEvent>& Events, double Now, double MaxAgeSeconds)
	{
		int32 Best = INDEX_NONE;
		double BestScore = 0.0;
		for (int32 Index = 0; Index < Events.Num(); ++Index)
		{
			const FARNoiseEvent& Event = Events[Index];
			if (!CanHear(Listener, Event, Now, MaxAgeSeconds))
			{
				continue;
			}

			const double Score = Event.Loudness - FVector::Dist(Listener, Event.Location);
			if (Best == INDEX_NONE || Score > BestScore || (Score == BestScore && Event.Time > Events[Best].Time))
			{
				Best = Index;
				BestScore = Score;
			}
		}
		return Best;
	}
}
