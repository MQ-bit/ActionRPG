// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ARNarrowPath.generated.h"

UENUM()
enum class EARNarrowPathKind : uint8
{
	/** Along a wall with the back to it. The line runs 23 cm in front of the wall, on a ledge 40 cm deep. */
	Ledge,
	/** Sideways between two walls 50 to 55 cm apart. The line runs 23 cm in front of the wall behind the body. */
	Gap,
	/** Forwards along the middle of a beam about 25 cm wide. */
	Beam,
};

/** Rules of the narrow paths. Centimetres along the path; Way is 1 towards its end and -1 towards its start. */
namespace ARNarrowPath
{
	/** What the clips of a kind cover; Tools/Gasp/import_narrow_path.py checks them against the same numbers. */
	struct FMoves
	{
		double Step;
		/** The enter clip ends this far past the end of the path it comes in at. */
		double EnterTo;
		/** The leave clip starts this far before the other end and stops this far past it, and to the side of the line, away from the wall. */
		double LeaveFrom;
		double LeaveTo;
		double LeaveAside;
	};

	inline constexpr FMoves LedgeMoves{.Step = 39.4, .EnterTo = 66.0, .LeaveFrom = 24.0, .LeaveTo = 37.6, .LeaveAside = 30.0};
	inline constexpr FMoves GapMoves{.Step = 42.5, .EnterTo = 34.0, .LeaveFrom = 12.0, .LeaveTo = 35.0, .LeaveAside = 0.0};
	inline constexpr FMoves BeamMoves{.Step = 76.7, .EnterTo = 30.0, .LeaveFrom = 66.0, .LeaveTo = 108.0, .LeaveAside = 0.0};

	inline const FMoves& MovesOf(EARNarrowPathKind Kind)
	{
		return Kind == EARNarrowPathKind::Ledge ? LedgeMoves : Kind == EARNarrowPathKind::Gap ? GapMoves : BeamMoves;
	}

	/** Where the corner clips of a ledge start and end, from the corner of the line. */
	constexpr double ToCorner = 50.8;
	constexpr double PastCorner = 45.2;

	/** A step may be this much of its clip's length. The more it differs, the more the feet slide. */
	constexpr double ShortestStep = 0.5;
	constexpr double LongestStep = 1.15;

	/** Length of the next step when the corner or leave clip starts Left farther on; 0 to play that clip now. */
	inline double NextStep(double Left, double ClipStep)
	{
		return Left < ClipStep * ShortestStep ? 0.0 : Left / FMath::CeilToDouble(Left / (ClipStep * LongestStep));
	}

	/** Which way a push moves along a path that runs in Direction; 0 when less than MinAlong of it goes along. On the path a little is enough: the view looks aslant at a ledge. */
	inline int32 PushWay(const FVector& Push, const FVector& Direction, double MinAlong = 0.2)
	{
		const double Along = FVector::DotProduct(Push.GetSafeNormal2D(), Direction);
		return FMath::Abs(Along) >= MinAlong ? (Along > 0.0 ? 1 : -1) : 0;
	}

	/** The wall is this close to the line. */
	constexpr double WallGap = 23.0;
	constexpr double ViewArm = 400.0;
	constexpr double MinViewToWall = 35.0;
	constexpr double MaxViewToWall = 75.0;

	/**
	 * How far (degrees) the view turns from the way along a ledge towards the wall. Right behind the body the wall beside it would stop the
	 * camera; with only Room (cm) up to a wall across the way behind it, past an inside corner, the view looks more from the side.
	 */
	inline double ViewToWall(double Room)
	{
		return FMath::Clamp(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Room / ViewArm, 0.0, 1.0))), MinViewToWall, MaxViewToWall);
	}

	/** From where a body enters: before the end of the path, a little past it, to the side of it, and above or below it. Between the walls of a gap the capsule gets no nearer than 34. */
	constexpr double EnterBefore = 45.0;
	constexpr double EnterPast = 20.0;
	constexpr double EnterAside = 60.0;
	constexpr double EnterHeight = 30.0;
	constexpr double EnterAlong = 0.7;
	/** Slower than this (cm/s) a body on its way in does not get. */
	constexpr double SlowestApproach = 60.0;

	/** How far (cm) a pushed body still has to go before it enters; not above 0 when it enters now, unset when the push does not lead in. FromEnd: from the path's end to its feet; Inwards: the direction of the path there. */
	inline TOptional<double> LeftToEnter(const FVector& Push, const FVector& FromEnd, const FVector& Inwards)
	{
		const double Along = FVector::DotProduct(FromEnd, Inwards);
		const bool bLeadsIn = PushWay(Push, Inwards, EnterAlong) > 0 && Along <= EnterPast
			&& (FromEnd - Inwards * Along).Size2D() <= EnterAside && FMath::Abs(FromEnd.Z) <= EnterHeight;
		return bLeadsIn ? TOptional<double>(-Along - EnterBefore) : TOptional<double>();
	}
}
