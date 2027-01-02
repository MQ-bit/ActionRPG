// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/ARLedgeHang.h"
#include "Core/ARParkour.h"

class AActor;
class ACharacter;
class UPrimitiveComponent;
struct FHitResult;

/** What the probe decided: the move, where the capsule ends up, and which way to face. */
struct FARParkourProbeResult
{
	ARParkour::EMove Move = ARParkour::EMove::None;
	FVector Target = FVector::ZeroVector;
	/** Height the capsule centre rises to before crossing; clears the obstacle top. */
	float ApexZ = 0.f;
	FRotator Facing = FRotator::ZeroRotator;
	/** Height of the obstacle top above the feet, used to pick the clip. */
	float Height = 0.f;
	float HalfHeight = 0.f;
	/** Distance from the capsule centre to the wall surface, along the move direction. */
	float WallDistance = 0.f;
	/** Mantle: how deep the top is behind the front edge, measured as far as the capsule needs (cm); 0 for a vault. */
	float TopDepth = 0.f;
	TWeakObjectPtr<AActor> Obstacle;
	/** The obstacle's front top edge at the point the probe hit, the direction into it, and the component that has the top. */
	FVector FrontEdgePoint = FVector::ZeroVector;
	FVector Inward = FVector::ForwardVector;
	TWeakObjectPtr<UPrimitiveComponent> ObstacleComponent;
};

/** A ledge to hang from: its edge in front of the character, the direction into the wall, and the capsule's centre hanging (just clear of the wall) and standing on top (bStandable). */
struct FARHangLedge
{
	FVector Edge = FVector::ZeroVector;
	FVector Inward = FVector::ForwardVector;
	FVector HangCenter = FVector::ZeroVector;
	FVector StandCenter = FVector::ZeroVector;
	bool bStandable = false;
	TWeakObjectPtr<UPrimitiveComponent> Component;
};

/** A bar to swing from (ARBarSwing). */
struct FARSwingBar
{
	/** Between the hands. */
	FVector Middle = FVector::ZeroVector;
	/** Across the bar, the way the body swings. */
	FVector Forward = FVector::ForwardVector;
	TWeakObjectPtr<UPrimitiveComponent> Component;
};

/** World queries of the parkour ability; the rules they feed (ARParkour::Classify and the rest) stay free of the world. */
namespace ARParkourProbe
{
	/** Extends the base reach by LookAheadSeconds of ground travel. Returns false if no move is available. */
	bool Probe(const ACharacter& Character, float BaseReachCm, float LookAheadSeconds, FARParkourProbeResult& Out);

	/** Finds a ledge within ReachCm to hang from (ARLedgeHang), with a flat wall for the toes, room to rise to it and room to stand on top; or a hold for the hands only (ARLedgeHang::HoldTag). */
	bool FindHangLedge(const ACharacter& Character, float ReachCm, FARHangLedge& Out);

	/** A higher ledge or hold for a character that runs at its wall (ARLedgeHang::CanWallRun), with floor for the run-up and a flat wall where the feet step. */
	bool FindWallRunLedge(const ACharacter& Character, FARHangLedge& Out);

	/** A flat wall higher than that, without a hold lower down, for a character that runs and pushes straight at it, at most RunUp (cm) before the run up the wall starts. Out is where the hands miss (ARLedgeHang::MissedLedgeHeight), not an edge. */
	bool FindWallRunMiss(const ACharacter& Character, double RunUp, FARHangLedge& Out);

	/** What FindWallRunMiss is to a run up the wall, for a slower character within ReachCm that reaches up from the floor and does not push away: a flat wall higher than it holds (ARLedgeHang::MissedReachHeight). */
	bool FindReachMiss(const ACharacter& Character, double ReachCm, FARHangLedge& Out);

	/** The same for a character in a jump from the floor at FloorZ that is about to reach its wall (ARWallKick), with a flat wall where its foot steps. */
	bool FindWallKickLedge(const ACharacter& Character, double FloorZ, FARHangLedge& Out);

	/** What FindWallRunMiss is to a run up the wall, for that kick. */
	bool FindWallKickMiss(const ACharacter& Character, double FloorZ, FARHangLedge& Out);

	/** The same ledge Step (cm) to the side of From (1 right, -1 left); false where it ends, turns a corner or something is in the way. */
	bool FindHangLedgeBeside(const ACharacter& Character, const FARHangLedge& From, int32 Side, double Step, FARHangLedge& Out);

	/** The ledge around the next corner to the side of From, about 90 degrees and a few steps away at most; false when there is none or something is in the way. */
	bool FindHangLedgeAround(const ACharacter& Character, const FARHangLedge& From, int32 Side, FARHangLedge& Out);

	/** The hold a leap from From ends at; false when there is none at that distance or something is in the way. */
	bool FindLeapLedge(const ACharacter& Character, const FARHangLedge& From, ARLedgeHang::EWay Way, FARHangLedge& Out);

	/** The ledge the character stands on, its edge within ReachCm ahead: the same checks as for a grab, to climb down and hang from it. */
	bool FindHangLedgeBelow(const ACharacter& Character, float ReachCm, FARHangLedge& Out);

	/** The holds of a climbing wall (ARHoldWall::HoldTag) that face a body turned to Inward, in a box around Around with half the size Extent (in front, aside, up). HangCenter is the capsule's centre there, clear of the wall. */
	TArray<FARHangLedge> FindClimbHolds(const ACharacter& Character, const FVector& Around, const FVector& Inward, const FVector& Extent);

	/** Whether the top of Hold goes on as a floor with room to stand, and the way there is free; fills in StandCenter. */
	bool FindTopOfHold(const ACharacter& Character, FARHangLedge& Hold);

	/** Nothing is between the character and Center for its capsule. */
	bool BodyPathClear(const ACharacter& Character, const FVector& Center);
	/** The same from each of Centers to the next. */
	bool BodyPathClear(const ACharacter& Character, std::initializer_list<FVector> Centers);

	/** The bars that a body turned to Forward may swing from, in a box around Around with half the size Extent (ahead, aside, up). Their middle is where the body is along them. */
	TArray<FARSwingBar> FindSwingBars(const ACharacter& Character, const FVector& Around, const FVector& Forward, const FVector& Extent);

	/** Ledge has a top to stand on, and nothing is in the way there. */
	bool ClimbPathClear(const ACharacter& Character, const FARHangLedge& Ledge);

	/** The character's capsule overlaps something at Location; Inset shrinks it (cm), so touching a surface does not count. */
	bool CapsuleBlockedAt(const ACharacter& Character, const FVector& Location, float Inset = 0.f);

	/** No wall within DistanceCm ahead of Start and floor under the way, so an exit's root motion (or a coast) neither pushes into a wall nor goes off an edge. */
	bool ExitPathClear(const ACharacter& Character, const FVector& Start, const FVector& Forward, float DistanceCm);

	/** The wall ahead: how far its face is from the capsule's centre, and how high its top is above the feet. False when there is none with a top. */
	bool FindWallAhead(const ACharacter& Character, float ReachCm, float& OutDistance, float& OutHeight);

	/** The same for a hold on the wall (ARLedgeHang::HoldTag) that the hands get to, whatever the wall's own height. */
	bool FindHoldAhead(const ACharacter& Character, float ReachCm, float& OutDistance, float& OutHeight);

	/** The edge that a body leaving the ground now runs into with its feet: how high it is over them (cm) and after how long (s). False when it lands, or meets a higher or a thin wall. */
	bool FindEdgeInFlight(const ACharacter& Character, double& OutHeight, double& OutSeconds);

	/** Whether GASP's sweep meets anything at all. */
	bool MeetsObstacle(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight);

	/** Whether the body in the air gets over the top that GASP's sweep meets by itself: nothing to catch then. */
	bool FlightClearsTop(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight);

	/** Straight down there is something to land on, at most DistanceCm under the feet. */
	bool FloorBelow(const ACharacter& Character, double DistanceCm);

	/** Floor all the way for DistanceCm ahead, slopes and steps included; a gap the capsule rests across still counts as floor. */
	bool FloorAhead(const ACharacter& Character, float DistanceCm);

	/**
	 * False when GASP's traversal, which looks for an obstacle with this sweep, would climb something the body cannot end on: a loose
	 * physics prop, or a top too narrow to stand on and too high to jump over, with a wall so close behind that the body gets stuck.
	 */
	bool TraversalEndFits(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight);

	/** ARMoveNeeds::TakeoffRunUp for the obstacle this sweep meets; 0 without one. */
	double TakeoffRunUp(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight);

	/** False when the floor ends so far from the obstacle this sweep meets that the steps of a grounded traversal would run on air. */
	bool TraversalRunwayFits(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight);

	/**
	 * The wall over a window that this sweep meets, when only a lower body than a standing one fits through: a sill to vault, enough room
	 * for the clip, and a floor with room to stand behind. Null when a standing body fits or nothing does.
	 */
	UPrimitiveComponent* FindWindowLintel(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight);

	/** Walkable floor about a capsule's half height under Center (not the edge of a platform or a gap). */
	bool FloorUnder(const ACharacter& Character, float HalfHeight, const FVector& Center, FHitResult& OutSupport);
}
