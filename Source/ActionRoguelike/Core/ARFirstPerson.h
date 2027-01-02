// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** First-person camera rules, kept free of engine objects so tests can check them. */
namespace ARFirstPerson
{
	/** A body that moves farther than this (cm) in one frame was put there: nothing to smooth. */
	constexpr double TeleportCm = 300.0;

	/** Where the eyes are from the joint between neck and head. The head turns fully with the view but nods half: nodding all the way swings the eyes into the chest. */
	inline FVector EyeOffset(const FRotator& View, double Forward, double Up)
	{
		return FRotator(FRotator::NormalizeAxis(View.Pitch) * 0.5, View.Yaw, 0.0).RotateVector(FVector(Forward, 0.0, Up));
	}

	/**
	 * Critically damped spring: Value goes to Target and keeps a Speed of its own, so nothing hits it in one frame. Target is where the target is
	 * at the end of the frame, TargetSpeed how fast it got there. The exact solution, so the frame rate does not matter.
	 */
	template <typename T>
	void SpringTo(T& Value, T& Speed, const T& Target, const T& TargetSpeed, double Stiffness, double DeltaTime)
	{
		const T Away = Value - (Target - TargetSpeed * DeltaTime);
		const T Push = (Speed - TargetSpeed + Away * Stiffness) * DeltaTime;
		const double Decay = FMath::Exp(-Stiffness * DeltaTime);
		Value = Target + (Away + Push) * Decay;
		Speed = TargetSpeed + (Speed - TargetSpeed - Push * Stiffness) * Decay;
	}

	/** How far (cm) the eyes should be back from a wall HeadToWall in front of the head: right at it they would see nothing else. Sets in slowly as the wall comes nearer. */
	inline double BackFromWall(double HeadToWall, double EyeForward)
	{
		constexpr double Room = 30.0;
		constexpr double Ease = 80.0;
		constexpr double Farthest = 25.0;
		const double Eyes = HeadToWall - EyeForward;
		const double Wanted = Room + FMath::Square(FMath::Max(Eyes - Room + Ease, 0.0)) / (4.0 * Ease);
		return Eyes < Room + Ease ? FMath::Clamp(Wanted - Eyes, 0.0, Farthest) : 0.0;
	}

	/** Keeps BackFromWall from jumping where a wall begins or ends. */
	struct FRoomToWall
	{
		double Update(double Wanted, float DeltaTime)
		{
			constexpr double Stiffness = 12.0;
			if (DeltaTime > 0.f)
			{
				const double Rate = Wanted > 0.0 && LastWanted > 0.0 ? (Wanted - LastWanted) / DeltaTime : 0.0;
				LastWanted = Wanted;
				SpringTo(Back, Speed, Wanted, Rate, Stiffness, DeltaTime);
			}
			return Back;
		}

	private:
		double Back = 0.0;
		double Speed = 0.0;
		double LastWanted = 0.0;
	};

	/** 0 to 1 over the switch, slow at both ends. */
	inline float SwitchShare(float Blend)
	{
		return FMath::SmoothStep(0.f, 1.f, Blend);
	}

	/** How far (degrees) the head leans to the right over the chest, for a body that faces Forward. */
	inline double SideLean(const FVector& Chest, const FVector& Head, const FVector& Forward)
	{
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
		return FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp((Head - Chest).GetSafeNormal() | Right, -1.0, 1.0)));
	}

	/** Tilts the view by a share of the body's lean. The clips lean with every stride and into a vault, so the view does it in step with them. */
	struct FTilt
	{
		double Update(double Lean, bool bInMove, float DeltaTime)
		{
			constexpr double FootShare = 0.1;
			constexpr double MoveShare = 0.3;
			constexpr double MostDegrees = 12.0;
			constexpr double Stiffness = 14.0;
			constexpr double ChangeRate = 5.0;
			if (DeltaTime > 0.f)
			{
				InMove = FMath::Lerp(bInMove ? 1.0 : 0.0, InMove, FMath::Exp(-ChangeRate * DeltaTime));
				const double Wanted = MostDegrees * FMath::Tanh(Lean * FMath::Lerp(FootShare, MoveShare, InMove) / MostDegrees);
				SpringTo(Degrees, Speed, Wanted, 0.0, Stiffness, DeltaTime);
			}
			return Degrees;
		}

	private:
		double Degrees = 0.0;
		double Speed = 0.0;
		double InMove = 0.0;
	};

	/** How far (degrees) the head leans forward over the chest, for a body that faces Forward. */
	inline double ForwardLean(const FVector& Chest, const FVector& Head, const FVector& Forward)
	{
		const FVector Neck = Head - Chest;
		return FMath::RadiansToDegrees(FMath::Atan2(Neck | Forward, Neck.Z));
	}

	/**
	 * Nods the view by a share of how much farther than usual the body leans forward: it bows at a landing and over a fence and comes back up by
	 * itself. In the air the view follows the jump instead, up and then down. Running barely shows, or every step would rock the picture.
	 */
	struct FNod
	{
		/** In degrees, up is positive. RiseSpeed: cm/s. */
		double Update(double Lean, double RiseSpeed, bool bInMove, bool bInAir, bool bLevel, float DeltaTime)
		{
			constexpr double FootShare = 0.1;
			constexpr double LooseShare = 1.0;
			constexpr double SmallLean = 15.0;
			constexpr double UsualRate = 1.5;
			constexpr double LoosenRate = 8.0;
			constexpr double SettleRate = 2.5;
			constexpr double AirDegrees = 10.0;
			constexpr double AirSpeed = 400.0;
			constexpr double MostDegrees = 12.0;
			constexpr double MostTurnRate = 90.0;
			constexpr double Stiffness = 16.0;
			if (!bKnowsUsual)
			{
				bKnowsUsual = true;
				Usual = Lean;
			}
			if (DeltaTime > 0.f)
			{
				const bool bLoose = bInMove || bInAir;
				Usual = FMath::Lerp(Lean, Usual, FMath::Exp(-UsualRate * DeltaTime));
				Loose = FMath::Lerp(bLoose ? 1.0 : 0.0, Loose, FMath::Exp(-(bLoose ? LoosenRate : SettleRate) * DeltaTime));
				InAir = FMath::Lerp(bInAir ? 1.0 : 0.0, InAir, FMath::Exp(-LoosenRate * DeltaTime));
				const double More = Lean - Usual;
				const double Bow = FMath::Lerp(FootShare, LooseShare, Loose) * More * FMath::Abs(More) / (FMath::Abs(More) + SmallLean);
				const double Wanted = FMath::Lerp(-Bow, AirDegrees * FMath::Tanh(RiseSpeed / AirSpeed), InAir);
				Aim = FMath::FInterpConstantTo(Aim, bLevel ? 0.0 : MostDegrees * FMath::Tanh(Wanted / MostDegrees), DeltaTime, MostTurnRate);
				SpringTo(Degrees, Speed, Aim, 0.0, Stiffness, DeltaTime);
			}
			return Degrees;
		}

	private:
		double Degrees = 0.0;
		double Speed = 0.0;
		double Aim = 0.0;
		double Usual = 0.0;
		double Loose = 0.0;
		double InAir = 0.0;
		bool bKnowsUsual = false;
	};

	/** A hand seen from the eyes (forward, outward, up): where the wrist is (cm), where the fingers point and where the back of the hand faces. */
	struct FSeenHand
	{
		FVector Wrist;
		FVector Fingers;
		FVector Back;
	};

	/**
	 * Takes the swing of a hand in any direction of running to the one of a run straight ahead. Sideways the clips hold one hand in front and swing it little,
	 * which would leave it standing still in the picture.
	 */
	struct FHandSwing
	{
		static constexpr double AheadMiddleCm = -17.0;
		static constexpr double AheadSpreadCm = 18.0;
		double MiddleCm = AheadMiddleCm;
		double SpreadCm = AheadSpreadCm;

		/** ClipX: how far in front of the eyes the clip has the wrist (cm). Returns how far that is in front of the middle of the swing. */
		double Update(double ClipX, double DeltaSeconds)
		{
			constexpr double FollowSpeed = 1.0;
			constexpr double MostShiftCm = 5.0;
			constexpr double MostScale = 2.0;
			const double Share = FMath::Min(FollowSpeed * DeltaSeconds, 1.0);
			MiddleCm += (ClipX - MiddleCm) * Share;
			SpreadCm += (FMath::Abs(ClipX - MiddleCm) - SpreadCm) * Share;
			const double Scale = FMath::Clamp(AheadSpreadCm / FMath::Max(SpreadCm, 1.0), 1.0, MostScale);
			return (ClipX - MiddleCm) * Scale + FMath::Clamp(MiddleCm - AheadMiddleCm, -MostShiftCm, MostShiftCm);
		}
	};

	/** How far (0 to 1) a running hand has swung up into the picture. FromMiddle is how far the clip has its wrist in front of the middle of its swing (cm). */
	inline double RunSwing(double FromMiddle)
	{
		constexpr double BackCm = -48.0;
		constexpr double FrontCm = 27.0;
		// Cubed: the hands of the clips linger in front.
		const double Swing = FMath::Cube(FMath::Clamp((FromMiddle - BackCm) / (FrontCm - BackCm), 0.0, 1.0));
		// Eases into the top instead of stopping dead there.
		return Swing + (1.0 - Swing) * FMath::Pow(Swing, 5.0);
	}

	/** The same in the air, where only the hand in front of the other comes up: two hands held out look like leaning on nothing. A fast fall (cm/s) brings both up for the landing. */
	inline double AirSwing(double ClipX, double OtherClipX, double FallSpeed)
	{
		const double Leads = FMath::SmoothStep(-4.0, 16.0, ClipX - OtherClipX) * FMath::SmoothStep(-36.0, 0.0, ClipX);
		return FMath::Max(Leads, 0.55 * FMath::SmoothStep(350.0, 525.0, FallSpeed));
	}

	/**
	 * How a running or jumping hand is held to be seen: it flicks up from below the picture with each Swing and is gone again. Trail is the swing a moment ago:
	 * the fingers come after the wrist, and the wrist goes out of the picture further outside than it came in. Sway (-1 to 1 each: turn, aside, up) tells one
	 * swing from the next. The back of the hand faces the eyes: seen from the side, the thumb and the first finger look like a claw.
	 */
	inline FSeenHand HandInView(double Swing, double Trail, double InAir, const FVector& Sway)
	{
		const FVector RunLow(-5.0, 24.0, -58.0);
		const FVector RunHigh(28.0, 17.0, -16.5);
		const FVector AirLow(12.0, 26.0, -39.0);
		const FVector AirHigh(26.0, 22.0, -11.0);
		const FVector LowFingers(0.66, -0.4, 0.64);
		const FVector HighFingers(0.55, -0.6, 0.58);
		const FVector MostBack(-0.62, -0.3, 0.7);
		const double Late = FMath::Clamp(Trail - 0.6, -0.3, 0.3);
		const FVector Arc(0.0, 8.0 * Late, -36.0 * FMath::Square(Late));
		const FVector Aside(0.0, Sway.Y, Sway.Z);
		const FVector Fingers = (FMath::Lerp(LowFingers, HighFingers, Trail) + Aside * 0.25).GetSafeNormal();
		const double TurnDegrees = FMath::Lerp(18.0 + 10.0 * FMath::SmoothStep(0.45, 0.85, Trail), 10.0, InAir) + 12.0 * Sway.X;
		const FVector Back = FQuat(Fingers, -FMath::DegreesToRadians(TurnDegrees)).RotateVector(FVector::VectorPlaneProject(MostBack, Fingers).GetSafeNormal());
		const FVector Wrist = FMath::Lerp(FMath::Lerp(RunLow, RunHigh + Arc, Swing), FMath::Lerp(AirLow, AirHigh, Swing), InAir);
		return {Wrist + Aside * 3.0, Fingers, Back};
	}

	enum class ERide : uint8
	{
		/** Walks or stands, with nothing else going on. */
		OnFoot,
		/** In the air, in a move, in a slide. */
		InMove,
		/** Swings on a bar: the head flies to and fro and the eyes only trail it. */
		OnBar,
		/** Climbs holds: the raised arms lift the shoulders around the eyes within a few frames. */
		OnHolds,
	};

	/**
	 * Follows the head without its bobbing, as two parts. The feet carry the view: rigidly along the ground, softly over stairs. The head over the
	 * feet moves it only slowly: the clips duck the head by 40 cm at the start of a run. One spring for both either floats up after the last stair
	 * or bobs. In the air, in moves and while the stance changes both follow closely.
	 */
	struct FSteadyHead
	{
		/** Tall: height (cm) of the stance. */
		FVector Update(const FVector& Head, const FVector& Feet, double Tall, ERide Ride, float DeltaTime)
		{
			const bool bOnFoot = Ride == ERide::OnFoot;
			const bool bSwings = Ride == ERide::OnBar;
			constexpr double CloseStiffness = 12.0;
			constexpr double StairStiffness = 6.0;
			constexpr double BobStiffness = 2.5;
			constexpr double SwingStiffness = 10.0;
			constexpr double RiseStiffness = 16.0;
			constexpr double ChangeRate = 5.0;
			constexpr double ClimbRate = 10.0;
			constexpr double TakeOffShare = 0.3;
			constexpr double BobCm = 6.0;
			constexpr double SunkCm = 15.0;
			constexpr double RiseFromCm = 2.0;
			constexpr double RiseFullCm = 10.0;
			// Some clips throw the head by 15 cm in two frames (cm/s²).
			constexpr double MostHeadPush = 10000.0;

			const FVector Neck = Head - Feet;
			const FVector FeetMove = Feet - LastFeet;
			const FVector NeckMove = Neck - LastNeck;
			const bool bNewStance = Tall != LastTall;
			LastFeet = Feet;
			LastNeck = Neck;
			LastTall = Tall;
			if (!bFollows || FeetMove.SizeSquared() > FMath::Square(TeleportCm))
			{
				bFollows = true;
				bKnowsSpeed = false;
				FeetView = Feet;
				NeckView = Neck;
				NeckSpeed = FVector::ZeroVector;
				NeckRate = FVector::ZeroVector;
				return Head;
			}
			if (DeltaTime <= 0.f)
			{
				return FeetView + NeckView;
			}

			const double Keep = FMath::Exp(-ChangeRate * DeltaTime);
			InMove = bOnFoot ? (bNewStance ? 1.0 : InMove * Keep) : 1.0 - (1.0 - InMove) * Keep;

			const FVector NewFeetSpeed = FeetMove / DeltaTime;
			FVector Along = NewFeetSpeed;
			// The capsule takes a stair in one frame.
			ClimbSpeed = bOnFoot ? FMath::Lerp(NewFeetSpeed.Z, ClimbSpeed, FMath::Exp(-ClimbRate * DeltaTime)) : 0.0;
			if (bOnFoot)
			{
				Along.Z = ClimbSpeed;
			}
			if (!bKnowsSpeed)
			{
				bKnowsSpeed = true;
				FeetViewSpeed = Along;
			}
			else if (bWasOnFoot && bOnFoot)
			{
				FeetViewSpeed += FVector(NewFeetSpeed.X - FeetSpeed.X, NewFeetSpeed.Y - FeetSpeed.Y, 0.0) * (1.0 - InMove);
			}
			else if (bWasOnFoot)
			{
				// Left behind by the whole take-off, the eyes would sink into the raised shoulders.
				FeetViewSpeed.Z += FMath::Max(NewFeetSpeed.Z, 0.0) * TakeOffShare;
			}
			FeetSpeed = NewFeetSpeed;
			bWasOnFoot = bOnFoot;
			SpringTo(FeetView, FeetViewSpeed, Feet, Along, FMath::Lerp(StairStiffness, CloseStiffness, InMove), DeltaTime);

			// Eyes that stay below the head end up between the shoulders; above it they are only tall.
			const double Below = Neck.Z - NeckView.Z;
			const double Sunk = FMath::GetMappedRangeValueClamped(FVector2D(BobCm, SunkCm), FVector2D(0.0, 1.0), Below);
			const double Lift = Ride != ERide::OnHolds ? 0.0 : InMove * FMath::GetMappedRangeValueClamped(FVector2D(RiseFromCm, RiseFullCm), FVector2D(0.0, 1.0), Below);
			NeckRate = FMath::VInterpConstantTo(NeckRate, NeckMove / DeltaTime, DeltaTime, MostHeadPush);
			const double Stiffness = bSwings ? SwingStiffness : FMath::Lerp(BobStiffness, CloseStiffness, FMath::Max(InMove, Sunk));
			const FVector Rate = bSwings ? FVector::ZeroVector : NeckRate * InMove;
			double Height = NeckView.Z;
			double Rise = NeckSpeed.Z;
			SpringTo(NeckView, NeckSpeed, Neck, Rate, Stiffness, DeltaTime);
			SpringTo(Height, Rise, Neck.Z, Rate.Z, FMath::Lerp(Stiffness, RiseStiffness, Lift), DeltaTime);
			NeckView.Z = Height;
			NeckSpeed.Z = Rise;
			return FeetView + NeckView;
		}

	private:
		FVector FeetView = FVector::ZeroVector;
		FVector FeetViewSpeed = FVector::ZeroVector;
		FVector NeckView = FVector::ZeroVector;
		FVector NeckSpeed = FVector::ZeroVector;
		FVector NeckRate = FVector::ZeroVector;
		FVector LastFeet = FVector::ZeroVector;
		FVector LastNeck = FVector::ZeroVector;
		FVector FeetSpeed = FVector::ZeroVector;
		double LastTall = 0.0;
		double ClimbSpeed = 0.0;
		double InMove = 0.0;
		bool bFollows = false;
		bool bKnowsSpeed = false;
		bool bWasOnFoot = false;
	};
}
