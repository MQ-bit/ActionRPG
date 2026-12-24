// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ARAlert.generated.h"

/** How fast an enemy notices a seen player and how fast it calms down. Pure data, used by ARAlert. */
USTRUCT(BlueprintType)
struct FARAlertTuning
{
	GENERATED_BODY()

	/** At or below this distance (cm) the gauge fills in NearSeconds. */
	UPROPERTY(EditAnywhere, Category = "Alert", meta = (ClampMin = "0"))
	float NearDistance = 300.f;

	/** At or beyond this distance (cm) the gauge fills in FarSeconds (the sight radius). */
	UPROPERTY(EditAnywhere, Category = "Alert", meta = (ClampMin = "0"))
	float FarDistance = 1500.f;

	UPROPERTY(EditAnywhere, Category = "Alert", meta = (ClampMin = "0.01"))
	float NearSeconds = 0.3f;

	UPROPERTY(EditAnywhere, Category = "Alert", meta = (ClampMin = "0.01"))
	float FarSeconds = 3.f;

	/** Half angle of the sight cone (deg); at its edge the gauge fills EdgeFactor times as fast as straight ahead. */
	UPROPERTY(EditAnywhere, Category = "Alert", meta = (ClampMin = "1"))
	float HalfAngleDegrees = 100.f;

	UPROPERTY(EditAnywhere, Category = "Alert", meta = (ClampMin = "0", ClampMax = "1"))
	float EdgeFactor = 0.5f;

	/** Stealth of a crouched character: the gauge fills this many times as fast as for a standing one. */
	UPROPERTY(EditAnywhere, Category = "Alert", meta = (ClampMin = "0", ClampMax = "1"))
	float CrouchedStealth = 0.5f;

	/** Seconds without seeing anything before the gauge starts to drop. */
	UPROPERTY(EditAnywhere, Category = "Alert", meta = (ClampMin = "0"))
	float DecayDelaySeconds = 1.f;

	UPROPERTY(EditAnywhere, Category = "Alert", meta = (ClampMin = "0"))
	float DecayPerSecond = 0.25f;

	/** Slower drop while searching: a player seen again during the search is spotted almost at once. */
	UPROPERTY(EditAnywhere, Category = "Alert", meta = (ClampMin = "0"))
	float SearchDecayPerSecond = 0.1f;
};

/** Alert rules of an enemy: a gauge (0..1) that fills while the player is seen; full means the enemy hunts. */
namespace ARAlert
{
	enum class EState : uint8
	{
		Unaware,
		Suspicious,
		Searching,
		Alerted,
	};

	inline const TCHAR* StateName(EState State)
	{
		switch (State)
		{
		case EState::Suspicious: return TEXT("Suspicious");
		case EState::Searching: return TEXT("Searching");
		case EState::Alerted: return TEXT("Alerted");
		default: return TEXT("Unaware");
		}
	}

	/**
	 * Gauge gained per second while seeing the player at Distance (cm) and AngleDegrees off the enemy's forward. Stealth multiplies it
	 * (1 = in plain view; crouching lowers it in S3).
	 */
	inline float FillPerSecond(float Distance, float AngleDegrees, float Stealth, const FARAlertTuning& T)
	{
		const float DistanceAlpha = T.FarDistance > T.NearDistance ? FMath::Clamp((Distance - T.NearDistance) / (T.FarDistance - T.NearDistance), 0.f, 1.f) : 1.f;
		const float Seconds = FMath::Lerp(T.NearSeconds, T.FarSeconds, DistanceAlpha);
		const float AngleFactor = FMath::Lerp(1.f, T.EdgeFactor, FMath::Clamp(FMath::Abs(AngleDegrees) / T.HalfAngleDegrees, 0.f, 1.f));
		return FMath::Max(0.f, Stealth) * AngleFactor / Seconds;
	}

	/** The gauge after Dt: fills at FillRate while seen; otherwise drops once SecondsUnseen passed the delay (slower while searching). */
	inline float StepGauge(float Gauge, bool bSeen, float FillRate, float SecondsUnseen, bool bSearching, float Dt, const FARAlertTuning& T)
	{
		if (bSeen)
		{
			return FMath::Clamp(Gauge + FillRate * Dt, 0.f, 1.f);
		}
		if (SecondsUnseen < T.DecayDelaySeconds)
		{
			return Gauge;
		}
		return FMath::Clamp(Gauge - (bSearching ? T.SearchDecayPerSecond : T.DecayPerSecond) * Dt, 0.f, 1.f);
	}

	/** The state follows from what the enemy is doing; nothing is stored, so it cannot get out of step with the blackboard. */
	inline EState DeriveState(bool bHasTarget, bool bHasLastKnown, bool bHasInvestigate, float Gauge)
	{
		if (bHasTarget)
		{
			return EState::Alerted;
		}
		if (bHasLastKnown)
		{
			return EState::Searching;
		}
		if (bHasInvestigate || Gauge > 0.f)
		{
			return EState::Suspicious;
		}
		return EState::Unaware;
	}

	/** ToTarget (relative to the enemy) lies within the sight cone, seen from above. */
	inline bool InSightCone(const FVector& Forward, const FVector& ToTarget, const FARAlertTuning& T)
	{
		return (Forward.GetSafeNormal2D() | ToTarget.GetSafeNormal2D()) >= FMath::Cos(FMath::DegreesToRadians(T.HalfAngleDegrees));
	}

	/** A shot from ToShooter (relative to the enemy) comes as a surprise: the enemy is not hunting and could not see the shooter even in plain view. */
	inline bool CanSurprise(bool bHunting, const FVector& Forward, const FVector& ToShooter, const FARAlertTuning& T)
	{
		return !bHunting && !InSightCone(Forward, ToShooter, T);
	}

	/** What the marker above an enemy shows. */
	struct FMarker
	{
		bool bVisible = false;
		/** '?' while unsure or searching, '!' while hunting. */
		TCHAR Glyph = TEXT('?');
		/** Fill of the bar, 0..1. */
		float Fill = 0.f;
		FLinearColor Color = FLinearColor::White;
	};

	inline const FLinearColor MarkerYellow(1.f, 0.85f, 0.1f);
	inline const FLinearColor MarkerOrange(1.f, 0.45f, 0.f);
	inline const FLinearColor MarkerRed(1.f, 0.1f, 0.05f);

	/** Hidden while unaware with an empty gauge; yellow turning orange as the gauge fills; orange while searching; red and full while hunting. */
	inline FMarker MarkerFor(EState State, float Gauge)
	{
		const float Fill = FMath::Clamp(Gauge, 0.f, 1.f);
		switch (State)
		{
		case EState::Alerted:
			return { true, TEXT('!'), 1.f, MarkerRed };
		case EState::Searching:
			return { true, TEXT('?'), Fill, MarkerOrange };
		default:
			if (State == EState::Unaware && Fill <= 0.f)
			{
				return {};
			}
			return { true, TEXT('?'), Fill, FMath::Lerp(MarkerYellow, MarkerOrange, Fill) };
		}
	}
}
