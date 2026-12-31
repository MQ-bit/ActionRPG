// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Parkour move rules as plain numbers (cm, degrees), so they can be unit tested without a world. */
namespace ARParkour
{
	enum class EMove : uint8
	{
		None,
		Vault,
		Mantle,
	};

	/** How fast the character is moving when the move starts; picks the matching clip. */
	enum class EVariant : uint8
	{
		Stand,
		Walk,
		Run,
	};

	constexpr float StandMaxSpeed = 50.f;
	constexpr float WalkMaxSpeed = 300.f;

	inline EVariant VariantForSpeed(float Speed)
	{
		return Speed < StandMaxSpeed ? EVariant::Stand : (Speed < WalkMaxSpeed ? EVariant::Walk : EVariant::Run);
	}

	/**
	 * Whether the start match may pick a clip of this variant at this speed. A faster variant's approach can be warped down to a slow
	 * speed and match well, but the climb after it still plays at that variant's pace (ADR-9).
	 */
	inline bool VariantAllowedForSpeed(EVariant ClipVariant, float Speed)
	{
		return static_cast<uint8>(ClipVariant) <= static_cast<uint8>(VariantForSpeed(Speed));
	}

	/**
	 * Whether a clip entered at this speed skips its approach and starts at the takeoff (ADR-11). No clip is made for sprint speed, so
	 * from MinSpeed the sprint loop runs up to the wall instead. Only a run vault starts there: a stand or walk clip's approach is a step
	 * in from rest, and a mantle started at the takeoff rises before its hands reach the edge.
	 */
	inline bool StartsAtTakeoff(EMove Move, EVariant ClipVariant, float Speed, float MinSpeed)
	{
		return Move == EMove::Vault && ClipVariant == EVariant::Run && Speed >= MinSpeed;
	}

	/** Warp target name the montage's Motion Warping notify state refers to. */
	inline FName WarpTargetName()
	{
		return FName(TEXT("ParkourTarget"));
	}

	/** The warp target of the montage's back-ledge window (see FARParkourClip::BackLedgeEnd). */
	inline FName BackLedgeWarpTargetName()
	{
		return FName(TEXT("ParkourBackLedge"));
	}

	/** The warp target of the montage's approach window (see FARParkourClip::ApproachEnd). */
	inline FName ApproachWarpTargetName()
	{
		return FName(TEXT("ParkourApproach"));
	}

	/** One entry of the clip table, without the asset: which move, which obstacle heights, which speed. */
	struct FClipRule
	{
		EMove Move = EMove::None;
		float MinHeight = 0.f;
		float MaxHeight = 0.f;
		EVariant Variant = EVariant::Stand;
	};

	/** What the forward trace found. Heights are measured from the character's feet. */
	struct FObstacle
	{
		/** Height of the top surface. */
		float Height = 0.f;
		/** Depth of the obstacle along the move direction. */
		float Thickness = 0.f;
		/** Free vertical space above the top surface. */
		float ClearanceAbove = 0.f;
		/** Slope of the top surface in degrees (0 = flat). */
		float SurfaceSlopeDegrees = 0.f;
		/** True when there is floor to land on behind the obstacle (needed to vault). */
		bool bLandingBehind = false;
	};

	constexpr float VaultMinHeight = 50.f;
	/** The vault clip (Hurdle_1_0) is made for 100 cm; stretched higher the legs go through the top (ADR-10). */
	constexpr float VaultMaxHeight = 95.f;
	/** The vault clip (Hurdle_1_0) crosses about this much; a thicker obstacle is climbed onto instead. */
	constexpr float VaultMaxThickness = 59.f;
	/** GASP's table vaults walls up to this high (ADR-46). */
	constexpr float WindowMaxSill = 145.f;
	/** Open height a vault through a window needs (ADR-74): the clips up to 125 cm carry the head 122 cm over the wall, the one above it a raised hand 135 cm. */
	inline float WindowMinOpening(double SillHeight)
	{
		return SillHeight <= 125.0 ? 128.f : 140.f;
	}
	/** A sill that is vaulted. Any other is climbed onto, which would end with the body standing in the wall above. */
	inline bool IsWindowSill(double Height, double Depth)
	{
		return Height >= VaultMinHeight && Height <= WindowMaxSill && Depth <= VaultMaxThickness;
	}
	/**
	 * The tallest mantle; a taller wall is a plain jump. The clips' height ranges are set per clip (FARParkourClip::MinHeight/MaxHeight).
	 */
	constexpr float MantleMaxHeight = 275.f;
	/** A mantle of at least this height needs the wall this far away, closer the body ends up inside it (ADR-6). */
	constexpr float TallMantleMinHeight = 150.f;
	constexpr float TallMantleMinWallDistance = 80.f;
	/** A mantle needs a top at least this many capsule radii deep, or the capsule would hang over the far edge. */
	constexpr float MantleMinTopDepthRadii = 1.25f;
	/** The top must reach this many capsule radii to both sides of where the capsule ends (the capsule's body, not its whole width). */
	constexpr float MantleSideSupportRadii = 0.6f;
	constexpr float MaxWalkableSlopeDegrees = 30.f;
	/** Capsule height of the player (2 x 96). The top surface needs this much free space. */
	constexpr float RequiredClearance = 192.f;

	/** Vault: low and thin with floor behind it. Mantle: taller, or low but thick or without floor behind it; flat enough to stand on. Anything else: no move, a plain jump. */
	inline EMove Classify(const FObstacle& Obstacle)
	{
		if (Obstacle.ClearanceAbove < RequiredClearance || Obstacle.SurfaceSlopeDegrees > MaxWalkableSlopeDegrees)
		{
			return EMove::None;
		}

		if (Obstacle.Height >= VaultMinHeight && Obstacle.Height <= VaultMaxHeight)
		{
			return (Obstacle.Thickness <= VaultMaxThickness && Obstacle.bLandingBehind) ? EMove::Vault : EMove::Mantle;
		}

		if (Obstacle.Height > VaultMaxHeight && Obstacle.Height <= MantleMaxHeight)
		{
			return EMove::Mantle;
		}

		return EMove::None;
	}

	/** True when a tall mantle starts closer to the wall than the clips' approach; ar.Parkour.CloseWall decides what then (late start, step back or no move). */
	inline bool MantleTooClose(EMove Move, float Height, float WallDistance)
	{
		return Move == EMove::Mantle && Height >= TallMantleMinHeight && WallDistance < TallMantleMinWallDistance;
	}

	/** Signed distance from a point to an axis-aligned box: positive outside, negative inside. OutNormal points out of the box (at a point inside: out of the nearest face). */
	inline float BoxSignedDistance(const FVector& Point, const FBox& Box, FVector& OutNormal)
	{
		const FVector Center = Box.GetCenter();
		const FVector Extent = Box.GetExtent();
		const FVector Local = Point - Center;
		const FVector Q(FMath::Abs(Local.X) - Extent.X, FMath::Abs(Local.Y) - Extent.Y, FMath::Abs(Local.Z) - Extent.Z);
		const FVector Outside(FMath::Max(Q.X, 0.), FMath::Max(Q.Y, 0.), FMath::Max(Q.Z, 0.));
		const float OutsideLength = static_cast<float>(Outside.Size());
		if (OutsideLength > KINDA_SMALL_NUMBER)
		{
			OutNormal = FVector(FMath::Sign(Local.X) * Outside.X, FMath::Sign(Local.Y) * Outside.Y, FMath::Sign(Local.Z) * Outside.Z) / OutsideLength;
			return OutsideLength;
		}
		// Inside: out through the nearest face (the largest, closest to zero, component of Q).
		int32 Axis = 0;
		for (int32 I = 1; I < 3; ++I)
		{
			Axis = Q[I] > Q[Axis] ? I : Axis;
		}
		OutNormal = FVector::ZeroVector;
		OutNormal[Axis] = Local[Axis] >= 0. ? 1. : -1.;
		return static_cast<float>(Q[Axis]);
	}

	/** How far a capsule (the segment A to B, thickened by Radius) is inside the box: the deepest of a few samples along it, 0 when clear. OutNormal: the way out at that sample. */
	inline float SegmentPenetration(const FVector& A, const FVector& B, float Radius, const FBox& Box, FVector& OutNormal)
	{
		float Deepest = 0.f;
		OutNormal = FVector::ZeroVector;
		for (int32 Sample = 0; Sample <= 4; ++Sample)
		{
			FVector Normal;
			const float Distance = BoxSignedDistance(FMath::Lerp(A, B, Sample / 4.f), Box, Normal);
			const float Depth = Radius - Distance;
			if (Depth > Deepest)
			{
				Deepest = Depth;
				OutNormal = Normal;
			}
		}
		return Deepest;
	}

	/** Hand IK weight over montage time: 0 before Start - Ramp, ramps up to 1 at Start, 1 until End, ramps down to 0 at End + Ramp. */
	inline float HandWeight(float Time, float Start, float End, float Ramp)
	{
		if (End <= Start)
		{
			return 0.f; // no window for this hand
		}
		if (Time >= Start && Time <= End)
		{
			return 1.f;
		}
		if (Ramp <= KINDA_SMALL_NUMBER)
		{
			return 0.f;
		}
		if (Time < Start)
		{
			return FMath::Clamp((Time - (Start - Ramp)) / Ramp, 0.f, 1.f);
		}
		return FMath::Clamp(1.f - (Time - End) / Ramp, 0.f, 1.f);
	}

	/** Goal distances in arm lengths between which the hand IK lets go: a hand that keeps its ledge through a climb is up to 1.24 away, one that never gets there 1.3 and more (ADR-63). */
	constexpr float HandReachFull = 1.2f;
	constexpr float HandReachNone = 1.35f;

	/** Share of the hand IK weight left for a goal this far from the shoulder: 1 up to HandReachFull arm lengths, 0 from HandReachNone on. */
	inline float HandReachWeight(float ShoulderToGoal, float ArmLength)
	{
		return ArmLength > KINDA_SMALL_NUMBER ? 1.f - FMath::SmoothStep(HandReachFull, HandReachNone, ShoulderToGoal / ArmLength) : 1.f;
	}

	/** Where a hand goes on the ledge: on the front top edge, InwardCm onto the top, LateralCm to the side (Side -1 left, +1 right of the move direction). */
	inline FVector HandCandidate(const FVector& FrontEdgePoint, const FVector& Inward, int32 Side, float LateralCm, float InwardCm)
	{
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Inward.GetSafeNormal2D()); // UE is left-handed: Up x Forward = Right
		return FrontEdgePoint + Inward.GetSafeNormal2D() * InwardCm + Right * (static_cast<float>(Side) * LateralCm);
	}

	/**
	 * Lift (cm) that keeps a sole on a ledge: the lift already applied plus how far the sole still is below WantedZ. Never above MaxLift
	 * and never below MinLift (0 = never negative); a negative MinLift lets a sole that hovers above the ledge be pulled down onto it.
	 */
	inline float FootLift(float AppliedLift, float SoleZ, float WantedZ, float MaxLift, float MinLift = 0.f)
	{
		return FMath::Clamp(AppliedLift + (WantedZ - SoleZ), MinLift, MaxLift);
	}

	/**
	 * Swing a bone clear of a ledge, keeping its length. In the vertical plane of travel the separating
	 * plane is a face or a tangent from the fixed joint through a top corner. For a rigid foot the
	 * ankle-to-ball segment can also lie parallel to the separating plane. Axis is signed unit X or Y.
	 */
	inline FVector ClearLedge(const FBox& Box, const FVector& Axis, const FVector& Pivot, const FVector& End,
		const FVector& ToeOffset = FVector::ZeroVector)
	{
		const FVector Up = FVector::UpVector;
		const FVector Top = Box.GetCenter() + Up * Box.GetExtent().Z;
		const FVector Half = Axis * FMath::Abs(Box.GetExtent().Dot(Axis));
		const FVector Bone = End - Pivot;
		if (FMath::Min3(Pivot.Z, End.Z, End.Z + ToeOffset.Z) >= Top.Z)
		{
			return End;
		}
		FVector Best = End;
		double BestSq = TNumericLimits<double>::Max();
		auto TryPlane = [&](const FVector& Normal, const FVector& Corner)
		{
			const double Height = (Corner - Pivot).Dot(Normal);
			if (Height > UE_KINDA_SMALL_NUMBER)
			{
				return; // The pivot must be outside too.
			}
			const double Required = Height - FMath::Min(0.0, ToeOffset.Dot(Normal));
			const double Along = Bone.Dot(Normal);
			if (Along >= Required)
			{
				Best = End;
				BestSq = 0.0;
				return;
			}
			// Nearest point on the circle where the plane cuts the joint's sphere of reach.
			const double RadiusSq = Bone.SizeSquared() - Required * Required;
			if (RadiusSq < 0.0)
			{
				return;
			}
			FVector Tangent = (Bone - Normal * Along).GetSafeNormal();
			if (Tangent.IsNearlyZero())
			{
				// Head-on contact: turn up the face or towards the nearer edge.
				Tangent = Up - Normal * Normal.Z;
				Tangent = Tangent.IsNearlyZero() ? Axis * ((Pivot - Top).Dot(Axis) < 0.0 ? -1.0 : 1.0) : Tangent.GetSafeNormal();
			}
			const FVector Candidate = Pivot + Normal * Required + Tangent * FMath::Sqrt(RadiusSq);
			const double Cost = FVector::DistSquared(Candidate, End);
			if (Cost < BestSq)
			{
				BestSq = Cost;
				Best = Candidate;
			}
		};
		TryPlane(Up, Top);
		for (double Sign : {-1.0, 1.0})
		{
			const FVector Out = Axis * Sign;
			const FVector Corner = Top + Half * Sign;
			TryPlane(Out, Corner);
			for (const FVector& Line : {Pivot - Corner, ToeOffset})
			{
				const double X = Line.Dot(Out);
				if (X * Line.Z < 0.0)
				{
					TryPlane((Out * FMath::Abs(Line.Z) + Up * FMath::Abs(X)).GetSafeNormal(), Corner);
				}
			}
		}
		return Best;
	}

	/**
	 * This frame's turn of a hand about its wrist that keeps the fingers out of a ledge, from last frame's and the one that would clear them.
	 * Needed jumps when the wrist passes a corner, so the turn follows it at a limited speed (slower when it lets go) and never bends the wrist far.
	 */
	inline FQuat EaseHandTurn(const FQuat& Last, const FQuat& Needed, float DeltaSeconds)
	{
		constexpr float MaxTurn = UE_PI / 4.f;
		constexpr float InSpeed = UE_PI * 5.f;
		constexpr float OutSpeed = InSpeed * 0.5f;
		const FQuat Wanted = FMath::QInterpConstantTo(FQuat::Identity, Needed, 1.f, MaxTurn);
		const bool bGrows = Wanted.AngularDistance(FQuat::Identity) > Last.AngularDistance(FQuat::Identity);
		return FMath::QInterpConstantTo(Last, Wanted, DeltaSeconds, bGrows ? InSpeed : OutSpeed);
	}

	/**
	 * The part of a hand's turn about its wrist that bends the wrist at most 90 degrees off the forearm; a hand already bent further is not bent more.
	 * Forearm points from the elbow to the wrist and Fingers from the wrist to the fingers.
	 */
	inline FQuat LimitWristBend(const FVector& Forearm, const FVector& Fingers, const FQuat& Turn)
	{
		const double Least = FMath::Min(0.0, Forearm.Dot(Fingers));
		const auto IsAllowed = [&](double Share)
		{
			return Forearm.Dot(FQuat::Slerp(FQuat::Identity, Turn, Share).RotateVector(Fingers)) >= Least - UE_KINDA_SMALL_NUMBER;
		};
		if (IsAllowed(1.0))
		{
			return Turn;
		}
		double Allowed = 0.0;
		for (double Step = 0.5; Step > 0.01; Step *= 0.5)
		{
			Allowed += IsAllowed(Allowed + Step) ? Step : 0.0;
		}
		return FQuat::Slerp(FQuat::Identity, Turn, Allowed);
	}

	/** Leave 1% of the mannequin thigh radius outside the face after converting back to local rotations (ADR-30). */
	inline FVector ClearThigh(const FBox& Box, const FVector& Axis, const FVector& Hip, const FVector& Knee)
	{
		constexpr double ThighRadiusCm = 9.0;
		constexpr double MarginCm = ThighRadiusCm * 0.01;
		const FVector Contact = ClearLedge(Box, Axis, Hip, Knee);
		// A near miss must not turn an isolated foot lift into a coupled correction.
		if (Contact.Equals(Knee))
		{
			return Contact;
		}
		const FBox Padded = Box.ExpandBy(MarginCm);
		// A fixed hip inside the padding cannot clear the larger box. Keep the original solution.
		return Padded.IsInsideOrOn(Hip) ? Contact : ClearLedge(Padded, Axis, Hip, Knee);
	}

	/** Clearing the thigh can carry the ankle farther than an isolated foot lift (ADR-30). */
	inline bool ShouldApplyClearance(bool bLeg, double BendMove, double EndMove, double MaxFootLift)
	{
		const double Change = FMath::Max(BendMove, EndMove);
		return Change >= UE_KINDA_SMALL_NUMBER && (Change <= MaxFootLift || (bLeg && BendMove >= UE_KINDA_SMALL_NUMBER));
	}

	/** One moment of a clip's approach the move could start from: the root travel left until the approach ends, and the root speed there. */
	struct FStartCandidate
	{
		float Time = 0.f;
		/** Horizontal root travel (cm) from this time to the end of the approach. */
		float Remaining = 0.f;
		/** Horizontal root speed (cm/s) at this time. */
		float Speed = 0.f;
		/** Feet relative to the capsule, in the move direction: left forward, left height above the floor, right forward, right height (cm). */
		FVector4 Feet = FVector4(0.0, 0.0, 0.0, 0.0);
		bool bHasFeet = false;
	};

	/** A difference of this many cm in a foot position counts as much as StartDistanceScaleCm in the approach distance. */
	constexpr float StartFootScaleCm = 15.f;

	/** An error of this many cm in the approach distance counts as much as an error of StartSpeedScale cm/s in speed. */
	constexpr float StartDistanceScaleCm = 25.f;
	constexpr float StartSpeedScale = 100.f;

	/**
	 * Index of the candidate to start the clip from, INDEX_NONE when empty. The approach warp scales the root travel of the approach by
	 * NeededApproach / Remaining, so the capsule moves at Speed times that: the best candidate has a remaining approach close to the distance
	 * the capsule has to cover now (little scaling) and moves at about the speed the character has now. A negative NeededApproach (the capsule
	 * would have to back away from the wall) gives a negative speed, which fits no running character. OutCost is the cost of the best one.
	 */
	inline int32 ChooseStart(const TArray<FStartCandidate>& Candidates, float NeededApproach, float CurrentSpeed, float* OutCost = nullptr, const FVector4* QueryFeet = nullptr)
	{
		int32 Best = INDEX_NONE;
		float BestCost = MAX_flt;
		for (int32 Index = 0; Index < Candidates.Num(); ++Index)
		{
			const FStartCandidate& Candidate = Candidates[Index];
			const float Scale = Candidate.Remaining > 1.f ? NeededApproach / Candidate.Remaining : 1.f;
			const float Distance = (NeededApproach - Candidate.Remaining) / StartDistanceScaleCm;
			const float Speed = (CurrentSpeed - Candidate.Speed * Scale) / StartSpeedScale;
			// The warp moves the body faster or slower than the legs step: a slow clip stretched to a sprint reads as stepping on the spot.
			const float Slip = Candidate.Speed * FMath::Abs(Scale - 1.f) / StartSpeedScale;
			float Cost = Distance * Distance + Speed * Speed + Slip * Slip;
			if (QueryFeet && Candidate.bHasFeet)
			{
				// The feet at the start of the move: the closer the clip's feet are to the character's feet now, the smaller the pop.
				const FVector4 Diff = (*QueryFeet - Candidate.Feet) / StartFootScaleCm;
				Cost += static_cast<float>(Diff.X * Diff.X + Diff.Y * Diff.Y + Diff.Z * Diff.Z + Diff.W * Diff.W);
			}
			if (Cost < BestCost)
			{
				Best = Index;
				BestCost = Cost;
			}
		}
		if (OutCost)
		{
			*OutCost = BestCost;
		}
		return Best;
	}

	/** Whether a jump pressed Excess cm too far from where the clip can start is worth holding: the character covers it within MaxWaitSeconds. */
	inline bool ReachesClipInTime(float Excess, float Speed, float MaxWaitSeconds)
	{
		return Excess > 0.f && Speed > 0.f && Excess <= Speed * MaxWaitSeconds;
	}

	/** The capsule must be this close to the move's target (cm) for the player's input to end the move early. */
	constexpr float MoveCancelArrivalCm = 6.f;

	/** Whether movement input may end a clip early: the clip has a cancel time, it has been reached, the player holds a direction and the capsule is on the target. */
	inline bool MoveCancelAllowed(float MontagePosition, float CancelFrom, bool bInputHeld, float DistanceToTarget)
	{
		return CancelFrom > 0.f && MontagePosition >= CancelFrom && bInputHeld && DistanceToTarget <= MoveCancelArrivalCm;
	}

	/**
	 * The distance MoveCancelAllowed checks. A capsule already at the target's height with the target straight ahead stands on the
	 * top and would only walk there: it counts as arrived. Otherwise a deep top keeps the run clip creeping the last half metre in
	 * small steps before the player gets the character back.
	 */
	inline float MoveCancelDistance(const FVector& ToTarget, const FVector& Forward)
	{
		const FVector Ahead = Forward.GetSafeNormal2D();
		const double Along = FVector::DotProduct(ToTarget, Ahead);
		const double Side = (FVector(ToTarget.X, ToTarget.Y, 0.0) - Ahead * Along).Size();
		const bool bOnTopBehindTarget = FMath::Abs(ToTarget.Z) <= MoveCancelArrivalCm && Side <= MoveCancelArrivalCm && Along >= 0.0;
		return bOnTopBehindTarget ? 0.f : static_cast<float>(ToTarget.Size());
	}

	/**
	 * Where the walk/run blend space starts (0-1) when a move ends early at MontagePosition: the clip's phase at CancelFrom moved on by
	 * the time past it, wrapped into the cycle. A negative ExitPhase means the clip has none: the blend space starts from 0.
	 */
	inline float ExitLocomotionPhase(float ExitPhase, float MontagePosition, float CancelFrom, float CycleSeconds)
	{
		if (ExitPhase < 0.f || CycleSeconds <= 0.f)
		{
			return 0.f;
		}
		return FMath::Frac(ExitPhase + FMath::Max(MontagePosition - CancelFrom, 0.f) / CycleSeconds);
	}

	/** Index of the rule for this move and height whose variant is closest to the wanted one (first wins a tie), or INDEX_NONE. */
	inline int32 PickClip(const TArray<FClipRule>& Rules, EMove Move, float Height, EVariant Variant)
	{
		int32 Best = INDEX_NONE;
		int32 BestDistance = MAX_int32;
		for (int32 Index = 0; Index < Rules.Num(); ++Index)
		{
			const FClipRule& Rule = Rules[Index];
			if (Rule.Move != Move || Height < Rule.MinHeight || Height > Rule.MaxHeight)
			{
				continue;
			}
			const int32 Distance = FMath::Abs(static_cast<int32>(Rule.Variant) - static_cast<int32>(Variant));
			if (Distance < BestDistance)
			{
				Best = Index;
				BestDistance = Distance;
			}
		}
		return Best;
	}

	/** A jump pressed too far from an obstacle for GASP's moves runs on to it first when that takes no longer than this (s); farther away the jump comes at once. */
	constexpr float MaxRunUpSeconds = 0.45f;
	/** Counts for a body that has only just started to move (cm/s). */
	constexpr float RunUpMinSpeed = 250.f;
	/** Below this speed (cm/s) the player's traversal table has only the standing vault for thin walls higher than this (cm, ADR-46). */
	constexpr float StandingVaultMaxSpeed = 250.f;
	constexpr float StandingVaultMinHeight = 100.f;
	constexpr float StandingVaultReachCm = 95.f;
	constexpr float RunMantleReachCm = 340.f;
	/** From the press (s): the longest walk to a takeoff takes 1.0. Longer means something holds the body back. */
	constexpr double MaxTakeoffWaitSeconds = 1.2;

	/**
	 * How much farther (cm) the body has to go before GASP's clip for this wall takes off. Started from farther away than the clip was
	 * made for, its warp drags the body to the wall: at up to 1560 cm/s for the standing vault and 1240 for the running mantle.
	 */
	inline double TakeoffRunUp(double Speed, double Height, double Depth, double Distance)
	{
		const bool bVaults = IsWindowSill(Height, Depth);
		if (Speed < StandingVaultMaxSpeed)
		{
			return bVaults && Height > StandingVaultMinHeight ? FMath::Max(Distance - StandingVaultReachCm, 0.0) : 0.0;
		}
		return !bVaults && Height <= TallMantleMinHeight ? FMath::Max(Distance - RunMantleReachCm, 0.0) : 0.0;
	}

	/** GASP's grounded traversal clips take their last step up to this far (cm) from the obstacle. */
	constexpr float TraversalLastStepCm = 90.f;

	enum class EBufferedJump : uint8 { Keep, Extend, Drop };

	/** What a buffered jump press does this frame: a press made during a move waits for its end, then gets the usual window. */
	inline EBufferedJump BufferedJumpStep(bool bParkouring, bool bPressedDuringParkour, double Now, double End)
	{
		if (bParkouring)
		{
			return bPressedDuringParkour ? EBufferedJump::Extend : EBufferedJump::Drop;
		}
		return Now > End ? EBufferedJump::Drop : EBufferedJump::Keep;
	}

	/** A running press whose wait ended without a move jumps only this soon after the press (s): later it would be a jump the player no longer expects (ADR-29). */
	constexpr double LostPressJumpSeconds = 0.15;

	/**
	 * Whether a buffered press that stopped waiting (the floor, the wall or the clip changed) is still a plain jump. Not for a press made
	 * during a move (ADR-14), nor for a body that cannot jump: off the ground, crouched or sliding.
	 */
	inline bool JumpsAfterLostBuffer(bool bPressedDuringParkour, double PressAgeSeconds, bool bCanJump)
	{
		return !bPressedDuringParkour && PressAgeSeconds <= LostPressJumpSeconds && bCanJump;
	}

	/**
	 * Play rate of a run-through (a run clip played as made over a top too short for its end): the clip plays at the speed the character came
	 * in with, so the run takes over with no jump in speed. Clamped to what still looks like the same motion.
	 */
	inline float RunThroughPlayRate(float EntrySpeed, float ClipSpeed)
	{
		return ClipSpeed > 1.f ? FMath::Clamp(EntrySpeed / ClipSpeed, 0.8f, 1.3f) : 1.f;
	}

	/** Slower runs (cm/s) enter GASP's moves at close to the clips' own speed. */
	constexpr float SprintEntryMinSpeed = 550.f;
	constexpr float SprintEntryMaxPlayRate = 1.6f;
	constexpr float SprintEntrySeconds = 0.35f;

	/** Play rate of a GASP move Seconds after a sprint into it: the body starts at EntrySpeed and eases to the clip's own speed (ADR-47). */
	inline float SprintEntryPlayRate(float EntrySpeed, float ClipSpeed, float Seconds)
	{
		if (EntrySpeed < SprintEntryMinSpeed)
		{
			return 1.f;
		}
		const float Start = FMath::Clamp(EntrySpeed / FMath::Max(ClipSpeed, 1.f), 1.f, SprintEntryMaxPlayRate);
		return FMath::Lerp(Start, 1.f, FMath::SmoothStep(0.f, SprintEntrySeconds, Seconds));
	}

	/** How far (cm) a walking capsule slides from Speed with no input: dv/dt = -(Friction * v + Deceleration), Friction with the braking friction factor applied. */
	inline float BrakingDistance(float Speed, float Friction, float Deceleration)
	{
		if (Speed <= 0.f)
		{
			return 0.f;
		}
		if (Friction <= UE_KINDA_SMALL_NUMBER)
		{
			// Nothing brakes: it never stops, so no top is long enough.
			return Deceleration <= UE_KINDA_SMALL_NUMBER ? MAX_flt : Speed * Speed / (2.f * Deceleration);
		}
		if (Deceleration <= UE_KINDA_SMALL_NUMBER)
		{
			return Speed / Friction;
		}
		return Speed / Friction - Deceleration / (Friction * Friction) * FMath::Loge(1.f + Friction * Speed / Deceleration);
	}
}
