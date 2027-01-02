// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARParkourProbe.h"

#include "ActionRoguelike.h"
#include "Algo/Sort.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Core/ARBarSwing.h"
#include "Core/ARHoldWall.h"
#include "Core/ARMovement.h"
#include "Core/ARWallKick.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	/** Trace height for the wall in front; anything lower is a step the capsule walks over. */
	constexpr float KneeHeight = 40.f;
	/** The top surface is looked for from this height above the feet; taller things are not climbable anyway. */
	constexpr float TopProbeHeight = ARMoveNeeds::Climb.MaxHeight + 100.f;
	/** A wall is followed up to here: as high as a jump lifts the hands. */
	constexpr float TallestWall = ARMoveNeeds::Hang.MaxHeight + 100.f;
	/** How finely a wall is followed up before its edge is narrowed down, and how far back a wall may step and still go on (cm). */
	constexpr float WallScanStepCm = 25.f;
	constexpr float WallStepBackCm = 10.f;
	constexpr float ClearanceProbeLength = 400.f;
	/** The top depth is measured this far beyond what the capsule needs at the usual spot, so a clip can move its landing inward (cm). */
	constexpr float MantleDepthScanExtraCm = 40.f;
	/** Obstacles deeper than this count as "very thick"; only the vault thickness limit matters. */
	constexpr float MaxThicknessProbe = 400.f;
	/** How far behind the plane of the wall the next hold may be (cm): the wall may curve a little. */
	constexpr float NextWallSearchCm = 20.f;
	/** From this many steps before a corner on, the steps adjust to it: far enough to share the way out between two reaches. */
	constexpr int32 CornerLookAheadSteps = 5;
	/** How finely a hold to the side is looked for (cm). */
	constexpr double LeapSearchStepCm = 5.0;

	struct FProbeContext
	{
		UWorld& World;
		FCollisionQueryParams Params;
		float Radius;
		float HalfHeight;
		FVector Origin;
		FVector Forward;
		float FeetZ;

		FProbeContext(const ACharacter& InCharacter, UWorld& InWorld)
			: World(InWorld)
			, Params(SCENE_QUERY_STAT(ARParkourProbe), false, &InCharacter)
			, Radius(InCharacter.GetCapsuleComponent()->GetScaledCapsuleRadius())
			, HalfHeight(InCharacter.GetCapsuleComponent()->GetScaledCapsuleHalfHeight())
			, Origin(InCharacter.GetActorLocation())
			, Forward(InCharacter.GetActorForwardVector().GetSafeNormal2D())
			, FeetZ(Origin.Z - HalfHeight)
		{
		}

		bool Trace(FHitResult& Hit, const FVector& From, const FVector& To) const
		{
			return World.LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params);
		}

		bool TraceDown(FHitResult& Hit, const FVector& At) const
		{
			return Trace(Hit, FVector(At.X, At.Y, FeetZ + TopProbeHeight), FVector(At.X, At.Y, FeetZ - 10.f));
		}

		bool Fits(const FVector& Center) const
		{
			return !World.OverlapBlockingTestByChannel(Center, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius, HalfHeight), Params);
		}

		/** Swept a little smaller than the capsule, which may already touch the wall or the floor. */
		bool PathClear(const FVector& From, const FVector& To) const
		{
			return !World.SweepTestByChannel(From, To, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius - 2.f, HalfHeight - 2.f), Params);
		}

		/** Capsule centre height for standing on a surface point: on a slope the rounded bottom sits higher than on flat ground. */
		double CenterZOn(const FHitResult& Support) const
		{
			return Support.ImpactPoint.Z + HalfHeight - Radius + Radius / FMath::Max(Support.ImpactNormal.Z, 0.7f) + 2.f;
		}
	};

	/**
	 * A near-vertical surface in front (floors and ramps are not obstacles), and its top. The wall is followed up from the knee to where it
	 * ends or steps back, and the top is looked at from just above that edge. So it may be built from any pieces, lean a little, or have
	 * something above it, but not be a loose physics prop. OutWall is the wall just under the edge.
	 */
	bool FindWallAndTop(const FProbeContext& Probe, float ReachCm, FHitResult& OutWall, FHitResult& OutTop)
	{
		const auto TraceWall = [&Probe, ReachCm](FHitResult& Hit, float Height)
		{
			const FVector From(Probe.Origin.X, Probe.Origin.Y, Probe.FeetZ + Height);
			return Probe.Trace(Hit, From, From + Probe.Forward * ReachCm) && FMath::Abs(Hit.ImpactNormal.Z) <= 0.5f;
		};
		if (!TraceWall(OutWall, KneeHeight))
		{
			return false;
		}
		const auto GoesOnAt = [&TraceWall, &OutWall](float Height)
		{
			FHitResult Hit;
			if (!TraceWall(Hit, Height) || Hit.Distance > OutWall.Distance + WallStepBackCm)
			{
				return false;
			}
			OutWall = Hit;
			return true;
		};
		float Low = KneeHeight;
		float High = KneeHeight + WallScanStepCm;
		// The second look is past a gap between two pieces.
		while (GoesOnAt(High) || GoesOnAt(High + WallScanStepCm * 0.5f))
		{
			Low = High;
			High += WallScanStepCm;
			if (High > TallestWall)
			{
				return false;
			}
		}
		while (High - Low > 1.f)
		{
			const float Middle = (Low + High) * 0.5f;
			(GoesOnAt(Middle) ? Low : High) = Middle;
		}
		const FVector Inside = OutWall.ImpactPoint + Probe.Forward * 5.f;
		return Probe.Trace(OutTop, FVector(Inside.X, Inside.Y, Probe.FeetZ + High + 10.f), FVector(Inside.X, Inside.Y, Probe.FeetZ + Low - 10.f))
			&& !OutTop.bStartPenetrating && !OutTop.GetComponent()->IsSimulatingPhysics();
	}

	/**
	 * How deep the obstacle is: traced from beyond the far side back to the wall, the first hit is the back face. Anything the trace
	 * does not resolve to this obstacle counts as very thick, so it is never vaulted. Also finds the vault landing behind it and the
	 * highest top the capsule has to clear (the near edge, or the back edge when the top rises).
	 */
	void MeasureDepth(const FProbeContext& Probe, const FHitResult& Wall, float TopZ, ARParkour::FObstacle& Obstacle, FVector& OutLanding, float& OutClearTopZ)
	{
		const FVector& Forward = Probe.Forward;
		const FVector Inside = Wall.ImpactPoint + Forward * 5.f;
		const float ProbeZ = TopZ - 5.f;
		Obstacle.Thickness = MaxThicknessProbe;
		OutLanding = FVector::ZeroVector;
		OutClearTopZ = TopZ;

		// Start just past this obstacle's own bounds, so another obstacle close behind it is not taken for part of it.
		const FBox Bounds = Wall.GetComponent()->Bounds.GetBox();
		float FarDistance = 0.f;
		for (int32 Corner = 0; Corner < 8; ++Corner)
		{
			const FVector P((Corner & 1) ? Bounds.Max.X : Bounds.Min.X, (Corner & 2) ? Bounds.Max.Y : Bounds.Min.Y, (Corner & 4) ? Bounds.Max.Z : Bounds.Min.Z);
			FarDistance = FMath::Max(FarDistance, FVector::DotProduct(P - Inside, Forward));
		}
		FarDistance += 5.f;

		const FVector Far = Inside + Forward * FarDistance;
		FHitResult Back;
		const bool bBackFace = FarDistance <= MaxThicknessProbe
			&& Probe.Trace(Back, FVector(Far.X, Far.Y, ProbeZ), FVector(Inside.X, Inside.Y, ProbeZ))
			&& !Back.bStartPenetrating && Back.GetComponent() == Wall.GetComponent()
			// A sloped top can intercept the trace before it reaches the back face.
			&& FMath::Abs(Back.ImpactNormal.Z) <= 0.5f && FVector::DotProduct(Back.ImpactNormal, Forward) > 0.f;
		if (!bBackFace)
		{
			return;
		}
		Obstacle.Thickness = FVector::DotProduct(Back.ImpactPoint - Wall.ImpactPoint, Forward);

		FHitResult EdgeTop;
		if (Probe.TraceDown(EdgeTop, Back.ImpactPoint - Forward * 5.f) && EdgeTop.GetComponent() == Wall.GetComponent())
		{
			OutClearTopZ = FMath::Max(TopZ, EdgeTop.ImpactPoint.Z);
		}

		// The vault landing: walkable floor where the capsule actually ends up, one radius behind the back face.
		const FVector Spot = Back.ImpactPoint + Forward * (Probe.Radius + 5.f);
		const auto TraceFloor = [&Probe, TopZ](FHitResult& Hit, const FVector& At)
		{
			return Probe.Trace(Hit, FVector(At.X, At.Y, TopZ + 20.f), FVector(At.X, At.Y, Probe.FeetZ - 100.f));
		};
		FHitResult Support;
		Obstacle.bLandingBehind = TraceFloor(Support, Spot) && Support.ImpactNormal.Z >= 0.7f;
		if (Obstacle.bLandingBehind)
		{
			// The capsule is wider than the point checked: floor a little to both sides and ahead, at about the same height, or it ends on an edge.
			const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward);
			const FVector Around[] = {Side * Probe.Radius * 0.7f, -Side * Probe.Radius * 0.7f, Forward * Probe.Radius * 0.7f};
			for (const FVector& Offset : Around)
			{
				FHitResult Foot;
				if (!TraceFloor(Foot, Spot + Offset) || Foot.ImpactNormal.Z < 0.7f
					|| FMath::Abs(Foot.ImpactPoint.Z - Support.ImpactPoint.Z) > 20.f)
				{
					Obstacle.bLandingBehind = false;
					break;
				}
			}
		}
		if (Obstacle.bLandingBehind)
		{
			OutLanding = FVector(Spot.X, Spot.Y, Probe.CenterZOn(Support));
		}
	}

	/** Where a mantle puts the capsule on the top; false when the top is too shallow, too narrow or has no support there. The top may be Wall's own only, or any pieces that meet at one height. */
	bool FindMantleTarget(const FProbeContext& Probe, const FHitResult& Wall, float TopZ, FVector& OutTarget, float& OutTopDepth, bool bAnyPieces = false)
	{
		const FVector& Forward = Probe.Forward;
		const float Radius = Probe.Radius;
		const auto IsTop = [&Wall, bAnyPieces](const FHitResult& Hit)
		{
			return (bAnyPieces || Hit.GetComponent() == Wall.GetComponent()) && Hit.ImpactNormal.Z >= 0.7f;
		};
		// How deep the top is, walked in 2.5 cm steps from the front edge until it ends (another component, a wall, or a step of more than 6 cm). Only as far
		// as the capsule needs: the centre goes Radius + 10 cm in, and the far edge should still be a radius away from it.
		const float FullInset = Radius + 10.f;
		float TopDepth = 0.f;
		float LastZ = TopZ;
		for (float Step = 2.5f; Step <= FullInset + Radius + MantleDepthScanExtraCm; Step += 2.5f)
		{
			FHitResult Sample;
			if (!Probe.TraceDown(Sample, Wall.ImpactPoint + Forward * Step) || !IsTop(Sample) || FMath::Abs(Sample.ImpactPoint.Z - LastZ) > 6.f)
			{
				break;
			}
			LastZ = Sample.ImpactPoint.Z;
			// The edge lies somewhere between this sample and the next: count half a step.
			TopDepth = Step + 1.25f;
		}
		// A top the capsule does not fit on hangs over the far edge (a foot in the air): stand in the middle of it, or do not climb at all.
		if (TopDepth < ARParkour::MantleMinTopDepthRadii * Radius)
		{
			return false;
		}
		const float Inset = TopDepth >= FullInset + Radius ? FullInset : TopDepth * 0.5f;

		// The capsule centre must stand on this obstacle: a narrow pillar or the far side of a slope has no support here.
		const FVector Spot = Wall.ImpactPoint + Forward * Inset;
		FHitResult Support;
		if (!Probe.TraceDown(Support, Spot) || !IsTop(Support)
			|| Support.ImpactPoint.Z - Probe.FeetZ > ARMoveNeeds::Climb.MaxHeight + 50.f)
		{
			return false;
		}
		// And as wide as the capsule needs: top to both sides of the spot (a narrow beam or a corner has the capsule hanging over its side).
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward);
		for (const float Sign : {-1.f, 1.f})
		{
			FHitResult Beside;
			if (!Probe.TraceDown(Beside, Spot + Side * (Sign * Radius * ARParkour::MantleSideSupportRadii)) || !IsTop(Beside)
				|| FMath::Abs(Beside.ImpactPoint.Z - Support.ImpactPoint.Z) > 6.f)
			{
				return false;
			}
		}
		OutTarget = FVector(Spot.X, Spot.Y, Probe.CenterZOn(Support));
		OutTopDepth = TopDepth;
		return true;
	}

	/** The ledge in front of the probe, whatever its height: a flat wall, an edge under both hands, room for the legs and to stand on top. */
	bool MeasureHangLedge(const FProbeContext& Ctx, float ReachCm, FARHangLedge& Out)
	{
		FHitResult Wall;
		FHitResult Top;
		if (!FindWallAndTop(Ctx, ReachCm, Wall, Top))
		{
			return false;
		}
		const double TopZ = Top.ImpactPoint.Z;

		const auto TraceFace = [&Ctx, ReachCm](FHitResult& Hit, double Z)
		{
			const FVector From(Ctx.Origin.X, Ctx.Origin.Y, Z);
			return Ctx.Trace(Hit, From, From + Ctx.Forward * ReachCm) && FMath::Abs(Hit.ImpactNormal.Z) <= 0.1f;
		};
		FHitResult HandFace;
		FHitResult ToeFace;
		if (!TraceFace(HandFace, TopZ - 10.0) || !TraceFace(ToeFace, TopZ - ARLedgeHang::BraceBelowLedge)
			|| FMath::Abs(HandFace.Distance - ToeFace.Distance) > 10.f)
		{
			return false;
		}

		const FVector Edge(HandFace.ImpactPoint.X, HandFace.ImpactPoint.Y, TopZ);
		const FVector Inward = (-HandFace.ImpactNormal).GetSafeNormal2D();
		for (const double Offset : {-ARLedgeHang::HandReach, ARLedgeHang::HandReach})
		{
			FHitResult Hold;
			if (!Ctx.TraceDown(Hold, Edge + ARLedgeHang::Rightward(Inward) * Offset + Inward * 5.0)
				|| FMath::Abs(Hold.ImpactPoint.Z - TopZ) > ARLedgeHang::MaxLedgeStep)
			{
				return false;
			}
		}

		const FVector Stand = Edge + Inward * ARLedgeHang::StandInside;
		FVector MantleTarget;
		float TopDepth;
		FHitResult Support;
		// The mantle's checks (depth, width), but not its spot: that is deeper than the climb clip goes.
		if (!FindMantleTarget(Ctx, Wall, TopZ, MantleTarget, TopDepth, true) || !Ctx.TraceDown(Support, Stand))
		{
			return false;
		}

		// A wall that leans away comes closer towards the feet.
		const double Lean = FMath::Max(HandFace.Distance - ToeFace.Distance, 0.f) / (ARLedgeHang::BraceBelowLedge - 10.0);
		FVector HangCenter = Edge - Inward * (Ctx.Radius + 2.0 + Lean * ARLedgeHang::ToesBelowLedge);
		HangCenter.Z = ARLedgeHang::HangFeet(Edge, Inward).Z + Ctx.HalfHeight;
		if (!Ctx.PathClear(HangCenter, HangCenter - FVector(0.0, 0.0, ARLedgeHang::LegRoom)))
		{
			return false;
		}

		Out.Edge = Edge;
		Out.Inward = Inward;
		Out.HangCenter = HangCenter;
		Out.StandCenter = FVector(Stand.X, Stand.Y, Ctx.CenterZOn(Support));
		Out.bStandable = true;
		Out.Component = Wall.GetComponent();
		return true;
	}

	/** The lowest tagged hold in front of the probe with its top between LowZ and HighZ: an edge under both hands and room for the body. */
	bool MeasureHold(const FProbeContext& Ctx, float ReachCm, double LowZ, double HighZ, FARHangLedge& Out)
	{
		const FVector Extent(ReachCm * 0.5, ARLedgeHang::HandReach, (HighZ - LowZ) * 0.5);
		const FVector Center = FVector(Ctx.Origin.X, Ctx.Origin.Y, (LowZ + HighZ) * 0.5) + Ctx.Forward * Extent.X;
		TArray<FOverlapResult> Overlaps;
		Ctx.World.OverlapMultiByChannel(Overlaps, Center, Ctx.Forward.ToOrientationQuat(), ECC_Visibility, FCollisionShape::MakeBox(Extent), Ctx.Params);
		const auto TopOf = [](const FOverlapResult& Overlap) { return Overlap.GetComponent()->Bounds.GetBox().Max.Z; };
		Overlaps.RemoveAll([](const FOverlapResult& Overlap) { return !Overlap.GetComponent() || !Overlap.GetComponent()->ComponentHasTag(ARLedgeHang::HoldTag); });
		// A body in its jump has one in range that is too high for it, above the one it is after.
		Algo::SortBy(Overlaps, TopOf);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			const UPrimitiveComponent* Hold = Overlap.GetComponent();
			const double TopZ = TopOf(Overlap);
			const FVector From(Ctx.Origin.X, Ctx.Origin.Y, TopZ - 2.0);
			FHitResult Face;
			if (TopZ < LowZ || TopZ > HighZ || !Ctx.Trace(Face, From, From + Ctx.Forward * ReachCm) || Face.GetComponent() != Hold || FMath::Abs(Face.ImpactNormal.Z) > 0.1f)
			{
				continue;
			}
			const FVector Edge(Face.ImpactPoint.X, Face.ImpactPoint.Y, TopZ);
			const FVector Inward = (-Face.ImpactNormal).GetSafeNormal2D();
			const auto HasHandHold = [&](double Aside)
			{
				const FVector At = Edge + ARLedgeHang::Rightward(Inward) * Aside + Inward * 3.0;
				FHitResult Hit;
				return Ctx.Trace(Hit, At + FVector(0.0, 0.0, 15.0), At - FVector(0.0, 0.0, ARLedgeHang::MaxLedgeStep)) && !Hit.bStartPenetrating;
			};
			FVector HangCenter = Edge - Inward * (Ctx.Radius + 2.f);
			HangCenter.Z = ARLedgeHang::HangFeet(Edge, Inward).Z + Ctx.HalfHeight;
			if (HasHandHold(-ARLedgeHang::HandReach) && HasHandHold(ARLedgeHang::HandReach) && Ctx.PathClear(HangCenter, HangCenter - FVector(0.0, 0.0, ARLedgeHang::LegRoom)))
			{
				Out = FARHangLedge();
				Out.Edge = Edge;
				Out.Inward = Inward;
				Out.HangCenter = HangCenter;
				Out.Component = Face.GetComponent();
				return true;
			}
		}
		return false;
	}

	/** The ledge at about Edge, facing Inward, for a body that comes from From; false where it is more than MaxRise higher or lower. Moves Probe there. */
	bool MeasureNextLedge(FProbeContext& Probe, const FARHangLedge& From, const FVector& Edge, const FVector& Inward, FARHangLedge& Out, double MaxRise = ARLedgeHang::MaxLedgeStep)
	{
		const FVector Feet = ARLedgeHang::HangFeet(Edge, Inward);
		Probe.Origin = Feet + FVector(0.0, 0.0, Probe.HalfHeight);
		Probe.Forward = Inward;
		Probe.FeetZ = Feet.Z;
		const float ReachCm = ARLedgeHang::WallDistance + NextWallSearchCm;
		return (MeasureHangLedge(Probe, ReachCm, Out) && FMath::Abs(Out.Edge.Z - From.Edge.Z) <= MaxRise)
			|| MeasureHold(Probe, ReachCm, From.Edge.Z - MaxRise, From.Edge.Z + MaxRise, Out);
	}
}

bool ARParkourProbe::Probe(const ACharacter& Character, float BaseReachCm, float LookAheadSeconds, FARParkourProbeResult& Out)
{
	const UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
	UWorld* World = Character.GetWorld();
	if (!Movement || !World || !Movement->IsMovingOnGround())
	{
		return false;
	}
	const FProbeContext Ctx(Character, *World);
	FHitResult Wall;
	FHitResult Top;
	const float ReachCm = BaseReachCm + Character.GetVelocity().Size2D() * LookAheadSeconds;
	if (!FindWallAndTop(Ctx, ReachCm, Wall, Top))
	{
		return false;
	}
	const float TopZ = Top.ImpactPoint.Z;

	ARParkour::FObstacle Obstacle;
	Obstacle.Height = TopZ - Ctx.FeetZ;
	Obstacle.SurfaceSlopeDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Top.ImpactNormal.Z, -1.f, 1.f)));
	FHitResult Ceiling;
	const FVector TopPoint = Top.ImpactPoint + FVector(0.f, 0.f, 2.f);
	Obstacle.ClearanceAbove = Ctx.Trace(Ceiling, TopPoint, TopPoint + FVector(0.f, 0.f, ClearanceProbeLength)) ? Ceiling.Distance : ClearanceProbeLength;
	FVector Landing;
	float ClearTopZ;
	MeasureDepth(Ctx, Wall, TopZ, Obstacle, Landing, ClearTopZ);

	const ARParkour::EMove Move = ARParkour::Classify(Obstacle);
	UE_LOG(LogAR, Verbose, TEXT("[Parkour] %s: height %.0f thickness %.0f clearance %.0f slope %.0f landing %d -> %d"),
		*GetNameSafe(&Character), Obstacle.Height, Obstacle.Thickness, Obstacle.ClearanceAbove, Obstacle.SurfaceSlopeDegrees,
		Obstacle.bLandingBehind ? 1 : 0, (int32)Move);

	FVector Target;
	float ApexZ;
	float TopDepth = 0.f;
	if (Move == ARParkour::EMove::Vault)
	{
		Target = Landing;
		ApexZ = ClearTopZ + Ctx.HalfHeight + 5.f;
	}
	else if (Move == ARParkour::EMove::Mantle && FindMantleTarget(Ctx, Wall, TopZ, Target, TopDepth))
	{
		// A top that falls away from the player is crossed at the near edge's height, not the destination's.
		ApexZ = FMath::Max(Target.Z, TopZ + Ctx.HalfHeight + 5.f);
	}
	else
	{
		return false;
	}
	if (!Ctx.Fits(Target))
	{
		return false;
	}

	Out.Move = Move;
	Out.Target = Target;
	Out.ApexZ = ApexZ;
	Out.Height = Obstacle.Height;
	Out.HalfHeight = Ctx.HalfHeight;
	Out.Obstacle = Wall.GetActor();
	Out.FrontEdgePoint = FVector(Wall.ImpactPoint.X, Wall.ImpactPoint.Y, TopZ);
	Out.Inward = Ctx.Forward;
	Out.ObstacleComponent = Wall.GetComponent();
	Out.Facing = FRotator(0.f, (-Wall.ImpactNormal).Rotation().Yaw, 0.f);
	Out.WallDistance = static_cast<float>(FVector::DotProduct(Wall.ImpactPoint - Ctx.Origin, Ctx.Forward));
	Out.TopDepth = TopDepth;
	return true;
}

bool ARParkourProbe::FindHangLedge(const ACharacter& Character, float ReachCm, FARHangLedge& Out)
{
	UWorld* World = Character.GetWorld();
	if (!World)
	{
		return false;
	}
	const FProbeContext Ctx(Character, *World);
	const bool bTop = MeasureHangLedge(Ctx, ReachCm, Out) && ARLedgeHang::CanGrab(Out.Edge.Z - Ctx.FeetZ) && ClimbPathClear(Character, Out);
	return (bTop || MeasureHold(Ctx, ReachCm, Ctx.FeetZ + ARMoveNeeds::Hang.MinHeight, Ctx.FeetZ + ARMoveNeeds::Hang.MaxHeight, Out))
		&& Ctx.PathClear(Ctx.Origin, Out.HangCenter);
}

namespace
{
	/** The wall under Ledge at Z, seen from where a run up it takes off. */
	bool IsWallFlatAt(const FProbeContext& Ctx, const FARHangLedge& Ledge, double Z)
	{
		FVector From = Ledge.Edge - Ledge.Inward * ARLedgeHang::WallRunTakeoffDistance;
		From.Z = Z;
		FHitResult Face;
		return Ctx.Trace(Face, From, From + Ledge.Inward * (ARLedgeHang::WallRunTakeoffDistance + 10.0)) && FMath::Abs(Face.ImpactNormal.Z) <= 0.1f
			&& Face.Distance >= ARLedgeHang::WallRunTakeoffDistance - 10.0;
	}

	/** The ledge that only feet on the wall get a body from the floor at FloorZ up to; a hold lower than that is caught from a plain jump. */
	bool MeasureHighLedge(FProbeContext Ctx, double FloorZ, float ReachCm, FARHangLedge& Out)
	{
		// Measured from higher up: from the floor the probe does not see a top this high.
		Ctx.FeetZ = FloorZ + ARMoveNeeds::WallRun.MaxHeight - ARMoveNeeds::Hang.MaxHeight;
		return (MeasureHangLedge(Ctx, ReachCm, Out) && Out.Edge.Z - FloorZ <= ARMoveNeeds::WallRun.MaxHeight)
			|| MeasureHold(Ctx, ReachCm, FloorZ + ARMoveNeeds::Hang.MaxHeight, FloorZ + ARMoveNeeds::WallRun.MaxHeight, Out);
	}

	/** Flat where the feet step, with floor for the run-up and nothing in the way up to the hang. */
	bool WallRunClear(const FProbeContext& Ctx, const ACharacter& Character, double FloorZ, const FARHangLedge& Ledge)
	{
		for (const double Height : ARLedgeHang::WallRunSteps)
		{
			if (!IsWallFlatAt(Ctx, Ledge, FloorZ + Height))
			{
				return false;
			}
		}
		FVector Takeoff = Ledge.Edge - Ledge.Inward * ARLedgeHang::WallRunTakeoffDistance;
		Takeoff.Z = Ctx.Origin.Z;
		for (const double Fraction : {0.5, 1.0})
		{
			FHitResult Support;
			if (!ARParkourProbe::FloorUnder(Character, Ctx.HalfHeight, FMath::Lerp(Ctx.Origin, Takeoff, Fraction), Support))
			{
				return false;
			}
		}
		const FVector AtWall(Ledge.HangCenter.X, Ledge.HangCenter.Y, Ctx.Origin.Z);
		return Ctx.PathClear(Ctx.Origin, AtWall) && Ctx.PathClear(AtWall, Ledge.HangCenter);
	}

	/** How high (cm) the hands get at a wall they miss, and the highest ledge the same move would hold. */
	struct FMissHeights
	{
		double Hands;
		double HighestLedge;
	};
	constexpr FMissHeights WallRunMissHeights{ARLedgeHang::MissedLedgeHeight, ARMoveNeeds::WallRun.MaxHeight};
	constexpr FMissHeights ReachMissHeights{ARLedgeHang::MissedReachHeight, ARMoveNeeds::Hang.MaxHeight};

	/** A wall ahead without a hold that goes on above the highest ledge a body from the floor at FloorZ gets to, and that Push goes into. Ledge is where its hands miss. */
	bool MeasureMiss(const FProbeContext& Ctx, const FVector& Push, double Reach, double FloorZ, const FMissHeights& Heights, FARHangLedge& Ledge)
	{
		const FVector Low(Ctx.Origin.X, Ctx.Origin.Y, FloorZ + ARLedgeHang::WallRunSteps[0]);
		FHitResult Wall;
		if (!Ctx.Trace(Wall, Low, Low + Ctx.Forward * Reach))
		{
			return false;
		}
		Ledge = FARHangLedge();
		Ledge.Inward = (-Wall.ImpactNormal).GetSafeNormal2D();
		Ledge.Edge = FVector(Wall.ImpactPoint.X, Wall.ImpactPoint.Y, FloorZ + Heights.Hands);
		Ledge.HangCenter = Ledge.Edge - Ledge.Inward * (Ctx.Radius + 2.0);
		Ledge.HangCenter.Z = ARLedgeHang::HangFeet(Ledge.Edge, Ledge.Inward).Z + Ctx.HalfHeight;
		Ledge.Component = Wall.GetComponent();
		FARHangLedge Hold;
		// A top or a window up there is a ledge that something keeps the hands from: no wall to slip off.
		return ARLedgeHang::PushesIn(Push, Ledge.Inward)
			&& IsWallFlatAt(Ctx, Ledge, FloorZ + Heights.Hands - ARLedgeHang::BraceBelowLedge) && IsWallFlatAt(Ctx, Ledge, FloorZ + Heights.Hands)
			&& IsWallFlatAt(Ctx, Ledge, FloorZ + Heights.HighestLedge + 1.0)
			&& !MeasureHold(Ctx, Reach, FloorZ + ARMoveNeeds::Hang.MinHeight, FloorZ + Heights.HighestLedge, Hold);
	}

	bool MovesToKick(const ACharacter& Character)
	{
		return Character.GetCharacterMovement()->IsFalling() && Character.GetVelocity().Size2D() >= ARMoveNeeds::WallRun.MinSpeed;
	}

	double WallKickReach(const ACharacter& Character)
	{
		return (ARWallKick::ContactDistance + Character.GetVelocity().Size2D() * ARWallKick::LeadSeconds) / ARLedgeHang::WallRunFacing;
	}

	/** The body flies at the wall under Ledge, which is flat where its foot steps, and nothing is in the way up. FeetZ is where its feet are now. */
	bool WallKickClear(const FProbeContext& Ctx, const ACharacter& Character, double FeetZ, const FARHangLedge& Ledge)
	{
		const double Distance = FVector::DotProduct(Ledge.Edge - Ctx.Origin, Ledge.Inward);
		const FVector From(Ctx.Origin.X, Ctx.Origin.Y, FeetZ + ARWallKick::StepHeight(Ledge.Edge.Z, FeetZ));
		FHitResult Step;
		return FVector::DotProduct(Character.GetVelocity().GetSafeNormal2D(), Ledge.Inward) >= ARLedgeHang::WallRunFacing
			&& Ctx.Trace(Step, From, From + Ledge.Inward * (Distance + 10.0)) && FMath::Abs(Step.ImpactNormal.Z) <= 0.1f && Step.Distance >= Distance - 10.0
			&& Ctx.PathClear(Ctx.Origin, Ledge.HangCenter);
	}
}

bool ARParkourProbe::FindWallRunLedge(const ACharacter& Character, FARHangLedge& Out)
{
	UWorld* World = Character.GetWorld();
	if (!World || !Character.GetCharacterMovement()->IsMovingOnGround() || Character.GetVelocity().Size2D() < ARMoveNeeds::WallRun.MinSpeed)
	{
		return false;
	}
	const FProbeContext Ctx(Character, *World);
	return MeasureHighLedge(Ctx, Ctx.FeetZ, ARMoveNeeds::WallRun.MaxDistance / ARLedgeHang::WallRunFacing, Out)
		&& ARLedgeHang::CanWallRun(Out.Edge.Z - Ctx.FeetZ, FVector::DotProduct(Out.Edge - Ctx.Origin, Out.Inward), Character.GetVelocity(), Out.Inward)
		&& WallRunClear(Ctx, Character, Ctx.FeetZ, Out) && (!Out.bStandable || ClimbPathClear(Character, Out));
}

bool ARParkourProbe::FindWallRunMiss(const ACharacter& Character, double RunUp, FARHangLedge& Out)
{
	UWorld* World = Character.GetWorld();
	const FVector Velocity = Character.GetVelocity();
	if (!World || !Character.GetCharacterMovement()->IsMovingOnGround() || Velocity.Size2D() < ARMoveNeeds::WallRun.MinSpeed)
	{
		return false;
	}
	const FProbeContext Ctx(Character, *World);
	const double Farthest = ARMoveNeeds::WallRun.MaxDistance + RunUp;
	if (!MeasureMiss(Ctx, Character.GetCharacterMovement()->GetCurrentAcceleration(), Farthest / ARLedgeHang::WallRunFacing, Ctx.FeetZ, WallRunMissHeights, Out))
	{
		return false;
	}
	const double Distance = FVector::DotProduct(Out.Edge - Ctx.Origin, Out.Inward);
	return Distance <= Farthest && ARLedgeHang::CanWallRun(ARLedgeHang::MissedLedgeHeight, FMath::Min(Distance, ARMoveNeeds::WallRun.MaxDistance), Velocity, Out.Inward)
		&& WallRunClear(Ctx, Character, Ctx.FeetZ, Out);
}

bool ARParkourProbe::FindReachMiss(const ACharacter& Character, double ReachCm, FARHangLedge& Out)
{
	UWorld* World = Character.GetWorld();
	if (!World || !Character.GetCharacterMovement()->IsMovingOnGround() || Character.GetVelocity().Size2D() >= ARMoveNeeds::WallRun.MinSpeed)
	{
		return false;
	}
	const FProbeContext Ctx(Character, *World);
	// As at a ledge it holds, a body that stands in front of the wall needs no key.
	const FVector Held = Character.GetCharacterMovement()->GetCurrentAcceleration();
	if (!MeasureMiss(Ctx, Held.IsNearlyZero() ? Ctx.Forward : Held, ReachCm, Ctx.FeetZ, ReachMissHeights, Out))
	{
		return false;
	}
	Out.Edge -= Out.Inward * ARLedgeHang::MissedReachOut;
	Out.HangCenter -= Out.Inward * ARLedgeHang::MissedReachOut;
	return Ctx.PathClear(Ctx.Origin, Out.HangCenter);
}

bool ARParkourProbe::FindWallKickLedge(const ACharacter& Character, double FloorZ, FARHangLedge& Out)
{
	UWorld* World = Character.GetWorld();
	if (!World || !MovesToKick(Character))
	{
		return false;
	}
	const FProbeContext Ctx(Character, *World);
	// The same ledges count as for the run up the wall, wherever the body is in its jump.
	return MeasureHighLedge(Ctx, FloorZ, WallKickReach(Character), Out) && ARWallKick::IsKickHeight(Out.Edge.Z - FloorZ)
		&& WallKickClear(Ctx, Character, Ctx.FeetZ, Out) && (!Out.bStandable || ClimbPathClear(Character, Out));
}

bool ARParkourProbe::FindWallKickMiss(const ACharacter& Character, double FloorZ, FARHangLedge& Out)
{
	UWorld* World = Character.GetWorld();
	if (!World || !MovesToKick(Character))
	{
		return false;
	}
	const FProbeContext Ctx(Character, *World);
	return MeasureMiss(Ctx, Character.GetCharacterMovement()->GetCurrentAcceleration(), WallKickReach(Character), FloorZ, WallRunMissHeights, Out) && WallKickClear(Ctx, Character, Ctx.FeetZ, Out);
}

bool ARParkourProbe::FindHangLedgeBeside(const ACharacter& Character, const FARHangLedge& From, int32 Side, double Step, FARHangLedge& Out)
{
	UWorld* World = Character.GetWorld();
	if (!World)
	{
		return false;
	}
	FProbeContext Ctx(Character, *World);
	return MeasureNextLedge(Ctx, From, From.Edge + ARLedgeHang::Rightward(From.Inward) * (Side * Step), From.Inward, Out)
		&& FVector::DotProduct(Out.Inward, From.Inward) >= ARLedgeHang::MinWallAlignment && Ctx.PathClear(From.HangCenter, Out.HangCenter);
}

bool ARParkourProbe::FindHangLedgeAround(const ACharacter& Character, const FARHangLedge& From, int32 Side, FARHangLedge& Out)
{
	UWorld* World = Character.GetWorld();
	if (!World)
	{
		return false;
	}
	FProbeContext Ctx(Character, *World);
	const FVector Along = ARLedgeHang::Rightward(From.Inward) * Side;
	const FVector Hands = From.Edge - FVector(0.0, 0.0, 10.0);
	const FVector Body = Hands - From.Inward * ARLedgeHang::WallDistance;
	const FVector Behind = Hands + From.Inward * 10.0;

	// A wall across the way, or else the end of this one, looked back at from beyond it. Nearest first: that look may start in another wall.
	FHitResult Face;
	bool bInside = false;
	bool bOutside = false;
	for (int32 Steps = 1; Steps <= CornerLookAheadSteps && !bInside && !bOutside; ++Steps)
	{
		const double Ahead = Steps * ARLedgeHang::LongestStep;
		bInside = Ctx.Trace(Face, Body, Body + Along * (ARLedgeHang::ToInsideCorner + Ahead));
		bOutside = !bInside && Ctx.Trace(Face, Behind + Along * (ARLedgeHang::ToOutsideCorner + Ahead), Behind) && !Face.bStartPenetrating;
	}
	if ((!bInside && !bOutside) || FVector::DotProduct(Face.ImpactNormal, bInside ? -Along : Along) < ARLedgeHang::MinWallAlignment)
	{
		return false;
	}

	const FVector Corner = From.Edge + Along * FVector::DotProduct(Face.ImpactPoint - From.Edge, Along);
	const FVector Edge = Corner + From.Inward * (bInside ? -ARLedgeHang::PastInsideCorner : ARLedgeHang::PastOutsideCorner);
	if (!MeasureNextLedge(Ctx, From, Edge, (-Face.ImpactNormal).GetSafeNormal2D(), Out))
	{
		return false;
	}
	// Around the corner, not through it.
	const FVector Turn = From.HangCenter + Along * FVector::DotProduct(Out.HangCenter - From.HangCenter, Along);
	return Ctx.PathClear(From.HangCenter, Turn) && Ctx.PathClear(Turn, Out.HangCenter);
}

bool ARParkourProbe::FindLeapLedge(const ACharacter& Character, const FARHangLedge& From, ARLedgeHang::EWay Way, FARHangLedge& Out)
{
	using namespace ARLedgeHang;
	UWorld* World = Character.GetWorld();
	if (!World)
	{
		return false;
	}
	FProbeContext Ctx(Character, *World);
	const float ReachCm = WallDistance + NextWallSearchCm;
	const FVector Inward = Way == EWay::Back ? -From.Inward : From.Inward;
	bool bFound = false;
	if (Way == EWay::Down)
	{
		Ctx.Forward = From.Inward;
		bFound = MeasureHold(Ctx, ReachCm, From.Edge.Z - LeapDown.Farthest, From.Edge.Z - LeapDown.Nearest, Out);
	}
	else if (Way == EWay::Up)
	{
		Ctx.Forward = From.Inward;
		const double Rise = MeasureHangLedge(Ctx, ReachCm, Out) ? Out.Edge.Z - From.Edge.Z : 0.0;
		bFound = (Rise >= LeapUp.Nearest && Rise <= LeapUp.Farthest) || MeasureHold(Ctx, ReachCm, From.Edge.Z + LeapUp.Nearest, From.Edge.Z + LeapUp.Farthest, Out);
	}
	else
	{
		// Nearest to the clip's own distance first.
		const FVector Along = Way == EWay::Back ? -From.Inward : Rightward(From.Inward) * (Way == EWay::Right ? 1.0 : -1.0);
		const FLeap& Reach = Way == EWay::Back ? LeapBack : LeapAside;
		for (double Off = 0.0; !bFound && Off <= Reach.Clip - Reach.Nearest; Off = Off > 0.0 ? -Off : -Off + LeapSearchStepCm)
		{
			const double Distance = Reach.Clip + Off;
			bFound = Distance <= Reach.Farthest && MeasureNextLedge(Ctx, From, From.Edge + Along * Distance, Inward, Out, MaxLeapRise);
		}
		if (bFound && Way == EWay::Back)
		{
			// Looked for from where the body would hang: the wall itself may be a little nearer or farther.
			const double Between = FVector::DotProduct(Out.Edge - From.Edge, Along);
			bFound = Between >= LeapBack.Nearest - 1.0 && Between <= LeapBack.Farthest + 1.0;
		}
	}
	return bFound && FVector::DotProduct(Out.Inward, Inward) >= MinWallAlignment && Ctx.PathClear(From.HangCenter, Out.HangCenter);
}

bool ARParkourProbe::FindHangLedgeBelow(const ACharacter& Character, float ReachCm, FARHangLedge& Out)
{
	UWorld* World = Character.GetWorld();
	if (!World || !Character.GetCharacterMovement()->IsMovingOnGround())
	{
		return false;
	}
	FProbeContext Ctx(Character, *World);
	// Looked back at from beyond the edge, just under the floor; where the floor goes on, that starts inside it. A body can stand with its middle past the edge.
	const FVector Under(Ctx.Origin.X, Ctx.Origin.Y, Ctx.FeetZ - 10.0);
	FHitResult Face;
	if (!Ctx.Trace(Face, Under + Ctx.Forward * ReachCm, Under - Ctx.Forward * Character.GetCapsuleComponent()->GetScaledCapsuleRadius()) || Face.bStartPenetrating
		|| FMath::Abs(Face.ImpactNormal.Z) > 0.1f || FVector::DotProduct(Face.ImpactNormal, Ctx.Forward) < ARLedgeHang::DropFacing)
	{
		return false;
	}
	FARHangLedge Floor;
	Floor.Edge = FVector(Face.ImpactPoint.X, Face.ImpactPoint.Y, Ctx.FeetZ);
	return MeasureNextLedge(Ctx, Floor, Floor.Edge, (-Face.ImpactNormal).GetSafeNormal2D(), Out) && ClimbPathClear(Character, Out);
}

TArray<FARHangLedge> ARParkourProbe::FindClimbHolds(const ACharacter& Character, const FVector& Around, const FVector& Inward, const FVector& Extent)
{
	TArray<FARHangLedge> Found;
	UWorld* World = Character.GetWorld();
	if (!World)
	{
		return Found;
	}
	const FProbeContext Ctx(Character, *World);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByChannel(Overlaps, Around, Inward.ToOrientationQuat(), ECC_Visibility, FCollisionShape::MakeBox(Extent), Ctx.Params);
	for (const FOverlapResult& Overlap : Overlaps)
	{
		UPrimitiveComponent* Hold = Overlap.GetComponent();
		if (!Hold || !Hold->ComponentHasTag(ARHoldWall::HoldTag))
		{
			continue;
		}
		const FBox Bounds = Hold->Bounds.GetBox();
		const FVector Inside(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z - 2.0);
		FHitResult Face;
		if (!Ctx.Trace(Face, Inside - Inward * (Ctx.Radius + ARHoldWall::HoldDepth), Inside) || Face.GetComponent() != Hold || FMath::Abs(Face.ImpactNormal.Z) > 0.1f
			|| FVector::DotProduct(Face.ImpactNormal, -Inward) < ARLedgeHang::MinWallAlignment)
		{
			continue;
		}
		FARHangLedge& Ledge = Found.AddDefaulted_GetRef();
		Ledge.Inward = (-Face.ImpactNormal).GetSafeNormal2D();
		const FVector Top(Inside.X, Inside.Y, Bounds.Max.Z);
		Ledge.Edge = Top + Ledge.Inward * FVector::DotProduct(Face.ImpactPoint - Top, Ledge.Inward);
		Ledge.HangCenter = Ledge.Edge - Ledge.Inward * FMath::Max(ARHoldWall::HoldDistance, Ctx.Radius + 2.0 - ARHoldWall::HoldDepth);
		Ledge.HangCenter.Z = ARHoldWall::HangFeet(Ledge.Edge, Ledge.Inward).Z + Ctx.HalfHeight;
		Ledge.Component = Hold;
	}
	return Found;
}

bool ARParkourProbe::FindTopOfHold(const ACharacter& Character, FARHangLedge& Hold)
{
	UWorld* World = Character.GetWorld();
	if (!World)
	{
		return false;
	}
	const FProbeContext Ctx(Character, *World);
	const FVector Spot = Hold.Edge + Hold.Inward * ARHoldWall::StandInside;
	FHitResult Top;
	Hold.bStandable = Ctx.Trace(Top, Spot + FVector::UpVector * 50.0, Spot - FVector::UpVector * 10.0) && !Top.bStartPenetrating
		&& FMath::Abs(Top.ImpactPoint.Z - Hold.Edge.Z) <= ARLedgeHang::MaxLedgeStep;
	Hold.StandCenter = FVector(Spot.X, Spot.Y, Hold.bStandable ? Ctx.CenterZOn(Top) : Hold.Edge.Z);
	return ClimbPathClear(Character, Hold);
}

bool ARParkourProbe::BodyPathClear(const ACharacter& Character, const FVector& Center)
{
	return BodyPathClear(Character, {Center});
}

bool ARParkourProbe::BodyPathClear(const ACharacter& Character, std::initializer_list<FVector> Centers)
{
	UWorld* World = Character.GetWorld();
	if (!World)
	{
		return false;
	}
	const FProbeContext Ctx(Character, *World);
	FVector From = Character.GetActorLocation();
	for (const FVector& Center : Centers)
	{
		if (!Ctx.PathClear(From, Center))
		{
			return false;
		}
		From = Center;
	}
	return true;
}

TArray<FARSwingBar> ARParkourProbe::FindSwingBars(const ACharacter& Character, const FVector& Around, const FVector& Forward, const FVector& Extent)
{
	TArray<FARSwingBar> Found;
	UWorld* World = Character.GetWorld();
	if (!World)
	{
		return Found;
	}
	constexpr double LevelAxisZ = 0.1;
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Around, Forward.ToOrientationQuat(), FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects),
		FCollisionShape::MakeBox(Extent), FCollisionQueryParams(SCENE_QUERY_STAT(ARSwingBars), false, &Character));
	for (const FOverlapResult& Overlap : Overlaps)
	{
		UPrimitiveComponent* Component = Overlap.GetComponent();
		if (!Component || !Component->ComponentHasTag(ARBarSwing::BarTag))
		{
			continue;
		}
		const FTransform& Place = Component->GetComponentTransform();
		const FBoxSphereBounds Local = Component->CalcBounds(FTransform::Identity);
		const FVector Half = Local.BoxExtent * Place.GetScale3D().GetAbs();
		const EAxis::Type Longest = Half.X >= FMath::Max(Half.Y, Half.Z) ? EAxis::X : Half.Y >= Half.Z ? EAxis::Y : EAxis::Z;
		const FVector Along = Place.GetUnitAxis(Longest);
		const double Room = Half.GetMax() - ARBarSwing::HandsAside;
		const FVector Across = FVector::CrossProduct(Along, FVector::UpVector).GetSafeNormal();
		const double Facing = FVector::DotProduct(Across, Forward);
		if (Room < 0.0 || FMath::Abs(Along.Z) > LevelAxisZ || FMath::Abs(Facing) < ARBarSwing::FacingBar)
		{
			continue;
		}
		const FVector Center = Place.TransformPosition(Local.Origin);
		Found.Add({Center + Along * FMath::Clamp(FVector::DotProduct(Character.GetActorLocation() - Center, Along), -Room, Room), Across * FMath::Sign(Facing), Component});
	}
	return Found;
}

bool ARParkourProbe::ClimbPathClear(const ACharacter& Character, const FARHangLedge& Ledge)
{
	UWorld* World = Character.GetWorld();
	if (!World)
	{
		return false;
	}
	if (!Ledge.bStandable)
	{
		return false;
	}
	const FProbeContext Ctx(Character, *World);
	const FVector Above(Ledge.HangCenter.X, Ledge.HangCenter.Y, Ledge.StandCenter.Z);
	return Ctx.PathClear(Ledge.HangCenter, Above) && Ctx.PathClear(Above, Ledge.StandCenter) && Ctx.Fits(Ledge.StandCenter);
}

bool ARParkourProbe::CapsuleBlockedAt(const ACharacter& Character, const FVector& Location, float Inset)
{
	UWorld* World = Character.GetWorld();
	if (!World)
	{
		return false;
	}
	const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARParkourSafe), false, &Character);
	return World->OverlapBlockingTestByChannel(Location, FQuat::Identity, ECC_Pawn,
		FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius() - Inset, Capsule->GetScaledCapsuleHalfHeight() - Inset), Params);
}

bool ARParkourProbe::ExitPathClear(const ACharacter& Character, const FVector& Start, const FVector& Forward, float DistanceCm)
{
	const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float StepHeight = Character.GetCharacterMovement()->MaxStepHeight;
	const FVector Way = Forward.GetSafeNormal2D() * (DistanceCm + Radius);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARParkourExit), false, &Character);
	// The bottom of the swept capsule is a step above the feet: the floor and what the capsule walks over are not walls.
	const FVector Lift(0.f, 0.f, StepHeight * 0.5f);
	if (Character.GetWorld()->SweepTestByChannel(Start + Lift, Start + Way + Lift, FQuat::Identity, ECC_Pawn,
		FCollisionShape::MakeCapsule(Radius, HalfHeight - StepHeight * 0.5f), Params))
	{
		return false;
	}
	for (const float Fraction : { 0.5f, 1.f })
	{
		const FVector Point = Start + Way * Fraction;
		FHitResult Floor;
		if (!Character.GetWorld()->LineTraceSingleByChannel(Floor, Point, Point - FVector(0.f, 0.f, HalfHeight + StepHeight), ECC_Visibility, Params))
		{
			return false;
		}
	}
	return true;
}

bool ARParkourProbe::FindWallAhead(const ACharacter& Character, float ReachCm, float& OutDistance, float& OutHeight)
{
	const FProbeContext Context(Character, *Character.GetWorld());
	FHitResult Wall;
	FHitResult Top;
	if (!FindWallAndTop(Context, ReachCm, Wall, Top))
	{
		return false;
	}
	OutDistance = Wall.Distance;
	OutHeight = Top.ImpactPoint.Z - Context.FeetZ;
	return true;
}

bool ARParkourProbe::FindHoldAhead(const ACharacter& Character, float ReachCm, float& OutDistance, float& OutHeight)
{
	const FProbeContext Context(Character, *Character.GetWorld());
	FARHangLedge Hold;
	if (!MeasureHold(Context, ReachCm, Context.FeetZ + ARMoveNeeds::Hang.MinHeight, Context.FeetZ + ARMoveNeeds::WallRun.MaxHeight, Hold))
	{
		return false;
	}
	OutDistance = FVector::DotProduct(Hold.Edge - Context.Origin, Hold.Inward);
	OutHeight = Hold.Edge.Z - Context.FeetZ;
	return true;
}

bool ARParkourProbe::FloorBelow(const ACharacter& Character, double DistanceCm)
{
	// Thinner than the body, which may touch the wall it falls along.
	const double Radius = Character.GetCapsuleComponent()->GetScaledCapsuleRadius() * 0.5;
	const FVector From = Character.GetActorLocation();
	const FVector To = From - FVector::UpVector * (Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + DistanceCm - Radius);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARParkourFloorBelow), false, &Character);
	return Character.GetWorld()->SweepTestByChannel(From, To, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(Radius), Params);
}

bool ARParkourProbe::FloorAhead(const ACharacter& Character, float DistanceCm)
{
	const FVector Forward = Character.GetActorForwardVector().GetSafeNormal2D();
	const float Radius = Character.GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float Step = Radius * 0.5f;
	double FeetZ = Character.GetActorLocation().Z - Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float Drop = Character.GetCharacterMovement()->MaxStepHeight;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARParkourFloorAhead), false, &Character);
	for (float Along = Step; Along < DistanceCm + Step; Along += Step)
	{
		const FVector Point = Character.GetActorLocation() + Forward * FMath::Min(Along, DistanceCm);
		FHitResult Support;
		if (!Character.GetWorld()->SweepSingleByChannel(Support, FVector(Point.X, Point.Y, FeetZ + Radius + 5.0), FVector(Point.X, Point.Y, FeetZ + Radius - Drop),
				FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(Radius), Params))
		{
			return false;
		}
		FeetZ = FMath::Min(FeetZ, Support.Location.Z - Radius);
	}
	return true;
}

namespace
{
	/** What GASP's traversal goes over: the first obstacle its sweep meets, and the front and far edge of its top. */
	struct FTraversalTop
	{
		UPrimitiveComponent* Obstacle = nullptr;
		FVector Inward = FVector::ForwardVector;
		FVector FrontEdge = FVector::ZeroVector;
		FVector FarEdge = FVector::ZeroVector;
	};

	/** Until the edge Distance ahead is half under the body: from there on the round bottom is low enough over it for the feet to count. */
	double SecondsToEdge(double Distance, double Radius, double Speed)
	{
		return FMath::Max(Distance - Radius * 0.5, 0.0) / FMath::Max(Speed, 1.0);
	}

	/** False without a top; Obstacle is set all the same when there is one. */
	bool FindTraversalTop(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight, FTraversalTop& Out)
	{
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARTraversalTop), true, &Character);
		FHitResult Face;
		if (!Character.GetWorld()->SweepSingleByChannel(Face, From, To, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeCapsule(SweepRadius, SweepHalfHeight), Params))
		{
			return false;
		}
		Out.Obstacle = Face.GetComponent();
		// A sweep from above may touch the top itself, which has no direction.
		Out.Inward = (-Face.ImpactNormal).GetSafeNormal2D(0.01, (To - From).GetSafeNormal2D());
		const FVector Inside = Face.ImpactPoint + Out.Inward * 2.0;
		const double Span = Out.Obstacle->Bounds.SphereRadius * 2.0;
		const FVector Under(0.0, 0.0, 5.0);
		// Flat against a wall, the sweep may name a point above the wall's top.
		const double Feet = FMath::Min(Face.Location.Z - SweepHalfHeight, Inside.Z - Under.Z);
		FHitResult Top;
		FHitResult Back;
		if (!Out.Obstacle->LineTraceComponent(Top, FVector(Inside.X, Inside.Y, Inside.Z + Span), FVector(Inside.X, Inside.Y, Feet), Params)
			|| !Out.Obstacle->LineTraceComponent(Back, Top.ImpactPoint - Under + Out.Inward * Span, Top.ImpactPoint - Under, Params))
		{
			return false;
		}
		Out.FrontEdge = Top.ImpactPoint;
		Out.FarEdge = FVector(Back.ImpactPoint.X, Back.ImpactPoint.Y, Top.ImpactPoint.Z);
		return true;
	}
}

bool ARParkourProbe::TraversalEndFits(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight)
{
	FTraversalTop Top;
	const bool bHasTop = FindTraversalTop(Character, From, To, SweepRadius, SweepHalfHeight, Top);
	if (Top.Obstacle && Top.Obstacle->IsSimulatingPhysics())
	{
		return false;
	}
	if (!bHasTop)
	{
		return true;
	}

	const UWorld& World = *Character.GetWorld();
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARTraversalEnd), true, &Character);
	const float Radius = Character.GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float HalfHeight = Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	// A plain jump clears a low top and drops the body behind it anyway.
	const FVector InFront(Top.FrontEdge - Top.Inward * 4.0);
	if (FVector::DotProduct(Top.FarEdge - Top.FrontEdge, Top.Inward) >= ARParkour::MantleMinTopDepthRadii * Radius
		|| World.LineTraceTestByChannel(InFront, InFront - FVector(0.0, 0.0, Character.GetCharacterMovement()->GetMaxJumpHeight()), ECC_Visibility, Params))
	{
		return true;
	}
	const FVector Clear = Top.Inward * (Radius + 2.0);
	const FVector Lift(0.0, 0.0, HalfHeight + 2.0);
	FHitResult Behind;
	// The body ends against what is behind. Further than this past the far edge, its round bottom slips off the top.
	return !World.SweepSingleByChannel(Behind, Top.FrontEdge - Clear + Lift, Top.FarEdge + Clear + Lift, FQuat::Identity, ECC_Visibility,
			   FCollisionShape::MakeCapsule(Radius, HalfHeight), Params)
		|| FVector::DotProduct(Behind.Location - Top.FarEdge, Top.Inward) <= Radius * 0.6;
}

bool ARParkourProbe::FindEdgeInFlight(const ACharacter& Character, double& OutHeight, double& OutSeconds)
{
	constexpr float LongestFlightSeconds = 1.2f;
	constexpr double HighestEdgeCm = 60.0;
	const UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
	const float Radius = Character.GetCapsuleComponent()->GetScaledCapsuleRadius();
	const FVector Feet = Character.GetActorLocation() - FVector(0.0, 0.0, Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const double Speed = Movement->Velocity.Size2D();
	FPredictProjectilePathParams Flight(Radius, Feet + FVector(0.0, 0.0, Radius), Movement->Velocity, LongestFlightSeconds, ECC_Visibility, const_cast<ACharacter*>(&Character));
	Flight.OverrideGravityZ = Movement->GetGravityZ();
	FPredictProjectilePathResult Path;
	// Flat on the floor. An edge under the round bottom is less than that, whatever ImpactNormal says: there it may be the top's.
	constexpr double LandsZ = 0.98;
	if (Speed < 1.0 || !UGameplayStatics::PredictProjectilePath(&Character, Flight, Path) || Path.HitResult.Normal.Z >= LandsZ)
	{
		return false;
	}
	const FVector Inward = -Path.HitResult.Normal.GetSafeNormal2D();
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(AREdgeInFlight), true, &Character);
	FHitResult Top;
	const auto HasTopAt = [&](double Depth)
	{
		const FVector At = Path.HitResult.ImpactPoint + Inward * Depth;
		return Character.GetWorld()->LineTraceSingleByChannel(Top, At + FVector(0.0, 0.0, HighestEdgeCm), At - FVector(0.0, 0.0, 5.0), ECC_Visibility, Params) && !Top.bStartPenetrating;
	};
	// Only onto a top with room to stand: behind a thin wall the body may drop into a gap it does not fit in.
	if (!HasTopAt(ARParkour::MantleMinTopDepthRadii * Radius) || !HasTopAt(2.0))
	{
		return false;
	}
	OutHeight = Top.ImpactPoint.Z - Feet.Z;
	OutSeconds = SecondsToEdge(FVector::DotProduct(Path.HitResult.ImpactPoint - Feet, Movement->Velocity.GetSafeNormal2D()), Radius, Speed);
	return OutSeconds > 0.0;
}

bool ARParkourProbe::MeetsObstacle(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight)
{
	FTraversalTop Top;
	FindTraversalTop(Character, From, To, SweepRadius, SweepHalfHeight, Top);
	return Top.Obstacle != nullptr;
}

bool ARParkourProbe::FlightClearsTop(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight)
{
	FTraversalTop Top;
	if (!FindTraversalTop(Character, From, To, SweepRadius, SweepHalfHeight, Top))
	{
		return false;
	}
	const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
	const FVector Way = Top.FrontEdge - Character.GetActorLocation();
	const double Seconds = SecondsToEdge(FVector::DotProduct(Way, Top.Inward), Capsule->GetScaledCapsuleRadius(), FVector::DotProduct(Character.GetVelocity(), Top.Inward));
	return ARMovement::FlightClears(Way.Z + Capsule->GetScaledCapsuleHalfHeight(), Seconds, Character.GetVelocity().Z, -Character.GetCharacterMovement()->GetGravityZ());
}

double ARParkourProbe::TakeoffRunUp(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight)
{
	FTraversalTop Top;
	if (!FindTraversalTop(Character, From, To, SweepRadius, SweepHalfHeight, Top))
	{
		return 0.0;
	}
	const double FeetZ = Character.GetActorLocation().Z - Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return ARMoveNeeds::TakeoffRunUp(Character.GetVelocity().Size2D(), Top.FrontEdge.Z - FeetZ, FVector::DotProduct(Top.FarEdge - Top.FrontEdge, Top.Inward),
		FVector::DotProduct(Top.FrontEdge - Character.GetActorLocation(), Character.GetActorForwardVector()));
}

bool ARParkourProbe::TraversalRunwayFits(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight)
{
	FTraversalTop Top;
	return !FindTraversalTop(Character, From, To, SweepRadius, SweepHalfHeight, Top)
		|| FloorAhead(Character, FVector::DotProduct(Top.FrontEdge - Character.GetActorLocation(), Character.GetActorForwardVector()) - ARParkour::TraversalLastStepCm);
}

UPrimitiveComponent* ARParkourProbe::FindWindowLintel(const ACharacter& Character, const FVector& From, const FVector& To, float SweepRadius, float SweepHalfHeight)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ARParkourProbe_FindWindowLintel);
	const float Radius = Character.GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float HalfHeight = Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	FTraversalTop Sill;
	if (!FindTraversalTop(Character, From, To, SweepRadius, SweepHalfHeight, Sill))
	{
		return nullptr;
	}
	const double Height = Sill.FrontEdge.Z - (Character.GetActorLocation().Z - HalfHeight);
	if (!ARMoveNeeds::IsVault(Height, FVector::DotProduct(Sill.FarEdge - Sill.FrontEdge, Sill.Inward)))
	{
		return nullptr;
	}

	const UWorld& World = *Character.GetWorld();
	const FVector Clear = Sill.Inward * (Radius + 2.0);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ARWindowLintel), true, &Character);
	const auto Blocked = [&](float BodyHalfHeight, FHitResult& Hit)
	{
		const FVector Lift(0.0, 0.0, BodyHalfHeight + 2.0);
		return World.SweepSingleByChannel(Hit, Sill.FrontEdge - Clear + Lift, Sill.FarEdge + Clear + Lift, FQuat::Identity, ECC_Visibility,
			FCollisionShape::MakeCapsule(Radius, BodyHalfHeight), Params);
	};
	FHitResult Above;
	FHitResult Hit;
	if (!Blocked(HalfHeight, Above) || Above.GetComponent() == Sill.Obstacle || Blocked(ARParkour::WindowMinOpening(Height) * 0.5f - 1.f, Hit))
	{
		return nullptr;
	}
	Params.AddIgnoredComponent(Above.GetComponent());
	const FVector Behind = Sill.FarEdge + Clear + FVector(0.0, 0.0, HalfHeight + 2.0);
	const bool bLands = !Blocked(HalfHeight, Hit)
		&& World.SweepSingleByChannel(Hit, Behind, Behind - FVector(0.0, 0.0, Height + 50.0), FQuat::Identity, ECC_Visibility, FCollisionShape::MakeCapsule(Radius, HalfHeight), Params);
	return bLands && !CapsuleBlockedAt(Character, Hit.Location, 1.f) ? Above.GetComponent() : nullptr;
}

bool ARParkourProbe::FloorUnder(const ACharacter& Character, float HalfHeight, const FVector& Center, FHitResult& OutSupport)
{
	const FVector Up(0.f, 0.f, HalfHeight);
	return Character.GetWorld()->LineTraceSingleByChannel(OutSupport, Center + Up, Center - Up - FVector(0.f, 0.f, 20.f), ECC_Visibility,
			FCollisionQueryParams(SCENE_QUERY_STAT(ARParkourFloorUnder), false, &Character))
		&& OutSupport.ImpactNormal.Z >= 0.7f && FMath::Abs(OutSupport.ImpactPoint.Z + HalfHeight - Center.Z) <= 12.f;
}
