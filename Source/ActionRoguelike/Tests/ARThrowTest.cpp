// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Animation/AnimMontage.h"
#include "Core/ARThrow.h"
#include "Throw/ARThrowStyle.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	constexpr double WorldGravity = -1000.0;

	bool IsFinite(const FVector& V)
	{
		return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
	}

	/** Flies the velocity for as long as it takes to cover the target's horizontal distance and returns how far the path ends from the target. */
	double MissDistance(const FVector& Start, const FVector& Target, const FVector& Velocity)
	{
		const double Time = FVector2D(Target.X - Start.X, Target.Y - Start.Y).Size() / FVector2D(Velocity.X, Velocity.Y).Size();
		return FVector::Dist(ARThrow::PointAt(Start, Velocity, WorldGravity, Time), Target);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowPointAtTest, "ActionRoguelike.Throw.PointAt", AR_TEST_FLAGS)
bool FARThrowPointAtTest::RunTest(const FString& Parameters)
{
	const FVector Start(10.0, 20.0, 30.0);
	const FVector Velocity(100.0, 0.0, 200.0);

	TestTrue(TEXT("t=0 is the start"), ARThrow::PointAt(Start, Velocity, WorldGravity, 0.0).Equals(Start, 0.001));
	// t=0.5: x = 10 + 100*0.5 = 60, y = 20, z = 30 + 200*0.5 - 0.5*1000*0.25 = 30 + 100 - 125 = 5
	TestTrue(TEXT("t=0.5"), ARThrow::PointAt(Start, Velocity, WorldGravity, 0.5).Equals(FVector(60.0, 20.0, 5.0), 0.001));
	// Zero gravity is a straight line at t=2: x = 10 + 200 = 210, y = 20, z = 30 + 400 = 430
	TestTrue(TEXT("no gravity flies straight"), ARThrow::PointAt(Start, Velocity, 0.0, 2.0).Equals(FVector(210.0, 20.0, 430.0), 0.001));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowSolveLaunchTest, "ActionRoguelike.Throw.SolveLaunch", AR_TEST_FLAGS)
bool FARThrowSolveLaunchTest::RunTest(const FString& Parameters)
{
	const FVector Start = FVector::ZeroVector;
	FVector Velocity;

	// Level target at d=500, v=1000, g=1000: disc = 1e12 - 1000*(1000*250000) = 7.5e11, sqrt = 866025.4,
	// tan = (1e6 - 866025.4) / (1000*500) = 0.267949 = tan(15 deg), so Velocity = (1000 cos15, 0, 1000 sin15) = (965.93, 0, 258.82).
	const FVector Level(500.0, 0.0, 0.0);
	TestTrue(TEXT("level target is reachable"), ARThrow::SolveLaunch(Start, Level, 1000.0, WorldGravity, Velocity));
	TestTrue(TEXT("lower arc, 15 degrees"), Velocity.Equals(FVector(965.93, 0.0, 258.82), 0.1));
	TestEqual(TEXT("launch speed is kept"), Velocity.Size(), 1000.0, 0.01);
	TestTrue(TEXT("path lands on the target"), MissDistance(Start, Level, Velocity) < 0.5);

	// Target 100 below: disc = 1e12 - 1000*(2.5e8 - 2e8) = 9.5e11 > 0, so it is reachable and the path ends on it.
	const FVector Below(500.0, 0.0, -100.0);
	TestTrue(TEXT("target below is reachable"), ARThrow::SolveLaunch(Start, Below, 1000.0, WorldGravity, Velocity));
	TestTrue(TEXT("path lands on the lower target"), MissDistance(Start, Below, Velocity) < 0.5);

	// (300, 400, 0) is 500 away like the level case, heading (0.6, 0.8), so Y/X = 4/3.
	const FVector Diagonal(300.0, 400.0, 0.0);
	TestTrue(TEXT("diagonal target is reachable"), ARThrow::SolveLaunch(Start, Diagonal, 1000.0, WorldGravity, Velocity));
	TestTrue(TEXT("diagonal keeps its heading"), FMath::IsNearlyEqual(Velocity.Y / Velocity.X, 4.0 / 3.0, 0.001));
	TestTrue(TEXT("diagonal lands on the target"), MissDistance(Start, Diagonal, Velocity) < 0.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowUnreachableTest, "ActionRoguelike.Throw.Unreachable", AR_TEST_FLAGS)
bool FARThrowUnreachableTest::RunTest(const FString& Parameters)
{
	const FVector Start = FVector::ZeroVector;
	FVector Velocity(1.0, 2.0, 3.0);

	// Max range at v=1000, g=1000 is v^2/g = 1000, so d=2000 gives disc = 1e12 - 1000*(1000*4e6) < 0.
	TestFalse(TEXT("too far"), ARThrow::SolveLaunch(Start, FVector(2000.0, 0.0, 0.0), 1000.0, WorldGravity, Velocity));
	TestTrue(TEXT("unreachable leaves a zero velocity, not garbage"), Velocity.IsZero());

	TestFalse(TEXT("zero speed"), ARThrow::SolveLaunch(Start, FVector(500.0, 0.0, 0.0), 0.0, WorldGravity, Velocity));
	TestTrue(TEXT("zero speed gives a finite zero velocity"), Velocity.IsZero() && IsFinite(Velocity));
	TestFalse(TEXT("negative speed"), ARThrow::SolveLaunch(Start, FVector(500.0, 0.0, 0.0), -10.0, WorldGravity, Velocity));
	TestFalse(TEXT("no gravity cannot be solved"), ARThrow::SolveLaunch(Start, FVector(500.0, 0.0, 0.0), 1000.0, 0.0, Velocity));
	// 600 up and 500 away: disc = 1e12 - 1000*(1000*250000 + 2*600*1e6) = 1e12 - 1.45e12 < 0.
	TestFalse(TEXT("too high for the speed"), ARThrow::SolveLaunch(Start, FVector(500.0, 0.0, 600.0), 1000.0, WorldGravity, Velocity));
	TestTrue(TEXT("still a finite zero velocity"), Velocity.IsZero() && IsFinite(Velocity));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowStraightUpTest, "ActionRoguelike.Throw.StraightUp", AR_TEST_FLAGS)
bool FARThrowStraightUpTest::RunTest(const FString& Parameters)
{
	const FVector Start = FVector::ZeroVector;
	FVector Velocity;

	// Apex at v=1000, g=1000 is 1000^2 / 2000 = 500, so a target 200 above is reachable by going straight up.
	TestTrue(TEXT("200 up is reachable"), ARThrow::SolveLaunch(Start, FVector(0.0, 0.0, 200.0), 1000.0, WorldGravity, Velocity));
	TestTrue(TEXT("velocity is straight up"), Velocity.Equals(FVector(0.0, 0.0, 1000.0), 0.001));

	TestFalse(TEXT("600 up is above the apex"), ARThrow::SolveLaunch(Start, FVector(0.0, 0.0, 600.0), 1000.0, WorldGravity, Velocity));
	TestTrue(TEXT("unreachable up is a finite zero velocity"), Velocity.IsZero() && IsFinite(Velocity));

	TestTrue(TEXT("straight down is reachable"), ARThrow::SolveLaunch(Start, FVector(0.0, 0.0, -300.0), 1000.0, WorldGravity, Velocity));
	TestTrue(TEXT("straight down is finite"), IsFinite(Velocity));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowSamplePathTest, "ActionRoguelike.Throw.SamplePath", AR_TEST_FLAGS)
bool FARThrowSamplePathTest::RunTest(const FString& Parameters)
{
	const FVector Start = FVector::ZeroVector;
	const FVector Velocity(100.0, 0.0, 100.0);
	const double LowGravity = -200.0;
	TArray<FVector> Points;

	// Step 0.4: t=0.4 -> (40, 0, 40 - 16 = 24); t=0.8 -> (80, 0, 80 - 64 = 16); t=1.2 -> z = 120 - 144 = -24, below ground 0.
	// The cut lies 16/40 = 0.4 of the way from (80, 0, 16) to (120, 0, -24): (96, 0, 0). So 4 points in total.
	ARThrow::SamplePath(Start, Velocity, LowGravity, 10, 0.4, 0.0, Points);
	TestEqual(TEXT("stops at the ground crossing"), Points.Num(), 4);
	if (Points.Num() == 4)
	{
		TestTrue(TEXT("first point is the start"), Points[0].Equals(Start, 0.001));
		TestTrue(TEXT("second point"), Points[1].Equals(FVector(40.0, 0.0, 24.0), 0.01));
		TestTrue(TEXT("third point"), Points[2].Equals(FVector(80.0, 0.0, 16.0), 0.01));
		TestTrue(TEXT("last point sits on the ground"), Points[3].Equals(FVector(96.0, 0.0, 0.0), 0.01));
	}

	bool bAllFinite = true;
	for (const FVector& Point : Points)
	{
		bAllFinite &= IsFinite(Point);
	}
	TestTrue(TEXT("no NaN in the preview"), bAllFinite);

	ARThrow::SamplePath(Start, Velocity, LowGravity, 3, 0.4, 0.0, Points);
	TestEqual(TEXT("Count caps the points before the ground"), Points.Num(), 3);

	ARThrow::SamplePath(Start, Velocity, LowGravity, 1, 0.4, 0.0, Points);
	TestEqual(TEXT("Count 1 is only the start"), Points.Num(), 1);

	ARThrow::SamplePath(Start, Velocity, LowGravity, 0, 0.4, 0.0, Points);
	TestEqual(TEXT("Count 0 is empty"), Points.Num(), 0);

	// Thrown from below the ground: nothing past the start is previewed.
	ARThrow::SamplePath(FVector(0.0, 0.0, -50.0), FVector(0.0, 0.0, -10.0), LowGravity, 5, 0.4, 0.0, Points);
	TestEqual(TEXT("start below the ground is only the start"), Points.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowLaunchTowardTest, "ActionRoguelike.Throw.LaunchToward", AR_TEST_FLAGS)
bool FARThrowLaunchTowardTest::RunTest(const FString& Parameters)
{
	const FVector Start(0.0, 0.0, 100.0);
	const double Speed = 1500.0;

	// In reach: the same velocity SolveLaunch gives.
	const FVector Near(1000.0, 500.0, 0.0);
	FVector Solved;
	TestTrue(TEXT("near target is in reach"), ARThrow::SolveLaunch(Start, Near, Speed, WorldGravity, Solved));
	TestTrue(TEXT("in reach: the solved velocity"), ARThrow::LaunchToward(Start, Near, Speed, WorldGravity).Equals(Solved, 1e-6));

	// Out of reach (max flat range is Speed^2 / g = 2250 cm): straight at the target, at full speed, falling short below it.
	const FVector Far(6000.0, -8000.0, 0.0);
	const FVector Velocity = ARThrow::LaunchToward(Start, Far, Speed, WorldGravity);
	TestTrue(TEXT("out of reach: straight at the target, full speed"), Velocity.Equals((Far - Start).GetSafeNormal() * Speed, 1e-6));

	// No gravity (a bullet-like throw): straight at the target at full speed.
	TestTrue(TEXT("no gravity: straight at the target"), ARThrow::LaunchToward(Start, Near, Speed, 0.0).Equals((Near - Start).GetSafeNormal() * Speed, 1e-6));

	// Out of reach straight above: straight up.
	TestTrue(TEXT("unreachable point straight above: straight up"), ARThrow::LaunchToward(Start, FVector(0.0, 0.0, 1e6), Speed, WorldGravity).Equals(FVector(0.0, 0.0, Speed), 1e-6));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowKeepsStandingPoseTest, "ActionRoguelike.Throw.KeepsStandingPose", AR_TEST_FLAGS)
bool FARThrowKeepsStandingPoseTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("still and not turned"), ARThrow::KeepsStandingPose(true, 30.0, 30.0, 15.0));
	TestTrue(TEXT("turned up to the tolerance"), ARThrow::KeepsStandingPose(true, 30.0, 45.0, 15.0));
	TestFalse(TEXT("turned past the tolerance"), ARThrow::KeepsStandingPose(true, 30.0, 46.0, 15.0));
	TestFalse(TEXT("moving"), ARThrow::KeepsStandingPose(false, 30.0, 30.0, 15.0));
	// 179 to -179 is a 2 degree turn across the wrap, not 358.
	TestTrue(TEXT("turn across +-180"), ARThrow::KeepsStandingPose(true, 179.0, -179.0, 15.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowPullPointTest, "ActionRoguelike.Throw.PullPoint", AR_TEST_FLAGS)
bool FARThrowPullPointTest::RunTest(const FString& Parameters)
{
	const FVector From(1000.0, 0.0, 10.0);
	const FVector To(60.0, 0.0, 150.0);
	TestTrue(TEXT("starts where the prop lay"), ARThrow::PullPoint(From, To, 0.0, 40.0, 8.0).Equals(From, 1e-6));
	TestTrue(TEXT("lifted straight up first"), ARThrow::PullPoint(From, To, ARThrow::PullLiftShare, 40.0, 8.0).Equals(From + FVector(0.0, 0.0, 40.0), 1e-6));
	TestTrue(TEXT("ends at the hand"), ARThrow::PullPoint(From, To, 1.0, 40.0, 8.0).Equals(To, 1e-6));
	// The overshoot peaks at 64% of the flight part.
	const double Peak = ARThrow::PullLiftShare + 0.636 * (1.0 - ARThrow::PullLiftShare);
	const FVector Past = ARThrow::PullPoint(From, To, Peak, 40.0, 8.0);
	TestTrue(FString::Printf(TEXT("passes the hand by about the overshoot (%.2f cm)"), FVector::Dist(Past, To)), FMath::IsNearlyEqual(FVector::Dist(Past, To), 8.0, 0.1));
	TestTrue(TEXT("past it, towards the body"), Past.X < To.X);
	TestTrue(TEXT("same overshoot for a short pull"), FMath::IsNearlyEqual(FVector::Dist(ARThrow::PullPoint(FVector(150.0, 0.0, 10.0), To, Peak, 40.0, 8.0), To), 8.0, 0.1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowGrabScoreTest, "ActionRoguelike.Throw.GrabScore", AR_TEST_FLAGS)
bool FARThrowGrabScoreTest::RunTest(const FString& Parameters)
{
	const FVector Eye(0.0, 0.0, 160.0);
	const FVector Ahead(1.0, 0.0, 0.0);
	const FVector Feet(0.0, 0.0, 90.0);
	const auto Score = [&](const FVector& Prop) { return ARThrow::GrabScore(Eye, Ahead, Feet, Prop, 3.0); };
	const FVector DeadAhead(500.0, 0.0, 160.0);
	TestTrue(TEXT("dead ahead: only the distance counts, 3 per meter"), FMath::IsNearlyEqual(Score(DeadAhead), 3.0 * FVector::Dist(Feet, DeadAhead) / 100.0, 0.01));
	TestTrue(TEXT("90 degrees off at the same distance adds 90"), FMath::IsNearlyEqual(Score(FVector(0.0, 500.0, 160.0)) - Score(DeadAhead), 90.0, 0.01));
	TestTrue(TEXT("a prop 10 m ahead beats one 2 m to the side"), Score(FVector(1000.0, 0.0, 100.0)) < Score(FVector(0.0, 200.0, 100.0)));
	TestTrue(TEXT("of two on the centre line, the nearer wins"), Score(FVector(300.0, 0.0, 160.0)) < Score(FVector(900.0, 0.0, 160.0)));
	TestTrue(TEXT("one behind scores worst"), Score(FVector(-200.0, 0.0, 100.0)) > Score(FVector(0.0, 300.0, 100.0)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowWindupPullTest, "ActionRoguelike.Throw.WindupPull", AR_TEST_FLAGS)
bool FARThrowWindupPullTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("starts at the hold"), ARThrow::WindupPull(0.0), 0.0);
	TestEqual(TEXT("fully back"), ARThrow::WindupPull(ARThrow::WindupBackShare), 1.0);
	TestEqual(TEXT("at the release point at the release"), ARThrow::WindupPull(1.0), 0.0);
	TestTrue(TEXT("forward speed grows towards the release"), ARThrow::WindupPull(0.95) - ARThrow::WindupPull(1.0) > ARThrow::WindupPull(0.6) - ARThrow::WindupPull(0.65));
	double MaxDrift = 0.0;
	for (int32 Step = 0; Step < 400; ++Step)
	{
		const FVector Drift = ARThrow::HoverDrift(Step * 0.05, 1.5);
		MaxDrift = FMath::Max(MaxDrift, Drift.GetAbsMax());
	}
	TestTrue(FString::Printf(TEXT("hover drift stays within its amplitude (%.2f)"), MaxDrift), MaxDrift <= 1.5 + 1e-9 && MaxDrift > 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowStyleUpperBodyForTest, "ActionRoguelike.Throw.StyleUpperBodyFor", AR_TEST_FLAGS)
bool FARThrowStyleUpperBodyForTest::RunTest(const FString& Parameters)
{
	UARThrowStyle* Style = NewObject<UARThrowStyle>();
	auto Make = [](const TCHAR* Name) { return NewObject<UAnimMontage>(GetTransientPackage(), Name); };
	Style->HoldStartMontage = Make(TEXT("HoldStart"));
	Style->HoldMontage = Make(TEXT("Hold"));
	Style->UpperBodyMontage = Make(TEXT("Throw"));
	Style->HoldStartStandingMontage = Make(TEXT("HoldStartStanding"));
	Style->HoldStandingMontage = Make(TEXT("HoldStanding"));
	Style->StandingMontage = Make(TEXT("ThrowStanding"));

	TestTrue(TEXT("standing hold start -> hold start"), Style->GetUpperBodyFor(Style->HoldStartStandingMontage) == Style->HoldStartMontage);
	TestTrue(TEXT("standing hold -> hold"), Style->GetUpperBodyFor(Style->HoldStandingMontage) == Style->HoldMontage);
	TestTrue(TEXT("standing throw -> throw"), Style->GetUpperBodyFor(Style->StandingMontage) == Style->UpperBodyMontage);
	TestNull(TEXT("an upper-body montage has no counterpart"), Style->GetUpperBodyFor(Style->HoldMontage));
	TestNull(TEXT("null"), Style->GetUpperBodyFor(nullptr));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
