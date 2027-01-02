// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Ground speed rules as plain numbers (cm/s), so they can be unit tested without a world. */
namespace ARMovement
{
	/** Sprint while it is held and allowed, else walk while that is held, else jog. Sprint wins when both are held. */
	inline float GroundSpeed(bool bWalkHeld, bool bSprintHeld, bool bSprintAllowed, float WalkSpeed, float JogSpeed, float SprintSpeed)
	{
		if (bSprintHeld && bSprintAllowed)
		{
			return SprintSpeed;
		}
		return bWalkHeld ? WalkSpeed : JogSpeed;
	}

	/** The crouch press slides from a sprint on the ground at MinSpeed (cm/s) or faster: the slide clip starts from a run. */
	inline bool CanStartSlide(bool bSprinting, bool bOnGround, float GroundSpeed, float MinSpeed)
	{
		return bSprinting && bOnGround && GroundSpeed >= MinSpeed;
	}

	/** Speed limit (cm/s) while a slide gets up into a run: the glide's last speed for HoldSeconds, then rising by Acceleration (cm/s2). */
	inline float SlideGetUpSpeedCap(float ElapsedSeconds, float StartSpeed, float HoldSeconds, float Acceleration)
	{
		// At least 1: a cap of 0 means no cap, and a slide stopped by a wall starts at 0.
		return FMath::Max(StartSpeed, 1.f) + FMath::Max(ElapsedSeconds - HoldSeconds, 0.f) * Acceleration;
	}

	/** A falling body that stays within WedgedMaxDropCm of a height for WedgedMinSeconds is stuck: the top of a jump passes that in 0.11 s. */
	constexpr float WedgedMaxDropCm = 1.f;
	constexpr float WedgedMinSeconds = 0.15f;

	/** A press this soon after the body ran off an edge still jumps: it was meant for the edge. */
	constexpr float JumpPastEdgeSeconds = 0.1f;

	/** A press this soon before the feet touch the floor jumps from there. */
	constexpr float JumpBeforeLandingSeconds = 0.15f;

	/** A landing roll travels this fast (cm/s) as its clip is made, and needs this much open floor ahead (cm). */
	constexpr float RollClipSpeed = 500.f;
	constexpr float RollRoomCm = 400.f;

	/** Whether a hard landing rolls on: the body still moves, and both the way it goes and the way it is steered are within 45 degrees of where it faces. */
	inline bool RollsOnLanding(const FVector& Velocity, const FVector& Push, const FVector& Facing)
	{
		constexpr double MinSpeed = 200.0;
		const double Cone = FMath::Cos(FMath::DegreesToRadians(45.0));
		return Velocity.Size2D() >= MinSpeed && FVector::DotProduct(Velocity.GetSafeNormal2D(), Facing) >= Cone
			&& FVector::DotProduct(Push.GetSafeNormal2D(), Facing) >= Cone;
	}

	/** Whether the feet are over a top Height (cm) above them after Seconds in the air: on the last centimetres the edge is floor for the capsule's round bottom. */
	inline bool FlightClears(double Height, double Seconds, double UpSpeed, double Gravity)
	{
		constexpr double RestsOnCm = 4.0;
		return (UpSpeed - Gravity * Seconds / 2.0) * Seconds >= Height - RestsOnCm;
	}

	/**
	 * How high (cm) a top now Height over the feet is when the hands get to it: a falling body sinks on, and a clip made for the height of now would
	 * throw it back up. Only up to the clips for the hands of a body that is not quite over the top; a higher top has its own.
	 */
	inline double CatchHeight(double Height, double UpSpeed)
	{
		constexpr double CatchSeconds = 0.2;
		constexpr double HandsCm = 60.0;
		return FMath::Max(Height, FMath::Min(Height - UpSpeed * CatchSeconds, HandsCm));
	}

	/**
	 * Extra take-off speed (cm/s) for a jump whose feet would be just under a wall's top, Height (cm) over the take-off, when they get there after Seconds:
	 * the legs are past the edge by then but the capsule is not, and it hangs there. 0 when the jump clears the top or falls far short of it.
	 */
	inline double JumpLift(double Height, double Seconds, double TakeoffSpeed, double Gravity)
	{
		constexpr double MarginCm = 3.0;
		constexpr double MaxShortCm = 60.0;
		// A quarter of the jump's own speed: a higher wall is for the hands.
		constexpr double MaxLift = 100.0;
		const double Short = Height + MarginCm - (TakeoffSpeed - Gravity * Seconds / 2.0) * Seconds;
		return Short > 0.0 && Short <= FMath::Min(MaxShortCm, MaxLift * Seconds) ? Short / Seconds : 0.0;
	}

	/** How far (cm) one foot leads the other at the widest of a jump: the clip off the right foot has the left one in front, and the other way round. */
	struct FJumpLead
	{
		double LeftCm;
		double RightCm;
	};
	constexpr FJumpLead RunJumpLead{128.0, 93.0};
	constexpr FJumpLead WalkJumpLead{62.0, 78.0};

	/** Whether such a jump should spread the legs with the left foot in front: the way that moves the feet least from LeftAheadCm. */
	inline bool JumpsWithLeftAhead(double LeftAheadCm, const FJumpLead& Lead)
	{
		return LeftAheadCm > (Lead.LeftCm - Lead.RightCm) / 2.0;
	}

	/** Below this ground speed (cm/s) the character counts as standing still for the crouch animations. */
	constexpr float CrouchStillMaxSpeed = 10.f;

	/**
	 * Height over the floor (cm) for a crouched sole that the clip has at Height. The clips were retargeted to longer thighs: one planted
	 * foot hangs over the floor and the other is in it. A foot swung forward is further off than that and keeps its height.
	 */
	inline double CrouchSoleHeight(double Height)
	{
		constexpr double Planted = 3.0;
		constexpr double Swung = 8.0;
		const double Share = FMath::Max((Height - Planted) / (Swung - Planted), 0.0);
		return Share < 1.0 ? Share * Swung : Height;
	}

	/** The sit-down and stand-up clips are made in place: a moving character only blends between the poses. */
	inline bool ShouldPlayCrouchTransition(float GroundSpeed, bool bBusy)
	{
		return !bBusy && GroundSpeed < CrouchStillMaxSpeed;
	}

	/** Index of the idle break to play: any of Count, never Last again when there is a choice. Roll is any non-negative random number. -1 with none. */
	inline int32 PickIdleBreak(int32 Count, int32 Last, int32 Roll)
	{
		if (Count <= 0)
		{
			return INDEX_NONE;
		}
		if (Count == 1 || Last < 0 || Last >= Count)
		{
			return Roll % Count;
		}
		const int32 Index = Roll % (Count - 1);
		return Index >= Last ? Index + 1 : Index;
	}

	/** Below this share of the input along the wall (about 15 degrees off straight in) the push is left alone. */
	constexpr float MinAlongWallShare = 0.25f;

	/** Bracing on a wall: standing at it (slower than this, cm/s) and pushing into it within BraceConeDegrees of straight in. */
	constexpr float BraceMaxSpeed = 80.f;
	constexpr float BraceConeDegrees = 40.f;

	/** Horizontal direction the chest faces, from the left and right shoulder positions. */
	inline FVector ChestForward(const FVector& LeftShoulder, const FVector& RightShoulder)
	{
		return FVector::CrossProduct(RightShoulder - LeftShoulder, FVector::UpVector).GetSafeNormal2D();
	}

	/** Deceleration (cm/s2) of a run stopping before a wall: from the sprint (720) it starts about 1.3 m out. */
	constexpr float WallStopDeceleration = 2000.f;
	/** The capsule comes to rest this far (cm) short of the wall. */
	constexpr float WallStopMarginCm = 3.f;

	/** Highest speed from which a body braking at Deceleration still stops within GapCm (less WallStopMarginCm); 0 when it is already there. */
	inline float StopSpeedCap(float GapCm, float Deceleration)
	{
		return FMath::Sqrt(2.f * FMath::Max(Deceleration, 0.f) * FMath::Max(GapCm - WallStopMarginCm, 0.f));
	}

	/** Distance (cm) a body at Speed needs to stop, braking at Deceleration. */
	inline double BrakeDistance(double Speed, double Deceleration)
	{
		return Speed * Speed / (2.0 * Deceleration);
	}

	/** How far (cm) the slide's feet reach ahead of the capsule's front (measured on the GASP slide clips: about 47 at full stretch). */
	constexpr float SlideFootReachCm = 45.f;

	/** Highest speed into a wall CapsuleGapCm ahead at which a slide still stops with its feet at the wall, braking at WallStopDeceleration. */
	inline float SlideWallSpeedCap(float CapsuleGapCm)
	{
		return StopSpeedCap(CapsuleGapCm - SlideFootReachCm, WallStopDeceleration);
	}

	/** A push within BraceConeDegrees of straight into the wall, turned straight in at the same size; any other input unchanged. */
	inline FVector BraceIntoWall(const FVector& Acceleration, const FVector& WallNormal)
	{
		const FVector Into = -WallNormal.GetSafeNormal2D();
		const bool bInCone = FVector::DotProduct(Acceleration.GetSafeNormal2D(), Into) >= FMath::Cos(FMath::DegreesToRadians(BraceConeDegrees));
		return bInCone ? Into * Acceleration.Size() : Acceleration;
	}

	/**
	 * The input acceleration without the part that pushes into a wall the capsule touches, when enough of it goes along the wall.
	 * WallNormal points out of the wall and only its horizontal direction counts. A push (nearly) straight in stays: GASP then stands
	 * at the wall, while no input at all plays the stop clip, which steps into it.
	 */
	inline FVector WithoutPushIntoWall(const FVector& Acceleration, const FVector& WallNormal)
	{
		const FVector Normal = WallNormal.GetSafeNormal2D();
		const float Into = FVector::DotProduct(Acceleration, Normal);
		if (Into >= 0.f)
		{
			return Acceleration;
		}
		const FVector Along = Acceleration - Normal * Into;
		return Along.SizeSquared() >= FMath::Square(MinAlongWallShare) * Acceleration.SizeSquared() ? Along : Acceleration;
	}

	/**
	 * Lean angle (radians, about Up x WallNormal, Z up) that moves a point NeededCm further out of a wall along the wall's horizontal
	 * normal, turning it about a pivot at PivotToPoint below/behind it. Clamped to 0..MaxAngle; 0 when nothing is needed.
	 */
	inline float LeanAwayFromWall(const FVector& PivotToPoint, const FVector& WallNormal, float NeededCm, float MaxAngle)
	{
		const FVector Normal = WallNormal.GetSafeNormal2D();
		if (NeededCm <= 0.f || Normal.IsNearlyZero())
		{
			return 0.f;
		}
		const double Up = PivotToPoint.Z;
		const double Out = FVector::DotProduct(PivotToPoint, Normal);
		const double Radius = FMath::Sqrt(Up * Up + Out * Out);
		if (Radius < UE_KINDA_SMALL_NUMBER)
		{
			return 0.f;
		}
		const double Angle = FMath::Asin(FMath::Clamp((Out + NeededCm) / Radius, -1.0, 1.0)) - FMath::Atan2(Out, Up);
		return FMath::Clamp(static_cast<float>(Angle), 0.f, MaxAngle);
	}

	/**
	 * Rotation about the root of a hanging limb (hip) that moves its joint JointNeed and its end EndNeed cm out along the wall's horizontal
	 * normal, whichever needs the larger turn. The bend stays as it is, so a nearly straight leg cannot flip its knee.
	 */
	inline FQuat SwingOutOfWall(const FVector& RootToJoint, const FVector& RootToEnd, const FVector& WallNormal, float JointNeed, float EndNeed)
	{
		const FVector Normal = WallNormal.GetSafeNormal2D();
		const FVector Axis = FVector::CrossProduct(RootToEnd, Normal).GetSafeNormal();
		if (Axis.IsNearlyZero())
		{
			return FQuat::Identity;
		}
		auto Turn = [&Axis, &Normal](const FVector& Arm, float Need)
		{
			const double Radius = (Arm - Axis * FVector::DotProduct(Arm, Axis)).Size();
			if (Need <= 0.f || Radius <= 1.0)
			{
				return 0.0;
			}
			const double Out = FVector::DotProduct(Arm, Normal);
			return FMath::Asin(FMath::Clamp((Out + Need) / Radius, -1.0, 1.0)) - FMath::Asin(FMath::Clamp(Out / Radius, -1.0, 1.0));
		};
		return FQuat(Axis, FMath::Max(Turn(RootToJoint, JointNeed), Turn(RootToEnd, EndNeed)));
	}

	/** Seconds until a capsule of Radius at Center reaches the wall moving at Velocity; UE_BIG_NUMBER when it is not closing in. */
	inline float SecondsToWall(const FVector& Center, const FVector& Velocity, const FVector& WallPoint, const FVector& WallNormal, float Radius)
	{
		const FVector Normal = WallNormal.GetSafeNormal2D();
		const double Closing = -FVector::DotProduct(Velocity, Normal);
		if (Closing <= UE_KINDA_SMALL_NUMBER)
		{
			return UE_BIG_NUMBER;
		}
		return static_cast<float>(FMath::Max(0.0, FVector::DotProduct(Center - WallPoint, Normal) - Radius) / Closing);
	}

	/** 0 at an impact, 1 at PeakSeconds after it, then fading out (x e^(1 - x)): a body that gives under the hit and comes back. */
	inline float ImpactBump(float Seconds, float PeakSeconds)
	{
		if (Seconds < 0.f || PeakSeconds <= 0.f)
		{
			return 0.f;
		}
		const float X = Seconds / PeakSeconds;
		return X * FMath::Exp(1.f - X);
	}

	/** Where a hand touches a wall: the shoulder projected onto it, DropCm lower, InwardCm towards the body's centre along the wall, OffCm out. */
	inline FVector WallTouchPoint(const FVector& Shoulder, const FVector& BodyCenter, const FVector& WallPoint, const FVector& WallNormal,
		float OffCm, float DropCm, float InwardCm)
	{
		const FVector Normal = WallNormal.GetSafeNormal2D();
		FVector Inward = BodyCenter - Shoulder;
		Inward -= Normal * FVector::DotProduct(Inward, Normal);
		Inward.Z = 0.0;
		const FVector OnWall = Shoulder - Normal * FVector::DotProduct(Shoulder - WallPoint, Normal);
		return OnWall + Normal * OffCm - FVector::UpVector * DropCm + Inward.GetSafeNormal() * InwardCm;
	}

	/** Rotation that turns the bone's PalmAxis onto -WallNormal (flat on the wall) and its FingerAxis as close to Fingers as that allows. */
	inline FQuat PalmOnWall(const FVector& PalmAxis, const FVector& FingerAxis, const FVector& WallNormal, const FVector& Fingers)
	{
		const FQuat Bone = FRotationMatrix::MakeFromYX(PalmAxis, FingerAxis).ToQuat();
		const FQuat Wall = FRotationMatrix::MakeFromYX(-WallNormal, Fingers).ToQuat();
		return Wall * Bone.Inverse();
	}

	/**
	 * Waist twist (degrees, chest minus hips) kept as it is up to KneeDegrees and eased towards MaxDegrees beyond it, never past it,
	 * so a limited twist has no corner when it starts.
	 */
	inline float LimitTwist(float TwistDegrees, float KneeDegrees, float MaxDegrees)
	{
		const float Size = FMath::Abs(TwistDegrees);
		const float Room = MaxDegrees - KneeDegrees;
		if (Room <= 0.f)
		{
			return FMath::Sign(TwistDegrees) * FMath::Min(Size, FMath::Max(MaxDegrees, 0.f));
		}
		if (Size <= KneeDegrees)
		{
			return TwistDegrees;
		}
		const float Tanh = 1.f - 2.f / (FMath::Exp(2.f * (Size - KneeDegrees) / Room) + 1.f);
		return FMath::Sign(TwistDegrees) * (KneeDegrees + Room * Tanh);
	}

	/** Seconds of crouched stillness before the next idle break; Alpha in 0..1 picks the point in MinSeconds..MaxSeconds. */
	inline float IdleBreakDelay(float MinSeconds, float MaxSeconds, float Alpha)
	{
		return FMath::Lerp(MinSeconds, FMath::Max(MinSeconds, MaxSeconds), FMath::Clamp(Alpha, 0.f, 1.f));
	}
}
