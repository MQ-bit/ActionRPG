// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Core/ARMoveNeeds.h"
#include "CoreMinimal.h"

/** Where a hang by the hands, with the legs straight down, puts the body. Centimetres; heights are measured from the character's feet. */
namespace ARLedgeHang
{
	/** Where the clips are baked to have the body: the ledge above the bottom of the capsule, and the wall in front of its axis (ADR-33, ADR-39). */
	constexpr double LedgeAboveFeet = 198.0;
	constexpr double WallDistance = 33.0;
	constexpr double PelvisAboveFeet = 98.0;
	/** The climb first puts the feet on the wall here. */
	constexpr double BraceBelowLedge = 150.0;
	/** The legs hang lower than the capsule: nothing may be this far under it. */
	constexpr double ToesBelowLedge = 225.0;
	constexpr double LegRoom = ToesBelowLedge - LedgeAboveFeet + 10.0;

	/** How far behind the edge the climb clip ends; stretched further, the body goes through the edge. */
	constexpr double StandInside = 34.0;

	/** The grab clip jumps to GrabClipHeight; higher ledges stretch the jump. */
	constexpr double GrabClipHeight = 283.0;

	inline bool CanGrab(double LedgeHeight)
	{
		return LedgeHeight >= ARMoveNeeds::Hang.MinHeight && LedgeHeight <= ARMoveNeeds::Hang.MaxHeight;
	}

	/** One step sideways along the ledge, as long as its clips. */
	constexpr double ShimmyStep = 62.0;
	/** The ledge has to reach this far to both sides of the body: the hands are at about 20 cm. */
	constexpr double HandReach = 25.0;
	/** How much the edge may rise or fall over one step, and between the hands. */
	constexpr double MaxLedgeStep = 5.0;
	/** Cosine of the largest turn of the wall over one step (about 15 degrees); more is a corner. */
	constexpr double MinWallAlignment = 0.966;

	/** How far past a corner its clip ends: around the end of the wall, and on a wall across the way. */
	constexpr double PastOutsideCorner = 48.0;
	constexpr double PastInsideCorner = 68.0;
	/** The nearest to a corner that its clip starts; up to ShortestStep farther the arms stay out of the wall (ADR-39). */
	constexpr double ToOutsideCorner = 34.0;
	constexpr double ToInsideCorner = 66.0;
	/** The steps before a corner adjust to end at that distance, between these lengths. */
	constexpr double LongestStep = 64.0;
	/** The shorter a step, the more the hands slide: up to 18 cm at 31 cm. The corner clip covers anything less than this. */
	constexpr double ShortestStep = 24.0;

	/** Length of the next step towards a corner that is Excess farther away than its clip wants; 0 to turn now. */
	inline double StepToCorner(double Excess)
	{
		return Excess < ShortestStep ? 0.0 : Excess / FMath::CeilToDouble(Excess / LongestStep);
	}

	/**
	 * On a component that hands can hold but nobody stands on (a strip on a wall, a beam): only these are ledges without a top to climb on.
	 * A strip should not block pawns (collision profile IgnoreOnlyPawn): otherwise nobody can hang from the top of the wall above it.
	 */
	inline const FName HoldTag(TEXT("LedgeHold"));

	/** The way on from a hold. */
	enum class EWay : uint8
	{
		Left,
		Right,
		Up,
		Down,
		/** To the wall behind. */
		Back,
		/** Lets go, also with a hold below. */
		Off
	};

	/** 1 right, -1 left, 0 neither. */
	inline int32 SideOf(EWay Way)
	{
		return Way == EWay::Right ? 1 : Way == EWay::Left ? -1 : 0;
	}

	/** From one hold to the next in a leap (cm): the clip's own distance, and as far as it may be warped (ADR-49). */
	struct FLeap
	{
		double Nearest;
		double Clip;
		double Farthest;
	};
	constexpr FLeap LeapAside{120.0, 155.0, 185.0};
	constexpr FLeap LeapUp{70.0, 88.0, 105.0};
	/** From as near as up: a key that leads up to a ledge must not drop the body on the way back. */
	constexpr FLeap LeapDown{LeapUp.Nearest, 120.0, 150.0};
	/** From wall to wall. */
	constexpr FLeap LeapBack{235.0, 265.0, 295.0};
	/** How much higher or lower the hold to the side or behind may be. */
	constexpr double MaxLeapRise = 15.0;

	/** In a leap to the wall behind, the body jumps this much (cm) out of the picture. */
	constexpr double LeapBackViewLift = 40.0;
	/** From the wall a body hangs on to the pivot of its view (cm). */
	constexpr double WallToView = 73.0;

	/** How far (cm) the view may rise in that leap. A camera over a wall, whose top is WallTop above the pivot, would drop behind it when the view sinks again. */
	inline double LeapBackViewRise(double WallTop, double Gap, double PitchDegrees)
	{
		return FMath::Clamp(WallTop + FMath::Tan(FMath::DegreesToRadians(PitchDegrees)) * (Gap - WallToView), 0.0, LeapBackViewLift);
	}

	/** A jump catches a ledge LedgeHeight above its feet by itself, once it is high enough for the clip or rises no more, unless the body moves or is pushed away from the wall. */
	inline bool CatchesInJump(double LedgeHeight, const FVector& Velocity, const FVector& Push, const FVector& Inward)
	{
		return (LedgeHeight <= GrabClipHeight || Velocity.Z <= 0.0) && FVector::DotProduct(Velocity, Inward) >= -1.0 && FVector::DotProduct(Push, Inward) >= -1.0;
	}

	/** Faster than this (cm/s) the clips stop a fall within a few frames and throw the body back up. */
	constexpr double MaxFallCatchSpeed = 600.0;

	/** Without a jump, a body that has fallen Fallen (cm) catches by itself what the held key goes into. A ledge it let go of has to be out of its reach first. */
	inline bool CatchesInFall(double FallSpeed, double Fallen, bool bLetGo)
	{
		return FallSpeed > 0.0 && FallSpeed <= MaxFallCatchSpeed && (!bLetGo || Fallen > ARMoveNeeds::Hang.MaxHeight - LedgeAboveFeet);
	}

	/** A body that falls faster than this (cm/s) when it takes a ledge is thrown back up. */
	constexpr double LateCatchFallSpeed = 50.0;
	/** Where the floor ends before the jump would get there in time, the run-up ends this long (s) before the floor does. */
	constexpr double RunUpEdgeSeconds = 0.03;

	/** How far (cm) a jump at Speed carries the body while its feet are still high enough to catch a ledge LedgeHeight above the floor, and it falls no faster than MaxFallSpeed; negative when it never gets that high. */
	inline double CatchCarry(double LedgeHeight, double Speed, double JumpSpeed, double Gravity, double MaxFallSpeed = UE_BIG_NUMBER)
	{
		// The catch is looked for once a frame.
		constexpr double Margin = 0.05;
		const double FallSpeedSquared = JumpSpeed * JumpSpeed - 2.0 * Gravity * FMath::Max(LedgeHeight - ARMoveNeeds::Hang.MaxHeight, 0.0);
		return FallSpeedSquared < 0.0 ? -1.0 : Speed * ((JumpSpeed + FMath::Min(FMath::Sqrt(FallSpeedSquared), MaxFallSpeed)) / Gravity - Margin);
	}

	/**
	 * The clip that runs up the wall in two steps (ARMoveNeeds::WallRun): its own ledge is at 335 cm, its run-up starts this far from the wall.
	 */
	constexpr double WallRunClipDistance = 256.0;
	constexpr double WallRunClipSpeed = 427.0;
	/** Cosine of how far (about 25 degrees) the run may be turned from the wall. */
	constexpr double WallRunFacing = 0.906;
	/** Where the feet step on the wall, above the floor. */
	constexpr double WallRunSteps[] = {67.0, 127.0};
	/** From the wall to the body as it takes off. */
	constexpr double WallRunTakeoffDistance = 90.0;
	/** How far the body still rises, and moves in, once the first hand has the edge. */
	constexpr double WallRunRiseAfterTouch = 27.0;
	constexpr double WallRunInAfterTouch = 1.6;

	inline bool IsWallRunHeight(double LedgeHeight, double Speed)
	{
		return LedgeHeight >= ARMoveNeeds::WallRun.MinHeight && LedgeHeight <= ARMoveNeeds::WallRun.MaxHeight && Speed >= ARMoveNeeds::WallRun.MinSpeed;
	}

	/** Velocity is that of a body on the floor, Distance from its middle to the wall. */
	inline bool CanWallRun(double LedgeHeight, double Distance, const FVector& Velocity, const FVector& Inward)
	{
		return IsWallRunHeight(LedgeHeight, Velocity.Size2D()) && Distance >= ARMoveNeeds::WallRun.MinDistance && Distance <= ARMoveNeeds::WallRun.MaxDistance
			&& FVector::DotProduct(Velocity.GetSafeNormal2D(), Inward) >= WallRunFacing;
	}

	/** On a wall too high to run up the hands get as high as at a ledge here, and slip off. */
	constexpr double MissedLedgeHeight = 350.0;
	/** A body too slow to run up a wall reaches for a ledge here instead: under the highest one it holds, so that it clearly falls short. */
	constexpr double MissedReachHeight = 300.0;
	/** The hands of the grab clips hook over an edge: at a flat wall they stay this far (cm) out. */
	constexpr double MissedReachOut = 15.0;

	/** Time (s) in the clip at which its body is Distance from the wall: the run-up has an even speed. */
	inline double WallRunStartTime(double Distance)
	{
		return FMath::Max(0.0, (WallRunClipDistance - Distance) / WallRunClipSpeed);
	}

	/** To the right of a body that faces Inward. */
	inline FVector Rightward(const FVector& Inward)
	{
		return FVector::CrossProduct(FVector::UpVector, Inward);
	}

	/** Which way a push in Direction moves a body that faces Inward: 1 right, -1 left, 0 when it is mostly into or away from the wall. */
	inline int32 ShimmySide(const FVector& Direction, const FVector& Inward)
	{
		const double Along = FVector::DotProduct(Direction.GetSafeNormal2D(), Rightward(Inward));
		return FMath::Abs(Along) >= 0.7 ? (Along > 0.0 ? 1 : -1) : 0;
	}

	/** A push in Direction goes into the wall. */
	inline bool PushesIn(const FVector& Direction, const FVector& Inward)
	{
		return FVector::DotProduct(Direction.GetSafeNormal2D(), Inward) > 0.7;
	}

	/** Feet of a body that hangs from Edge and faces Inward (horizontal unit vector into the wall). */
	inline FVector HangFeet(const FVector& Edge, const FVector& Inward)
	{
		return Edge - Inward * WallDistance - FVector::UpVector * LedgeAboveFeet;
	}

	/** Feet at the moment the first hand takes the edge in the clips that step on the wall. */
	inline FVector TouchFeet(const FVector& Edge, const FVector& Inward)
	{
		return HangFeet(Edge, Inward) - Inward * WallRunInAfterTouch - FVector::UpVector * WallRunRiseAfterTouch;
	}

	/** From on top of a ledge: how far ahead its edge may be to climb down from it, and the cosine of how far the body may be turned from it. */
	constexpr double DropReach = 80.0;
	constexpr double DropFacing = 0.866;

	/** The clip down starts from a stand: a faster body (cm/s) brakes first. */
	constexpr double DropMaxSpeed = 100.0;
	/** A braking body stops at most this far (cm) past the edge, where it still stands. */
	constexpr double DropOverhang = 10.0;
	/** How much farther (cm) than at the press the edge may be while braking, for what the brake falls short of its curve. */
	constexpr double DropBrakeSlack = 10.0;

	/** A push in Direction goes over the edge of a ledge whose wall faces Inward. */
	inline bool DropsTowards(const FVector& Direction, const FVector& Inward)
	{
		return FVector::DotProduct(Direction.GetSafeNormal2D(), Inward) <= -0.7;
	}

	/** On the way down the body turns this far (cm) to its right, as it will hang. */
	constexpr double DropTurnAside = 38.0;

	/** Feet of that body when its hands come down on the edge: half turned, it looks along the edge to the left. */
	inline FVector DropTurnFeet(const FVector& Edge, const FVector& Inward)
	{
		return Edge + Inward * 4.0 + Rightward(Inward) * DropTurnAside - FVector::UpVector * 7.0;
	}
}
