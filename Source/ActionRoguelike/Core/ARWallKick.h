// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Core/ARLedgeHang.h"
#include "CoreMinimal.h"

/** A body that reaches a wall in a jump kicks it with one foot and so gets to a ledge that the jump alone does not reach (ADR-83). Centimetres and seconds. */
namespace ARWallKick
{
	/** From the wall to the body when its foot takes the wall: farther the leg does not reach, nearer there is no room to brake in. */
	constexpr double ContactDistance = 75.0;
	constexpr double MinContactDistance = 55.0;
	/** The leg swings to the wall in this time; with less than the second the foot would shoot there. */
	constexpr double LeadSeconds = 0.17;
	constexpr double MinLeadSeconds = 0.08;
	constexpr double PushSeconds = 0.15;
	/** Hardly harder than off the floor: the jump has 420. */
	constexpr double MaxPushSpeed = 450.0;
	/** How fast the clip's body rises as its first hand takes the edge. */
	constexpr double SpeedAtTouch = 250.0;

	/** When the foot takes the wall in the clip (s). */
	constexpr double ClipContactTime = 0.6;
	/** How far the hips are behind the feet at that moment. */
	constexpr double HipsBehindFeet = 9.0;
	/** Where the foot steps in the clip, under the edge, and how high above the body's feet a leg gets. */
	constexpr double StepBelowLedge = 212.0;
	constexpr double HighestStep = 65.0;
	/** From the ball joint of a foot flat on the wall to the wall. */
	constexpr double BallToWall = 6.0;

	/** LedgeHeight is from the floor the body jumped from: a lower ledge needs no kick. */
	inline bool IsKickHeight(double LedgeHeight)
	{
		return LedgeHeight > ARMoveNeeds::Hang.MaxHeight && LedgeHeight <= ARMoveNeeds::WallRun.MaxHeight;
	}

	/** The way of the feet of a body from the air over the wall to where its first hand takes the edge. It is planned for the hips: in a jump the legs are drawn up and ahead of them. */
	struct FPath
	{
		FVector From = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FVector To = FVector::ZeroVector;
		FVector Inward = FVector::ForwardVector;
		double Gravity = 0.0;
		/** How much farther (cm) the hips are behind the feet at From than at the wall: they catch up on the way there. */
		double Lag = 0.0;
		/** How much farther (cm) the feet hang under the hips at To than at From: the legs stretch as they push. */
		double Stretch = 0.0;
		/** When the foot takes the wall, how fast the body rises once it has pushed off, and when the hand has the edge. */
		double Contact = 0.0;
		double PushSpeed = 0.0;
		double Seconds = 0.0;
	};

	/** Along the wall's normal the body brakes as fast as its speed asks for, along the wall it takes the whole way. */
	inline FVector Position(const FPath& Path, double Time)
	{
		const FVector Up = FVector::UpVector;
		const auto Ease = [](double Share) { return FMath::CubicInterp(0.0, 0.0, 1.0, 0.0, FMath::Min(Share, 1.0)); };
		const auto Flies = [&](double Seconds)
		{
			return Path.From + Path.Velocity * Seconds - Up * (0.5 * Path.Gravity * Seconds * Seconds) - Path.Inward * (Path.Lag * Ease(Seconds / Path.Contact));
		};
		if (Time <= Path.Contact)
		{
			return Flies(Time);
		}
		const FVector AtWall = Flies(Path.Contact);
		const FVector Way = Path.To - AtWall;
		const FVector Beside = ARLedgeHang::Rightward(Path.Inward);
		const double Since = Time - Path.Contact;
		const double Left = Path.Seconds - Path.Contact;
		const auto Along = [&](const FVector& Axis, double Seconds)
		{
			return FMath::CubicInterp(0.0, FVector::DotProduct(Path.Velocity, Axis) * Seconds, FVector::DotProduct(Way, Axis), 0.0, FMath::Min(Since / Seconds, 1.0));
		};
		const double Closing = FMath::Max(FVector::DotProduct(Path.Velocity, Path.Inward), 1.0);
		const double Brake = FMath::Clamp(2.0 * FVector::DotProduct(Way, Path.Inward) / Closing, 0.01, Left);

		const double Falls = Path.Velocity.Z - Path.Gravity * Path.Contact;
		const double Pushes = FMath::Min(Since, PushSeconds);
		double Rise = Falls * Pushes + (Path.PushSpeed - Falls) * Pushes * Pushes / (2.0 * PushSeconds);
		if (Since > PushSeconds)
		{
			const double Free = Since - PushSeconds;
			Rise += Path.PushSpeed * Free - 0.5 * Path.Gravity * Free * Free;
		}
		Rise -= Path.Stretch * Ease(Since / Left);
		return AtWall + Path.Inward * Along(Path.Inward, Brake) + Beside * Along(Beside, Left) + Up * Rise;
	}

	/** From where the feet are now to To; unset while the wall is too far or already too near, and when the jump gets there alone or no kick is strong enough. */
	inline TOptional<FPath> Plan(const FVector& From, const FVector& Velocity, double Gravity, const FVector& To, const FVector& Inward, double Lag, double Stretch)
	{
		const double Closing = FVector::DotProduct(Velocity, Inward);
		const double Distance = FVector::DotProduct(To - From, Inward) + ARLedgeHang::WallDistance + ARLedgeHang::WallRunInAfterTouch + Lag;
		if (Closing < ARMoveNeeds::WallRun.MinSpeed * ARLedgeHang::WallRunFacing || Distance < MinContactDistance + Closing * MinLeadSeconds
			|| Distance > ContactDistance + Closing * LeadSeconds)
		{
			return {};
		}
		FPath Path{From, Velocity, To, Inward, Gravity, Lag, Stretch};
		Path.Contact = FMath::Max((Distance - ContactDistance) / Closing, MinLeadSeconds);
		const double Falls = Velocity.Z - Gravity * Path.Contact;
		const double Rise = To.Z - From.Z + Stretch - Velocity.Z * Path.Contact + 0.5 * Gravity * Path.Contact * Path.Contact;
		// Rise = (Falls + Push) / 2 * PushSeconds + (Push^2 - SpeedAtTouch^2) / (2 Gravity), solved for Push.
		const double Half = 0.5 * Gravity * PushSeconds;
		const double Root = Half * Half + SpeedAtTouch * SpeedAtTouch + 2.0 * Gravity * Rise - 2.0 * Half * Falls;
		Path.PushSpeed = Root > 0.0 ? FMath::Sqrt(Root) - Half : 0.0;
		Path.Seconds = Path.Contact + PushSeconds + (Path.PushSpeed - SpeedAtTouch) / Gravity;
		return Path.PushSpeed >= SpeedAtTouch && Path.PushSpeed <= MaxPushSpeed ? Path : TOptional<FPath>();
	}

	/** Where the foot steps above the feet of the body, for a body that gets to the wall at FeetZ. */
	inline double StepHeight(double LedgeZ, double FeetZ)
	{
		return FMath::Min(LedgeZ - StepBelowLedge - FeetZ, HighestStep);
	}
}
