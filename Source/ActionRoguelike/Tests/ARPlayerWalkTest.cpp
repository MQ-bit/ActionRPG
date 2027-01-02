// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AbilitySystemComponent.h"
#include "Character/ARCharacterMovementComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Core/ARCamera.h"
#include "Core/ARMovement.h"
#include "Core/ARTurnSteps.h"
#include "GAS/ARGameplayTags.h"
#include "Engine/World.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Throw/ARThrowComponent.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementJumpLegsTest, "ActionRoguelike.Movement.JumpLegs", AR_TEST_FLAGS)
bool FARMovementJumpLegsTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	TestFalse(TEXT("feet level in a run: the right foot has less far to go"), JumpsWithLeftAhead(0.0, RunJumpLead));
	TestTrue(TEXT("feet level in a walk: the left foot has"), JumpsWithLeftAhead(0.0, WalkJumpLead));
	for (const FJumpLead& Lead : {RunJumpLead, WalkJumpLead})
	{
		TestTrue(TEXT("left foot far in front: stays in front"), JumpsWithLeftAhead(80.0, Lead));
		TestFalse(TEXT("right foot far in front: stays in front"), JumpsWithLeftAhead(-80.0, Lead));
		for (double Gap = -120.0; Gap <= 150.0; Gap += 15.0)
		{
			const double ToLeft = FMath::Abs(Lead.LeftCm - Gap);
			const double ToRight = FMath::Abs(-Lead.RightCm - Gap);
			TestEqual(FString::Printf(TEXT("gap %.0f cm: the nearer spread"), Gap), JumpsWithLeftAhead(Gap, Lead), ToLeft < ToRight);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementLandingRollTest, "ActionRoguelike.Movement.LandingRoll", AR_TEST_FLAGS)
bool FARMovementLandingRollTest::RunTest(const FString& Parameters)
{
	using ARMovement::RollsOnLanding;
	const FVector Ahead = FVector::ForwardVector;
	const FVector Falling(300.0, 0.0, -900.0);
	const auto Turned = [](double Degrees) { return FRotator(0.0, Degrees, 0.0).Vector(); };
	TestTrue(TEXT("walks off a roof with the key held: rolls"), RollsOnLanding(Falling, Ahead, Ahead));
	TestFalse(TEXT("key let go: lands"), RollsOnLanding(Falling, FVector::ZeroVector, Ahead));
	TestFalse(TEXT("straight down with the key held: nothing to roll with"), RollsOnLanding(FVector(100.0, 0.0, -900.0), Ahead, Ahead));
	TestTrue(TEXT("steered a little aside: rolls"), RollsOnLanding(Falling, Turned(40.0), Ahead));
	TestFalse(TEXT("steered away: lands"), RollsOnLanding(Falling, Turned(50.0), Ahead));
	TestFalse(TEXT("carried sideways: lands"), RollsOnLanding(Turned(50.0) * 400.0, Ahead, Ahead));
	TestFalse(TEXT("carried backwards: lands"), RollsOnLanding(-Falling, Ahead, Ahead));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementCrouchSolesTest, "ActionRoguelike.Movement.CrouchSoles", AR_TEST_FLAGS)
bool FARMovementCrouchSolesTest::RunTest(const FString& Parameters)
{
	using ARMovement::CrouchSoleHeight;
	for (const double Planted : {-15.0, -5.7, -3.0, 0.0, 2.7})
	{
		TestEqual(FString::Printf(TEXT("planted at %.1f cm: on the floor"), Planted), CrouchSoleHeight(Planted), 0.0);
	}
	for (const double Swung : {8.0, 15.0})
	{
		TestEqual(FString::Printf(TEXT("swung at %.0f cm: left alone"), Swung), CrouchSoleHeight(Swung), Swung);
	}
	for (double Height = -20.0; Height < 15.0; Height += 0.1)
	{
		const double Rise = CrouchSoleHeight(Height + 0.1) - CrouchSoleHeight(Height);
		TestTrue(FString::Printf(TEXT("%.1f cm: no jump and no turning back"), Height), Rise > -1e-6 && Rise < 0.21);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementJumpLiftTest, "ActionRoguelike.Movement.JumpLift", AR_TEST_FLAGS)
bool FARMovementJumpLiftTest::RunTest(const FString& Parameters)
{
	constexpr double TakeoffSpeed = 425.0;
	constexpr double Gravity = 980.0;
	constexpr double Seconds = 0.33;
	const auto FeetAt = [=](double Lift) { return (TakeoffSpeed + Lift - Gravity * Seconds / 2.0) * Seconds; };
	const double Reach = FeetAt(0.0);
	const auto Lift = [=](double Height) { return ARMovement::JumpLift(Height, Seconds, TakeoffSpeed, Gravity); };
	TestEqual(TEXT("a jump that clears the top stays as it is"), Lift(Reach - 10.0), 0.0);
	TestTrue(TEXT("a little short: the feet come in over the top"), FeetAt(Lift(Reach + 20.0)) > Reach + 20.0);
	TestEqual(TEXT("far short: the hands catch it"), Lift(Reach + 45.0), 0.0);
	TestEqual(TEXT("a rising body is caught where it is"), ARMovement::CatchHeight(20.0, 150.0), 20.0);
	TestEqual(TEXT("a falling one lower down"), ARMovement::CatchHeight(20.0, -150.0), 50.0);
	TestEqual(TEXT("a high top stays what it is"), ARMovement::CatchHeight(90.0, -400.0), 90.0);
	TestEqual(TEXT("too near to rise that fast"), ARMovement::JumpLift(60.0, 0.1, TakeoffSpeed, Gravity), 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementGroundSpeedTest, "ActionRoguelike.Movement.GroundSpeed", AR_TEST_FLAGS)
bool FARMovementGroundSpeedTest::RunTest(const FString& Parameters)
{
	auto Speed = [](bool bWalk, bool bSprint, bool bAllowed) { return ARMovement::GroundSpeed(bWalk, bSprint, bAllowed, 300.f, 450.f, 650.f); };
	TestEqual(TEXT("nothing held: jog"), Speed(false, false, true), 450.f);
	TestEqual(TEXT("walk held: walk"), Speed(true, false, true), 300.f);
	TestEqual(TEXT("sprint held: sprint"), Speed(false, true, true), 650.f);
	TestEqual(TEXT("both held: sprint wins"), Speed(true, true, true), 650.f);
	TestEqual(TEXT("sprint not allowed: jog"), Speed(false, true, false), 450.f);
	TestEqual(TEXT("sprint not allowed, walk held: walk"), Speed(true, true, false), 300.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementWallPushTest, "ActionRoguelike.Movement.WallPush", AR_TEST_FLAGS)
bool FARMovementWallPushTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	const FVector WallFacingMinusX(-1.f, 0.f, 0.f);
	const FVector Straight(1.f, 0.f, 0.f);
	TestTrue(TEXT("straight into the wall: unchanged"), WithoutPushIntoWall(Straight, WallFacingMinusX).Equals(Straight));
	const FVector TenDegrees(0.985f, 0.174f, 0.f);
	TestTrue(TEXT("10 degrees off straight: unchanged"), WithoutPushIntoWall(TenDegrees, WallFacingMinusX).Equals(TenDegrees));
	TestTrue(TEXT("at 30 degrees to the wall's normal: only the part along the wall stays"),
		WithoutPushIntoWall(FVector(0.866f, 0.5f, 0.f), WallFacingMinusX).Equals(FVector(0.f, 0.5f, 0.f), 0.001f));
	TestTrue(TEXT("away from the wall: unchanged"), WithoutPushIntoWall(FVector(-1.f, 0.3f, 0.f), WallFacingMinusX).Equals(FVector(-1.f, 0.3f, 0.f)));
	TestTrue(TEXT("along the wall: unchanged"), WithoutPushIntoWall(FVector(0.f, 1.f, 0.f), WallFacingMinusX).Equals(FVector(0.f, 1.f, 0.f)));
	TestTrue(TEXT("a tilted normal counts only horizontally"),
		WithoutPushIntoWall(FVector(0.866f, 0.5f, 0.f), FVector(-0.6f, 0.f, 0.8f)).Equals(FVector(0.f, 0.5f, 0.f), 0.001f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementWallLeanTest, "ActionRoguelike.Movement.WallLean", AR_TEST_FLAGS)
bool FARMovementWallLeanTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	const FVector WallFacingMinusX(-1.f, 0.f, 0.f);
	const float Max = FMath::DegreesToRadians(35.f);
	auto Moved = [&](const FVector& Point, float Angle)
	{
		const FVector Axis = FVector::CrossProduct(FVector::UpVector, WallFacingMinusX).GetSafeNormal();
		return FVector::DotProduct(FQuat(Axis, Angle).RotateVector(Point) - Point, WallFacingMinusX);
	};
	const FVector Upright(0.f, 0.f, 60.f);
	TestEqual(TEXT("nothing needed: no lean"), LeanAwayFromWall(Upright, WallFacingMinusX, 0.f, Max), 0.f);
	const float Small = LeanAwayFromWall(Upright, WallFacingMinusX, 10.f, Max);
	TestTrue(TEXT("upright head 10 cm in: leans back by asin(10/60)"), FMath::IsNearlyEqual(Small, FMath::Asin(10.f / 60.f), 1e-4f));
	TestTrue(TEXT("the lean moves the point 10 cm out of the wall"), FMath::IsNearlyEqual(Moved(Upright, Small), 10.f, 0.01f));
	const FVector Bent(30.f, 0.f, 50.f);
	TestTrue(TEXT("a head already bent towards the wall moves out by the amount needed"),
		FMath::IsNearlyEqual(Moved(Bent, LeanAwayFromWall(Bent, WallFacingMinusX, 15.f, Max)), 15.f, 0.01f));
	TestEqual(TEXT("more than the limit: clamped"), LeanAwayFromWall(Upright, WallFacingMinusX, 55.f, Max), Max);
	TestTrue(TEXT("the side component does not count"),
		FMath::IsNearlyEqual(LeanAwayFromWall(FVector(0.f, 25.f, 60.f), WallFacingMinusX, 10.f, Max), Small, 1e-4f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementWallImpactTest, "ActionRoguelike.Movement.WallImpact", AR_TEST_FLAGS)
bool FARMovementWallImpactTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	// Wall face at x = 100 facing -X, capsule radius 40 at the origin: 60 cm to go.
	const FVector Normal(-1.f, 0.f, 0.f);
	const FVector Wall(100.f, 0.f, 0.f);
	TestTrue(TEXT("straight at 600 cm/s: 0.1 s"), FMath::IsNearlyEqual(SecondsToWall(FVector::ZeroVector, FVector(600.f, 0.f, 0.f), Wall, Normal, 40.f), 0.1f, 1e-4f));
	TestTrue(TEXT("along the wall only the closing part counts"),
		FMath::IsNearlyEqual(SecondsToWall(FVector::ZeroVector, FVector(300.f, 500.f, 0.f), Wall, Normal, 40.f), 0.2f, 1e-4f));
	TestEqual(TEXT("moving away: never"), SecondsToWall(FVector::ZeroVector, FVector(-300.f, 0.f, 0.f), Wall, Normal, 40.f), UE_BIG_NUMBER);
	TestEqual(TEXT("already touching: now"), SecondsToWall(FVector(61.f, 0.f, 0.f), FVector(300.f, 0.f, 0.f), Wall, Normal, 40.f), 0.f);

	TestEqual(TEXT("bump: nothing at the hit"), ImpactBump(0.f, 0.1f), 0.f);
	TestTrue(TEXT("bump: full at the peak"), FMath::IsNearlyEqual(ImpactBump(0.1f, 0.1f), 1.f, 1e-5f));
	TestTrue(TEXT("bump: rising before the peak, falling after"), ImpactBump(0.05f, 0.1f) < 1.f && ImpactBump(0.2f, 0.1f) < 1.f);
	TestTrue(TEXT("bump: gone after eight peaks"), ImpactBump(0.8f, 0.1f) < 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementLimitTwistTest, "ActionRoguelike.Movement.LimitTwist", AR_TEST_FLAGS)
bool FARMovementLimitTwistTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	TestEqual(TEXT("below the knee: unchanged"), LimitTwist(20.f, 35.f, 45.f), 20.f);
	TestEqual(TEXT("below the knee, other side: unchanged"), LimitTwist(-35.f, 35.f, 45.f), -35.f);
	const float Past = LimitTwist(45.f, 35.f, 45.f);
	TestTrue(TEXT("past the knee: eased, still turning further"), Past > 35.f && Past < 45.f);
	TestTrue(TEXT("far past: close to the max, never over it"), LimitTwist(120.f, 35.f, 45.f) > 44.5f && LimitTwist(120.f, 35.f, 45.f) <= 45.f);
	TestTrue(TEXT("symmetric"), FMath::IsNearlyEqual(LimitTwist(-60.f, 35.f, 45.f), -LimitTwist(60.f, 35.f, 45.f)));
	TestTrue(TEXT("no corner at the knee"), FMath::IsNearlyEqual(LimitTwist(35.1f, 35.f, 45.f) - LimitTwist(35.f, 35.f, 45.f), 0.1f, 0.001f));
	TestEqual(TEXT("max not above the knee: clamps"), LimitTwist(50.f, 35.f, 30.f), 30.f);
	TestEqual(TEXT("max not above the knee: clamps below the knee too"), LimitTwist(32.f, 35.f, 30.f), 30.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementTurnStepsTest, "ActionRoguelike.Movement.TurnSteps", AR_TEST_FLAGS)
bool FARMovementTurnStepsTest::RunTest(const FString& Parameters)
{
	constexpr float Dt = 1.f / 60.f;
	auto Feet = [](float Yaw, FTransform(&Out)[2])
	{
		const FQuat Turn(FVector::UpVector, FMath::DegreesToRadians(Yaw));
		Out[0] = FTransform(Turn, Turn.RotateVector(FVector(0, -20, 8)));
		Out[1] = FTransform(Turn, Turn.RotateVector(FVector(0, 20, 8)));
	};
	// Turns to EndYaw at Speed (degrees/s), then waits a second. Reports how far a foot on the ground moved, and the feet in the air at once.
	float Slid = 0.f;
	int32 MostInAir = 0;
	bool bStepped = false;
	FARTurnSteps Steps;
	auto Turn = [&](float EndYaw, float Speed)
	{
		Slid = 0.f;
		MostInAir = 0;
		bStepped = false;
		Steps.Reset();
		FTransform Animated[2];
		for (float Yaw = 0.f, Wait = 0.f; Wait < 1.f; Yaw = FMath::Min(Yaw + Speed * Dt, EndYaw), Wait += Yaw >= EndYaw ? Dt : 0.f)
		{
			const FTransform Was[2] = {Steps.Foot[0], Steps.Foot[1]};
			Feet(Yaw, Animated);
			Steps.Update(Animated, Dt);
			int32 InAir = 0;
			for (int32 Side = 0; Side < 2 && Yaw > 0.f; ++Side)
			{
				const bool bGround = Steps.Foot[Side].GetLocation().Z < 8.01 && Was[Side].GetLocation().Z < 8.01;
				InAir += bGround ? 0 : 1;
				Slid += bGround ? static_cast<float>(FVector::Dist2D(Steps.Foot[Side].GetLocation(), Was[Side].GetLocation())) : 0.f;
			}
			MostInAir = FMath::Max(MostInAir, InAir);
			bStepped |= InAir > 0;
		}
		return FMath::Max(Steps.Foot[0].GetRotation().AngularDistance(Animated[0].GetRotation()), Steps.Foot[1].GetRotation().AngularDistance(Animated[1].GetRotation()));
	};
	const float SettledRadians = FMath::DegreesToRadians(FARTurnSteps::SettledDegrees);
	Turn(5.f, 90.f);
	TestFalse(TEXT("a small turn: no step"), bStepped);
	TestTrue(TEXT("a quarter turn: both feet end under the body"), Turn(90.f, 90.f) <= SettledRadians);
	TestTrue(TEXT("a quarter turn: steps, one foot at a time"), bStepped && MostInAir == 1);
	TestTrue(TEXT("a quarter turn: a foot on the ground does not slide"), Slid < 0.5f);
	TestTrue(TEXT("a flick: both feet end under the body"), Turn(180.f, 900.f) <= SettledRadians);
	FTransform Animated[2];
	Feet(0.f, Animated);
	const FTransform Flat = Animated[0];
	Animated[0] = FTransform(FQuat(FVector::RightVector, 0.5), Flat.GetLocation() + FVector(0.0, 0.0, 5.0));
	Steps.Reset();
	Steps.Update(Animated, Dt);
	Animated[0] = Flat;
	Steps.Update(Animated, Dt);
	TestTrue(TEXT("a foot planted in the air on its toes comes down flat with the clip"), Steps.Foot[0].Equals(Flat, 0.01));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementChestForwardTest, "ActionRoguelike.Movement.ChestForward", AR_TEST_FLAGS)
bool FARMovementChestForwardTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	// UE axes: X forward, Y right; facing +X the left shoulder is at -Y.
	TestTrue(TEXT("facing +X"), ChestForward(FVector(0, -20, 150), FVector(0, 20, 150)).Equals(FVector(1, 0, 0), 1e-4));
	TestTrue(TEXT("facing +Y"), ChestForward(FVector(20, 0, 150), FVector(-20, 0, 150)).Equals(FVector(0, 1, 0), 1e-4));
	TestTrue(TEXT("a dropped shoulder still gives a level direction"), FMath::IsNearlyZero(ChestForward(FVector(0, -20, 140), FVector(0, 20, 160)).Z));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementWallStopTest, "ActionRoguelike.Movement.WallStop", AR_TEST_FLAGS)
bool FARMovementWallStopTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	TestTrue(TEXT("the sprint (720) brakes from about 1.3 m"), FMath::IsNearlyEqual(StopSpeedCap(129.6f + WallStopMarginCm, WallStopDeceleration), 720.f, 0.5f));
	TestEqual(TEXT("at the stop margin: stand"), StopSpeedCap(WallStopMarginCm, WallStopDeceleration), 0.f);
	TestEqual(TEXT("closer than the margin: still stand"), StopSpeedCap(0.f, WallStopDeceleration), 0.f);
	// A climbable wall brakes inside 80 cm: the deceleration that stops a sprint there.
	const float ClimbableDecel = FMath::Square(720.f) / 160.f;
	TestTrue(TEXT("climbable wall: full sprint until 80 cm"), FMath::IsNearlyEqual(StopSpeedCap(80.f + WallStopMarginCm, ClimbableDecel), 720.f, 0.5f));
	TestTrue(TEXT("climbable wall: half way, slower"), StopSpeedCap(40.f + WallStopMarginCm, ClimbableDecel) < 720.f);
	// A slide stops with its feet at the wall, SlideFootReachCm ahead of the capsule.
	TestEqual(TEXT("slide: feet at the wall, stand"), SlideWallSpeedCap(SlideFootReachCm + WallStopMarginCm), 0.f);
	TestTrue(TEXT("slide: brakes as a run does, from the feet"),
		FMath::IsNearlyEqual(SlideWallSpeedCap(SlideFootReachCm + 100.f), StopSpeedCap(100.f, WallStopDeceleration), 0.01f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementWallBraceTest, "ActionRoguelike.Movement.WallBrace", AR_TEST_FLAGS)
bool FARMovementWallBraceTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	// Wall facing -X: straight in is +X.
	const FVector Normal(-1.f, 0.f, 0.f);
	auto At = [](float Degrees) { return FVector(FMath::Cos(FMath::DegreesToRadians(Degrees)), FMath::Sin(FMath::DegreesToRadians(Degrees)), 0.f) * 0.8f; };
	TestTrue(TEXT("30 degrees off: turned straight in, same size"), BraceIntoWall(At(30.f), Normal).Equals(FVector(0.8f, 0.f, 0.f), 1e-4f));
	TestTrue(TEXT("-39 degrees off: turned straight in"), BraceIntoWall(At(-39.f), Normal).Equals(FVector(0.8f, 0.f, 0.f), 1e-4f));
	TestTrue(TEXT("45 degrees off: left alone"), BraceIntoWall(At(45.f), Normal).Equals(At(45.f)));
	TestTrue(TEXT("away from the wall: left alone"), BraceIntoWall(At(180.f), Normal).Equals(At(180.f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementWallSwingTest, "ActionRoguelike.Movement.WallSwing", AR_TEST_FLAGS)
bool FARMovementWallSwingTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	// Hip at the origin, wall facing -X; a leg hanging straight down, then one with the knee bent forward.
	const FVector Normal(-1.f, 0.f, 0.f);
	const FVector Ankle(0.f, 0.f, -85.f);
	TestTrue(TEXT("nothing needed: no turn"), SwingOutOfWall(FVector(0.f, 0.f, -43.f), Ankle, Normal, 0.f, 0.f).Equals(FQuat::Identity));
	const FQuat Swing = SwingOutOfWall(FVector(0.f, 0.f, -43.f), Ankle, Normal, 0.f, 6.f);
	TestTrue(TEXT("a straight leg: the ankle moves 6 cm out"), FMath::IsNearlyEqual(-Swing.RotateVector(Ankle).X, 6.0, 0.01));
	const FVector Spread(65.f, 0.f, -55.f);
	const FVector Pulled = SwingOutOfWall(Spread * 0.5f, Spread, Normal, 0.f, 25.f).RotateVector(Spread);
	TestTrue(TEXT("a leg spread far into the wall: the ankle still moves 25 cm out"), FMath::IsNearlyEqual(Pulled.X, 40.0, 0.01));
	const FVector Knee(8.f, 0.f, -42.f);
	const FQuat KneeFirst = SwingOutOfWall(Knee, FVector(2.f, 0.f, -85.f), Normal, 5.f, 1.f);
	TestTrue(TEXT("a knee deeper in than the ankle: the knee sets the turn and comes out at least 5 cm"),
		-(KneeFirst.RotateVector(Knee) - Knee).X >= 4.9);
	TestTrue(TEXT("the bend is kept"), FMath::IsNearlyEqual((KneeFirst.RotateVector(Knee) - KneeFirst.RotateVector(FVector(2.f, 0.f, -85.f))).Size(),
		(Knee - FVector(2.f, 0.f, -85.f)).Size(), 1e-3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementWallTouchTest, "ActionRoguelike.Movement.WallTouch", AR_TEST_FLAGS)
bool FARMovementWallTouchTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	// Wall face at x = 50 facing -X; the body stands at the origin, the right shoulder 20 cm to its +Y side.
	const FVector Normal(-1.f, 0.f, 0.f);
	const FVector Touch = WallTouchPoint(FVector(5.f, 20.f, 140.f), FVector(0.f, 0.f, 100.f), FVector(50.f, -300.f, 0.f), Normal, 3.f, 10.f, 8.f);
	TestTrue(TEXT("touch point: on the wall plane plus the offset, lower, towards the body"), Touch.Equals(FVector(47.f, 12.f, 130.f), 0.01f));

	const FVector Fingers = FVector(0.f, 0.3f, 1.f).GetSafeNormal();
	for (const FVector& Palm : {FVector(0.f, -1.f, 0.f), FVector(0.f, 1.f, 0.f)})
	{
		const FVector Finger = Palm.Y < 0.f ? FVector::ForwardVector : -FVector::ForwardVector;
		const FQuat Rotation = PalmOnWall(Palm, Finger, Normal, Fingers);
		TestTrue(TEXT("the palm faces into the wall"), Rotation.RotateVector(Palm).Equals(-Normal, 1e-4f));
		TestTrue(TEXT("the fingers point the asked way"), Rotation.RotateVector(Finger).Equals(Fingers, 1e-4f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementSlideTest, "ActionRoguelike.Movement.Slide", AR_TEST_FLAGS)
bool FARMovementSlideTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	TestTrue(TEXT("sprinting on the ground: slide"), CanStartSlide(true, true, 650.f, 500.f));
	TestTrue(TEXT("at the minimum speed: slide"), CanStartSlide(true, true, 500.f, 500.f));
	TestFalse(TEXT("sprint held but still slow: crouch"), CanStartSlide(true, true, 499.f, 500.f));
	TestFalse(TEXT("fast without the sprint (root motion, a push): crouch"), CanStartSlide(false, true, 650.f, 500.f));
	TestFalse(TEXT("in the air: crouch"), CanStartSlide(true, false, 650.f, 500.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementSlideGetUpTest, "ActionRoguelike.Movement.SlideGetUp", AR_TEST_FLAGS)
bool FARMovementSlideGetUpTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	TestEqual(TEXT("standing up: the glide's speed"), SlideGetUpSpeedCap(0.2f, 330.f, 0.4f, 900.f), 330.f);
	TestEqual(TEXT("at the end of the hold: still the glide's speed"), SlideGetUpSpeedCap(0.4f, 330.f, 0.4f, 900.f), 330.f);
	TestTrue(TEXT("then rising by the acceleration"), FMath::IsNearlyEqual(SlideGetUpSpeedCap(0.9f, 330.f, 0.4f, 900.f), 780.f, 0.01f));
	TestTrue(TEXT("a slide stopped dead still gets a cap (0 would mean none)"), SlideGetUpSpeedCap(0.f, 0.f, 0.4f, 900.f) > 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementCrouchAnimTest, "ActionRoguelike.Movement.CrouchAnimations", AR_TEST_FLAGS)
bool FARMovementCrouchAnimTest::RunTest(const FString& Parameters)
{
	using namespace ARMovement;
	TestTrue(TEXT("standing still: transition"), ShouldPlayCrouchTransition(0.f, false));
	TestFalse(TEXT("moving: no transition"), ShouldPlayCrouchTransition(150.f, false));
	TestFalse(TEXT("busy (attack, parkour): no transition"), ShouldPlayCrouchTransition(0.f, true));

	TestEqual(TEXT("no breaks: none"), PickIdleBreak(0, INDEX_NONE, 7), (int32)INDEX_NONE);
	TestEqual(TEXT("one break: always it"), PickIdleBreak(1, 0, 7), 0);
	bool bRepeated = false;
	TSet<int32> Seen;
	for (int32 Roll = 0; Roll < 40; ++Roll)
	{
		const int32 Index = PickIdleBreak(5, 2, Roll);
		bRepeated |= Index == 2 || Index < 0 || Index >= 5;
		Seen.Add(Index);
	}
	TestFalse(TEXT("never the last one again, always in range"), bRepeated);
	TestEqual(TEXT("every other break can come"), Seen.Num(), 4);

	TestEqual(TEXT("delay min"), IdleBreakDelay(8.f, 15.f, 0.f), 8.f);
	TestEqual(TEXT("delay max"), IdleBreakDelay(8.f, 15.f, 1.f), 15.f);
	TestEqual(TEXT("delay alpha out of range clamps"), IdleBreakDelay(8.f, 15.f, 2.f), 15.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARCameraHideBodyTest, "ActionRoguelike.Camera.HideBody", AR_TEST_FLAGS)
bool FARCameraHideBodyTest::RunTest(const FString& Parameters)
{
	using ARCamera::ShouldHideBody;
	TestTrue(TEXT("camera at the body hides it"), ShouldHideBody(30.f, false));
	TestFalse(TEXT("camera at arm's length keeps it"), ShouldHideBody(400.f, false));
	TestFalse(TEXT("between the limits a shown body stays shown"), ShouldHideBody(70.f, false));
	TestTrue(TEXT("between the limits a hidden body stays hidden"), ShouldHideBody(70.f, true));
	TestFalse(TEXT("past the show limit it comes back"), ShouldHideBody(80.f, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARCameraVaultTest, "ActionRoguelike.Camera.VaultedWall", AR_TEST_FLAGS)
bool FARCameraVaultTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto SpawnBox = [&](const FVector& Center, const FVector& Size)
	{
		UStaticMeshComponent* Box = World->SpawnActor<AStaticMeshActor>(Center, FRotator::ZeroRotator, Params)->GetStaticMeshComponent();
		Box->SetMobility(EComponentMobility::Movable);
		Box->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Box->SetWorldScale3D(Size / 100.0);
		return Box;
	};
	auto Wait = [&](float Seconds)
	{
		for (float Time = 0.f; Time < Seconds; Time += 1.f / 60.f)
		{
			WorldWrapper.TickTestWorld(1.f / 60.f);
		}
	};
	SpawnBox(FVector(0.f, 0.f, -10.f), FVector(4000.f, 4000.f, 20.f));
	// The body stands just behind the wall and faces away from it, so the camera belongs on the wall's other side.
	UStaticMeshComponent* Wall = SpawnBox(FVector(-80.f, 0.f, 65.f), FVector(40.f, 400.f, 130.f));
	const FVector Ledge(-100.f, 0.f, 130.f);
	AARPlayerCharacter* Player = World->SpawnActor<AARPlayerCharacter>(FVector(0.f, 0.f, 98.f), FRotator::ZeroRotator, Params);
	USpringArmComponent* Boom = Player ? Player->FindComponentByClass<USpringArmComponent>() : nullptr;
	if (!TestNotNull(TEXT("player with a camera boom"), Boom))
	{
		return false;
	}
	auto CameraDistance = [&]() { return static_cast<float>(FVector::Dist(Boom->GetSocketLocation(USpringArmComponent::SocketName), Boom->GetComponentLocation())); };

	Wait(0.2f);
	const float RestZ = Boom->GetRelativeLocation().Z;
	TestTrue(TEXT("without a vault the wall pulls the camera in"), CameraDistance() < 100.f);

	Player->BeginVaultCamera(*Wall, FVector(-100.f, 0.f, 90.f), 0.0);
	Wait(0.5f);
	TestEqual(TEXT("the camera passes through a low vaulted wall"), CameraDistance(), Boom->TargetArmLength, 1.f);
	TestEqual(TEXT("without rising"), static_cast<float>(Boom->GetRelativeLocation().Z), RestZ, 0.1f);

	Player->BeginVaultCamera(*Wall, Ledge, 0.0);
	Wait(1.5f);
	TestEqual(TEXT("the camera keeps its distance through a high one"), CameraDistance(), Boom->TargetArmLength, 1.f);
	TestEqual(TEXT("and looks over it"), static_cast<float>(Boom->GetRelativeLocation().Z), RestZ + 80.f, 1.f);

	UStaticMeshComponent* Other = SpawnBox(FVector(-250.f, 0.f, 200.f), FVector(20.f, 400.f, 400.f));
	Wait(0.2f);
	TestTrue(TEXT("another wall still stops the camera"), CameraDistance() < 250.f);
	Other->GetOwner()->Destroy();

	// The view passes the wall from straight through to just over its top, where a landing decides whether it touches.
	for (const float Fps : {60.f, 30.f})
	{
		for (double WallTop = 60.0; WallTop <= 120.0; WallTop += 2.0)
		{
			Wall->SetWorldLocation(FVector(-80.0, 0.0, WallTop / 2.0));
			Wall->SetWorldScale3D(FVector(0.4, 4.0, WallTop / 100.0));
			Player->SetActorLocation(FVector(0.f, 0.f, 128.f));
			Player->BeginVaultCamera(*Wall, FVector(-100.0, 0.0, 90.0), 0.0);
			Wait(1.f);
			const double StepCm = 540.0 / Fps;
			FVector Camera = Boom->GetSocketLocation(USpringArmComponent::SocketName);
			double BiggestStep = 0.0;
			for (double X = 0.0; X < 700.0; X += StepCm)
			{
				const double Height = FMath::Max(98.0, 128.0 - X * 0.6);
				if (Height > 98.0)
				{
					// The move itself keeps the wall in mind until it lands.
					Player->BeginVaultCamera(*Wall, FVector(-100.0, 0.0, 90.0), 0.0);
				}
				Player->SetActorLocation(FVector(X, 0.0, Height));
				WorldWrapper.TickTestWorld(1.f / Fps);
				const FVector Now = Boom->GetSocketLocation(USpringArmComponent::SocketName);
				BiggestStep = FMath::Max(BiggestStep, FVector::Dist(Camera, Now));
				Camera = Now;
			}
			if (BiggestStep > StepCm * 1.5)
			{
				AddError(FString::Printf(TEXT("running away from a %.0f cm wall at %.0f fps the trailing camera jumps %.0f cm"), WallTop, Fps, BiggestStep));
			}
		}
	}
	TestTrue(TEXT("away from the wall the collision test is back"), Boom->bDoCollisionTest);
	Wait(1.5f);
	TestEqual(TEXT("and so is the height"), static_cast<float>(Boom->GetRelativeLocation().Z), RestZ, 1.f);

	Player->BeginVaultCamera(*Wall, Ledge, 0.0);
	Player->SetActorLocation(FVector(0.f, 0.f, 98.f));
	Wait(0.2f);
	Wall->GetOwner()->Destroy();
	Wait(1.5f);
	TestTrue(TEXT("a wall destroyed meanwhile gives the camera back"), Boom->bDoCollisionTest);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARCameraLagTest, "ActionRoguelike.Camera.TrailsBodyExceptAiming", AR_TEST_FLAGS)
bool FARCameraLagTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	AARPlayerCharacter* Player = WorldWrapper.GetTestWorld()->SpawnActor<AARPlayerCharacter>();
	USpringArmComponent* Boom = Player ? Player->FindComponentByClass<USpringArmComponent>() : nullptr;
	UARThrowComponent* Hand = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	if (!TestNotNull(TEXT("player with a camera boom"), Boom) || !TestNotNull(TEXT("and a throw component"), Hand))
	{
		return false;
	}
	constexpr double StepCm = 8.0;
	auto Run = [&](int32 Frames)
	{
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			Player->AddActorWorldOffset(FVector(StepCm, 0.0, 0.0));
			WorldWrapper.TickTestWorld(1.f / 60.f);
		}
	};
	// How far the view is behind where it would be without lag.
	auto Trail = [&]()
	{
		return Boom->GetComponentLocation().X - Boom->TargetArmLength + Boom->SocketOffset.X - Boom->GetSocketLocation(USpringArmComponent::SocketName).X;
	};

	WorldWrapper.TickTestWorld(1.f / 60.f);
	TestEqual(TEXT("standing: no trail"), Trail(), 0.0, 0.1);
	Run(1);
	TestTrue(TEXT("a sudden start hardly moves the view in its first frame"), Trail() > StepCm * 0.7);
	Run(60);
	TestEqual(TEXT("running: the view trails the body"), Trail(), 40.0, 3.0);

	Hand->StartAim();
	Run(60);
	TestEqual(TEXT("aiming: no trail"), Trail(), 0.0, 0.5);
	Hand->StopAim();
	Run(90);
	TestEqual(TEXT("aim over: it trails again"), Trail(), 40.0, 3.0);

	Player->AddActorWorldOffset(FVector(3000.0, 0.0, 0.0));
	WorldWrapper.TickTestWorld(1.f / 60.f);
	TestTrue(TEXT("a teleport leaves the view at most 1 m behind"), Trail() <= 100.1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARCameraWallEaseTest, "ActionRoguelike.Camera.EasesAroundWalls", AR_TEST_FLAGS)
bool FARCameraWallEaseTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	AStaticMeshActor* Block = World->SpawnActor<AStaticMeshActor>(FVector(270.f, -450.f, 200.f), FRotator::ZeroRotator);
	Block->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Block->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Block->SetActorScale3D(FVector(6.6, 4.0, 8.0));
	AARPlayerCharacter* Player = World->SpawnActor<AARPlayerCharacter>(FVector::ZeroVector, FRotator::ZeroRotator);
	USpringArmComponent* Boom = Player ? Player->FindComponentByClass<USpringArmComponent>() : nullptr;
	if (!TestNotNull(TEXT("player with a camera boom"), Boom))
	{
		return false;
	}
	Player->GetCharacterMovement()->GravityScale = 0.f;
	auto Camera = [&]() { return Boom->GetSocketLocation(USpringArmComponent::SocketName); };
	auto Distance = [&]() { return FVector::Dist(Camera(), Boom->GetComponentLocation()); };
	// An overlap test would miss it: the cube collides only at its surface.
	const FBox NearBlock = Block->GetComponentsBoundingBox().ExpandBy(Boom->ProbeSize - 1.0);

	double BiggestStep = 0.0;
	bool bInsideBlock = false;
	// Without a controller the view is the body's own rotation.
	auto Turn = [&](double To, double DegreesPerSecond, double Seconds, float Fps)
	{
		for (int32 Frame = 0; Frame < Seconds * Fps; ++Frame)
		{
			const FVector Last = Camera();
			Player->SetActorRotation(FRotator(0.0, FMath::FixedTurn(Player->GetActorRotation().Yaw, To, DegreesPerSecond / Fps), 0.0));
			WorldWrapper.TickTestWorld(1.f / Fps);
			BiggestStep = FMath::Max(BiggestStep, FVector::Dist(Last, Camera()));
			bInsideBlock |= NearBlock.IsInside(Camera());
		}
	};

	for (const float Fps : {60.f, 30.f})
	{
		const FString At = FString::Printf(TEXT(" at %.0f fps"), Fps);
		const double OrbitStep = 400.0 * FMath::DegreesToRadians(90.0 / Fps);
		Turn(0.0, 90.0, 1.0, Fps);
		TestEqual(TEXT("nothing behind the body: full distance") + At, Distance(), 400.0, 1.0);

		BiggestStep = 0.0;
		Turn(90.0, 90.0, 1.5, Fps);
		TestEqual(TEXT("the block stops the camera") + At, Distance(), 238.0, 3.0);
		TestTrue(FString::Printf(TEXT("the camera eases in ahead of the block (step %.0f cm)"), BiggestStep) + At, BiggestStep < OrbitStep * 2.5);

		BiggestStep = 0.0;
		Turn(0.0, 90.0, 2.0, Fps);
		TestEqual(TEXT("past the block it is back at full distance") + At, Distance(), 400.0, 1.0);
		TestTrue(FString::Printf(TEXT("and eased out (step %.0f cm)"), BiggestStep) + At, BiggestStep < OrbitStep * 2.5);

		Turn(90.0, 900.0, 0.5, Fps);
		TestEqual(TEXT("a fast turn ends in front of the block too") + At, Distance(), 238.0, 3.0);
		Turn(0.0, 900.0, 0.5, Fps);
	}
	TestFalse(TEXT("the camera is never in the block"), bInsideBlock);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARCameraMovingBodyTest, "ActionRoguelike.Camera.BodyMovesBehindWalls", AR_TEST_FLAGS)
bool FARCameraMovingBodyTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	auto SpawnBlock = [&]()
	{
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(FVector(0.0, 0.0, 5000.0), FRotator::ZeroRotator);
		Actor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Actor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		return Actor;
	};
	AStaticMeshActor* Block = SpawnBlock();
	AStaticMeshActor* Floor = SpawnBlock();
	Floor->SetActorScale3D(FVector(40.0, 40.0, 1.0));
	AARPlayerCharacter* Player = World->SpawnActor<AARPlayerCharacter>();
	USpringArmComponent* Boom = Player ? Player->FindComponentByClass<USpringArmComponent>() : nullptr;
	if (!TestNotNull(TEXT("player with a camera boom"), Boom))
	{
		return false;
	}
	UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	Movement->bRunPhysicsWithNoController = true;
	Movement->bOrientRotationToMovement = false;
	auto Arm = [&]() { return Boom->GetSocketLocation(USpringArmComponent::SocketName) - Boom->GetComponentLocation(); };

	double BiggestStep = 0.0;
	double Nearest = 0.0;
	bool bInsideBlock = false;
	auto Move = [&](const FVector& Velocity, double Seconds, float Fps)
	{
		BiggestStep = 0.0;
		Nearest = Arm().Size();
		for (int32 Frame = 0; Frame < Seconds * Fps; ++Frame)
		{
			const FVector Last = Arm();
			Movement->SetMovementMode(MOVE_Flying);
			Movement->Velocity = Velocity;
			WorldWrapper.TickTestWorld(1.f / Fps);
			BiggestStep = FMath::Max(BiggestStep, FVector::Dist(Last, Arm()));
			Nearest = FMath::Min(Nearest, Arm().Size());
			bInsideBlock |= Block->GetComponentsBoundingBox().IsInside(Boom->GetSocketLocation(USpringArmComponent::SocketName));
		}
	};
	auto Start = [&](const FBox& Obstacle, const FVector& Body, float Fps)
	{
		Block->SetActorLocation(FVector(0.0, 0.0, 5000.0));
		Player->SetActorLocation(Body);
		Move(FVector::ZeroVector, 1.0, Fps);
		Block->SetActorScale3D(Obstacle.GetSize() / 100.0);
		Block->SetActorLocation(Obstacle.GetCenter());
	};

	// The body faces +X and the camera is 400 cm behind it.
	const FVector Strafe(0.0, 500.0, 0.0);
	for (const float Fps : {60.f, 30.f})
	{
		const FString At = FString::Printf(TEXT(" at %.0f fps"), Fps);
		const FBox Pillar(FVector(-220.0, -20.0, -300.0), FVector(-180.0, 20.0, 300.0));
		Start(Pillar, FVector(0.0, -400.0, 0.0), Fps);
		Move(Strafe, 1.6, Fps);
		TestTrue(FString::Printf(TEXT("a pillar passes in front of the camera without moving it (nearest %.0f cm)"), Nearest) + At, Nearest > 395.0);

		Start(Pillar, FVector::ZeroVector, Fps);
		Move(FVector::ZeroVector, 0.4, Fps);
		TestTrue(TEXT("standing behind a pillar: the camera waits") + At, Nearest > 395.0);
		Move(FVector::ZeroVector, 1.0, Fps);
		TestEqual(TEXT("and then comes in front of it") + At, Arm().Size(), 168.0, 3.0);
		TestTrue(FString::Printf(TEXT("not at once (step %.0f cm)"), BiggestStep) + At, BiggestStep < 5000.0 / Fps);

		bInsideBlock = false;
		Start(FBox(FVector(-220.0, 0.0, -300.0), FVector(-180.0, 800.0, 300.0)), FVector(0.0, -400.0, 0.0), Fps);
		Move(Strafe, 1.6, Fps);
		TestEqual(TEXT("behind a wide wall the camera is in front of it") + At, Arm().X, -168.0, 3.0);
		TestTrue(FString::Printf(TEXT("it eased in ahead of the wall (step %.0f cm)"), BiggestStep) + At, BiggestStep < 4000.0 / Fps);

		Start(FBox(FVector(-800.0, -400.0, -500.0), FVector(-60.0, 400.0, -50.0)), FVector::ZeroVector, Fps);
		Move(FVector(0.0, 0.0, -500.0), 0.6, Fps);
		TestEqual(TEXT("dropping below an edge the camera stays off the wall") + At, Arm().X, -48.0, 3.0);
		TestTrue(FString::Printf(TEXT("it eased in ahead of the edge (step %.0f cm)"), BiggestStep) + At, BiggestStep < 6000.0 / Fps);
		TestFalse(TEXT("the camera is never in the wall") + At, bInsideBlock);

		const double FloorZ = -300.0 - Player->GetSimpleCollisionHalfHeight();
		Start(FBox(FVector(-800.0, -400.0, FloorZ), FVector(-250.0, 400.0, -330.0)), FVector::ZeroVector, Fps);
		Floor->SetActorLocation(FVector(0.0, 0.0, FloorZ - 50.0));
		Move(FVector(0.0, 0.0, -700.0), 0.8, Fps);
		TestTrue(FString::Printf(TEXT("landing behind something lower than the view does not move the camera (nearest %.0f cm)"), Nearest) + At, Nearest > 395.0);
		Floor->SetActorLocation(FVector(0.0, 0.0, 5000.0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPlayerWalkTest, "ActionRoguelike.Player.Walk", AR_TEST_FLAGS)
bool FARPlayerWalkTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AARPlayerCharacter* Player = WorldWrapper.GetTestWorld()->SpawnActor<AARPlayerCharacter>(FVector(0.f, 0.f, 96.f), FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("player spawned"), Player))
	{
		return false;
	}

	UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	const float JogSpeed = Movement->MaxWalkSpeed;
	TestFalse(TEXT("jogs by default"), Player->IsWalking());
	TestEqual(TEXT("jog speed is the enemies' hunting speed"), JogSpeed, 450.f);

	Player->SetWalking(true);
	TestTrue(TEXT("walking"), Player->IsWalking());
	TestEqual(TEXT("walk speed while walking"), Movement->MaxWalkSpeed, 300.f);

	Player->SetWalking(false);
	TestFalse(TEXT("not walking after the release"), Player->IsWalking());
	TestEqual(TEXT("the jog speed is back after the release"), Movement->MaxWalkSpeed, JogSpeed);

	// A walk speed cap (the parkour step back) limits the ground speed without touching MaxWalkSpeed.
	if (UARCharacterMovementComponent* ARMovement = Cast<UARCharacterMovementComponent>(Movement); TestNotNull(TEXT("the project's movement component"), ARMovement))
	{
		ARMovement->SetMovementMode(MOVE_Walking);
		ARMovement->SetWalkSpeedCap(170.f);
		TestEqual(TEXT("capped ground speed"), ARMovement->GetMaxSpeed(), 170.f);
		TestEqual(TEXT("the cap leaves MaxWalkSpeed alone"), ARMovement->MaxWalkSpeed, JogSpeed);
		ARMovement->SetWalkSpeedCap(0.f);
		TestEqual(TEXT("no cap again"), ARMovement->GetMaxSpeed(), JogSpeed);
	}

	// A second press and release must not lose the jog speed (it is read once, not from the walking value).
	Player->SetWalking(true);
	Player->SetWalking(true);
	Player->SetWalking(false);
	TestEqual(TEXT("still the jog speed after repeated presses"), Movement->MaxWalkSpeed, JogSpeed);

	Player->ARToggleWalk();
	TestEqual(TEXT("one press of the walk key walks"), Movement->MaxWalkSpeed, 300.f);
	Player->ARToggleWalk();
	TestEqual(TEXT("the next press jogs"), Movement->MaxWalkSpeed, JogSpeed);

	// The movement input is remembered (the parkour move reads it while the input itself is ignored), and forgotten after a moment.
	TestFalse(TEXT("no input at first"), Player->IsMoveInputHeld());
	Player->ARMoveInput(1.f, 0.f);
	TestTrue(TEXT("input held right after it was given"), Player->IsMoveInputHeld());
	Player->ARMoveInput(0.1f, 0.f);
	TestFalse(TEXT("a tiny input is no input"), Player->IsMoveInputHeld());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPlayerSprintTest, "ActionRoguelike.Player.Sprint", AR_TEST_FLAGS)
bool FARPlayerSprintTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AARPlayerCharacter* Player = WorldWrapper.GetTestWorld()->SpawnActor<AARPlayerCharacter>(FVector(0.f, 0.f, 96.f), FRotator::ZeroRotator, Params);
	UAbilitySystemComponent* ASC = Player ? Player->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
	if (!TestNotNull(TEXT("player with an ASC"), ASC))
	{
		return false;
	}
	UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Walking);

	Player->ARSprint(true);
	TestTrue(TEXT("sprinting"), Player->IsSprinting());
	TestEqual(TEXT("sprint speed"), Movement->MaxWalkSpeed, 650.f);
	Player->ARSprint(false);
	TestEqual(TEXT("jog after the release"), Movement->MaxWalkSpeed, 450.f);

	Player->SetWalking(true);
	Player->ARSprint(true);
	TestEqual(TEXT("sprint wins over walk"), Movement->MaxWalkSpeed, 650.f);
	Player->ARSprint(false);
	TestEqual(TEXT("a sprint press ended the walk"), Movement->MaxWalkSpeed, 450.f);

	// No sprint while attacking: the swing animates the whole body.
	ASC->AddLooseGameplayTag(TAG_State_Attacking.GetTag());
	Player->ARSprint(true);
	TestFalse(TEXT("no sprint while attacking"), Player->IsSprinting());
	TestEqual(TEXT("jog while attacking"), Movement->MaxWalkSpeed, 450.f);
	Player->ARSprint(false);
	ASC->RemoveLooseGameplayTag(TAG_State_Attacking.GetTag());

	// A sprint press while crouched stands up (the movement component applies it on its next update).
	Player->ARCrouch();
	Movement->Crouch(false);
	Player->ARSprint(true);
	TestFalse(TEXT("sprint press asks to stand up"), Movement->bWantsToCrouch);
	TestFalse(TEXT("no sprint while still crouched"), Player->IsSprinting());
	Movement->UnCrouch(false);
	TestTrue(TEXT("sprinting once standing"), Player->IsSprinting());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPlayerJumpOffEdgeTest, "ActionRoguelike.Player.JumpOffEdge", AR_TEST_FLAGS)
bool FARPlayerJumpOffEdgeTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	UWorld* World = WorldWrapper.GetTestWorld();
	AStaticMeshActor* Roof = World->SpawnActor<AStaticMeshActor>(FVector(0.f, 0.f, -50.f), FRotator::ZeroRotator, Params);
	AARPlayerCharacter* Player = World->SpawnActor<AARPlayerCharacter>(FVector(0.f, 0.f, 96.f), FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("roof"), Roof) || !TestNotNull(TEXT("player"), Player))
	{
		return false;
	}
	Roof->SetMobility(EComponentMobility::Movable);
	Roof->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	Movement->bRunPhysicsWithNoController = true;

	constexpr float Dt = 1.f / 60.f;
	const auto StandOnRoof = [&]
	{
		Player->SetActorLocation(FVector(0.0, 0.0, Player->GetSimpleCollisionHalfHeight() + 2.0));
		Movement->StopMovementImmediately();
		// Without a controller the body starts with no movement mode.
		Movement->SetMovementMode(MOVE_Walking);
		for (int32 Frame = 0; Frame < 30; ++Frame)
		{
			WorldWrapper.TickTestWorld(Dt);
		}
		return Movement->IsMovingOnGround();
	};
	const auto JumpRises = [&](float FallSeconds)
	{
		Player->SetActorLocation(FVector(300.0, 0.0, Player->GetActorLocation().Z));
		for (int32 Frame = 0; Frame < 30 && !Movement->IsFalling(); ++Frame)
		{
			WorldWrapper.TickTestWorld(Dt);
		}
		for (float Fell = 0.f; Fell < FallSeconds; Fell += Dt)
		{
			WorldWrapper.TickTestWorld(Dt);
		}
		TestTrue(TEXT("falls beside the roof"), Movement->Velocity.Z < 0.0);
		Player->ARJump();
		WorldWrapper.TickTestWorld(Dt);
		WorldWrapper.TickTestWorld(Dt);
		return Movement->Velocity.Z > 0.0;
	};

	TestTrue(TEXT("stands on the roof"), StandOnRoof());
	TestTrue(TEXT("a press just past the edge still jumps"), JumpRises(0.05f));
	Player->ARJump();
	const double Rising = Movement->Velocity.Z;
	WorldWrapper.TickTestWorld(Dt);
	TestTrue(TEXT("but only once"), Movement->Velocity.Z < Rising);
	TestTrue(TEXT("stands on the roof again"), StandOnRoof());
	TestFalse(TEXT("a press long past the edge does not"), JumpRises(0.2f));

	// Drops onto the roof and presses on that frame of the fall; returns whether the body jumps from there.
	int32 LandingFrame = 0;
	const auto JumpsOnLanding = [&](double Height, int32 PressFrame)
	{
		StandOnRoof();
		Player->SetActorLocation(Player->GetActorLocation() + FVector(0.0, 0.0, Height));
		Movement->SetMovementMode(MOVE_Falling);
		for (LandingFrame = 0; Movement->IsFalling() && LandingFrame < 120; ++LandingFrame)
		{
			if (LandingFrame == PressFrame)
			{
				Player->ARJump();
			}
			WorldWrapper.TickTestWorld(Dt);
		}
		bool bRises = false;
		for (int32 Frame = 0; Frame < 4; ++Frame)
		{
			WorldWrapper.TickTestWorld(Dt);
			bRises |= Movement->Velocity.Z > 0.0;
		}
		return bRises;
	};
	TestFalse(TEXT("lands without a press"), JumpsOnLanding(100.0, INDEX_NONE));
	TestTrue(TEXT("a press just before landing jumps"), JumpsOnLanding(100.0, LandingFrame - 6));
	TestFalse(TEXT("lands again"), JumpsOnLanding(100.0, INDEX_NONE));
	TestFalse(TEXT("a press long before landing does not"), JumpsOnLanding(100.0, LandingFrame - 12));
	TestFalse(TEXT("lands from high up"), JumpsOnLanding(250.0, INDEX_NONE));
	TestFalse(TEXT("nor does one before a hard landing"), JumpsOnLanding(250.0, LandingFrame - 6));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
