// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Animation/ARTraversalClip.h"
#include "Core/ARParkour.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	ARParkour::FObstacle Wall(float Height, float Thickness = 40.f)
	{
		ARParkour::FObstacle Obstacle;
		Obstacle.Height = Height;
		Obstacle.Thickness = Thickness;
		Obstacle.ClearanceAbove = 300.f;
		Obstacle.bLandingBehind = true;
		return Obstacle;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourVaultTest, "ActionRoguelike.Parkour.Vault", AR_TEST_FLAGS)
bool FARParkourVaultTest::RunTest(const FString& Parameters)
{
	using ARParkour::EMove;
	TestTrue(TEXT("height 50 is the lowest vault"), ARParkour::Classify(Wall(50.f)) == EMove::Vault);
	TestTrue(TEXT("height 90 vaults"), ARParkour::Classify(Wall(90.f)) == EMove::Vault);
	TestTrue(TEXT("height 95 is the highest vault"), ARParkour::Classify(Wall(95.f)) == EMove::Vault);
	TestTrue(TEXT("thickness 59 still vaults"), ARParkour::Classify(Wall(90.f, 59.f)) == EMove::Vault);
	TestTrue(TEXT("thickness 60 is climbed onto instead"), ARParkour::Classify(Wall(90.f, 60.f)) == EMove::Mantle);
	TestTrue(TEXT("a very long low obstacle is climbed onto"), ARParkour::Classify(Wall(90.f, 600.f)) == EMove::Mantle);
	TestTrue(TEXT("but too low to climb onto is still nothing"), ARParkour::Classify(Wall(49.f, 600.f)) == EMove::None);

	ARParkour::FObstacle NoLanding = Wall(90.f);
	NoLanding.bLandingBehind = false;
	TestTrue(TEXT("no floor behind: no vault, climb onto it"), ARParkour::Classify(NoLanding) == EMove::Mantle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourBoxDistanceTest, "ActionRoguelike.Parkour.BoxDistance", AR_TEST_FLAGS)
bool FARParkourBoxDistanceTest::RunTest(const FString& Parameters)
{
	const FBox Box(FVector(0.f, 0.f, 0.f), FVector(100.f, 100.f, 100.f));
	FVector N;
	TestEqual(TEXT("10 cm in front of the -X face"), ARParkour::BoxSignedDistance(FVector(-10.f, 50.f, 50.f), Box, N), 10.f);
	TestTrue(TEXT("normal points away from the face"), N.Equals(FVector(-1.f, 0.f, 0.f)));
	TestEqual(TEXT("10 cm above the top"), ARParkour::BoxSignedDistance(FVector(50.f, 50.f, 110.f), Box, N), 10.f);
	TestTrue(TEXT("normal up"), N.Equals(FVector(0.f, 0.f, 1.f)));
	TestEqual(TEXT("3 cm inside the top: negative, out through the top"), ARParkour::BoxSignedDistance(FVector(50.f, 50.f, 97.f), Box, N), -3.f);
	TestTrue(TEXT("normal up from inside"), N.Equals(FVector(0.f, 0.f, 1.f)));
	TestEqual(TEXT("a segment clear of the box does not penetrate"), ARParkour::SegmentPenetration(FVector(-50.f, 50.f, 50.f), FVector(-30.f, 50.f, 50.f), 5.f, Box, N), 0.f);
	TestEqual(TEXT("a capsule of radius 5 touching a face by 2 cm penetrates 3 cm"), ARParkour::SegmentPenetration(FVector(-2.f, 50.f, 50.f), FVector(-2.f, 60.f, 50.f), 5.f, Box, N), 3.f);
	TestTrue(TEXT("pushed out along -X"), N.Equals(FVector(-1.f, 0.f, 0.f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourCloseTest, "ActionRoguelike.Parkour.TooClose", AR_TEST_FLAGS)
bool FARParkourCloseTest::RunTest(const FString& Parameters)
{
	using ARParkour::EMove;
	TestTrue(TEXT("a 200 cm mantle at 60 cm is too close"), ARParkour::MantleTooClose(EMove::Mantle, 200.f, 60.f));
	TestTrue(TEXT("a 150 cm mantle at 79 cm is too close"), ARParkour::MantleTooClose(EMove::Mantle, 150.f, 79.f));
	TestFalse(TEXT("a 150 cm mantle at 80 cm is fine"), ARParkour::MantleTooClose(EMove::Mantle, 150.f, 80.f));
	TestFalse(TEXT("a 110 cm mantle at 60 cm is fine"), ARParkour::MantleTooClose(EMove::Mantle, 110.f, 60.f));
	TestFalse(TEXT("a vault is never checked"), ARParkour::MantleTooClose(EMove::Vault, 90.f, 20.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourMantleTest, "ActionRoguelike.Parkour.Mantle", AR_TEST_FLAGS)
bool FARParkourMantleTest::RunTest(const FString& Parameters)
{
	using ARParkour::EMove;
	TestTrue(TEXT("just above the vault limit mantles"), ARParkour::Classify(Wall(96.f)) == EMove::Mantle);
	TestTrue(TEXT("height 200 mantles"), ARParkour::Classify(Wall(200.f)) == EMove::Mantle);
	TestTrue(TEXT("height 260 mantles (the climbing clip)"), ARParkour::Classify(Wall(260.f)) == EMove::Mantle);
	TestTrue(TEXT("height 275 is the highest mantle"), ARParkour::Classify(Wall(275.f)) == EMove::Mantle);
	TestTrue(TEXT("height 276 is too high"), ARParkour::Classify(Wall(276.f)) == EMove::None);
	TestTrue(TEXT("a thick block can be mantled"), ARParkour::Classify(Wall(200.f, 600.f)) == EMove::Mantle);

	ARParkour::FObstacle NoLanding = Wall(200.f);
	NoLanding.bLandingBehind = false;
	TestTrue(TEXT("mantle does not need floor behind"), ARParkour::Classify(NoLanding) == EMove::Mantle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourRejectTest, "ActionRoguelike.Parkour.Rejected", AR_TEST_FLAGS)
bool FARParkourRejectTest::RunTest(const FString& Parameters)
{
	using ARParkour::EMove;
	TestTrue(TEXT("height 49 is too low"), ARParkour::Classify(Wall(49.f)) == EMove::None);
	TestTrue(TEXT("height 0 is a floor"), ARParkour::Classify(Wall(0.f)) == EMove::None);

	ARParkour::FObstacle LowCeiling = Wall(90.f);
	LowCeiling.ClearanceAbove = 191.f;
	TestTrue(TEXT("clearance 191 is not enough"), ARParkour::Classify(LowCeiling) == EMove::None);
	LowCeiling.ClearanceAbove = 192.f;
	TestTrue(TEXT("clearance 192 is enough"), ARParkour::Classify(LowCeiling) == EMove::Vault);

	ARParkour::FObstacle Ramp = Wall(200.f);
	Ramp.SurfaceSlopeDegrees = 31.f;
	TestTrue(TEXT("slope 31 is not standable"), ARParkour::Classify(Ramp) == EMove::None);
	Ramp.SurfaceSlopeDegrees = 30.f;
	TestTrue(TEXT("slope 30 is standable"), ARParkour::Classify(Ramp) == EMove::Mantle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourPickClipTest, "ActionRoguelike.Parkour.PickClip", AR_TEST_FLAGS)
bool FARParkourPickClipTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	const TArray<FClipRule> Rules = {
		{EMove::Vault, 50.f, 120.f, EVariant::Stand},   // 0
		{EMove::Vault, 50.f, 120.f, EVariant::Run},     // 1
		{EMove::Mantle, 120.f, 170.f, EVariant::Stand}, // 2
		{EMove::Mantle, 120.f, 170.f, EVariant::Run},   // 3
		{EMove::Mantle, 170.f, 240.f, EVariant::Walk},  // 4
	};

	TestEqual(TEXT("vault, run: the run clip"), PickClip(Rules, EMove::Vault, 90.f, EVariant::Run), 1);
	TestEqual(TEXT("vault, stand: the stand clip"), PickClip(Rules, EMove::Vault, 90.f, EVariant::Stand), 0);
	TestEqual(TEXT("vault, walk: no walk clip, the first of the two nearest wins"), PickClip(Rules, EMove::Vault, 90.f, EVariant::Walk), 0);
	TestEqual(TEXT("low mantle, run"), PickClip(Rules, EMove::Mantle, 150.f, EVariant::Run), 3);
	TestEqual(TEXT("high mantle has only a walk clip, so run uses it"), PickClip(Rules, EMove::Mantle, 200.f, EVariant::Run), 4);

	TestEqual(TEXT("height 120 is still a vault"), PickClip(Rules, EMove::Vault, 120.f, EVariant::Stand), 0);
	TestEqual(TEXT("height 130 has no vault clip"), PickClip(Rules, EMove::Vault, 130.f, EVariant::Stand), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("height 170 belongs to both mantle ranges, the better variant wins"), PickClip(Rules, EMove::Mantle, 170.f, EVariant::Stand), 2);
	TestEqual(TEXT("height 241 has no clip"), PickClip(Rules, EMove::Mantle, 241.f, EVariant::Stand), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("no move, no clip"), PickClip(Rules, EMove::None, 90.f, EVariant::Stand), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("empty table"), PickClip(TArray<FClipRule>(), EMove::Vault, 90.f, EVariant::Stand), static_cast<int32>(INDEX_NONE));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourVariantTest, "ActionRoguelike.Parkour.VariantForSpeed", AR_TEST_FLAGS)
bool FARParkourVariantTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	TestTrue(TEXT("0 is stand"), VariantForSpeed(0.f) == EVariant::Stand);
	TestTrue(TEXT("49.9 is stand"), VariantForSpeed(49.9f) == EVariant::Stand);
	TestTrue(TEXT("50 is walk"), VariantForSpeed(50.f) == EVariant::Walk);
	TestTrue(TEXT("299 is walk"), VariantForSpeed(299.f) == EVariant::Walk);
	TestTrue(TEXT("300 is run"), VariantForSpeed(300.f) == EVariant::Run);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourVariantAllowedTest, "ActionRoguelike.Parkour.VariantAllowedForSpeed", AR_TEST_FLAGS)
bool FARParkourVariantAllowedTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	TestFalse(TEXT("a crouched walk (150) does not get the run clip"), VariantAllowedForSpeed(EVariant::Run, 150.f));
	TestTrue(TEXT("a crouched walk gets the walk clip"), VariantAllowedForSpeed(EVariant::Walk, 150.f));
	TestTrue(TEXT("a run may use a slower clip"), VariantAllowedForSpeed(EVariant::Walk, 450.f));
	TestTrue(TEXT("a run gets the run clip"), VariantAllowedForSpeed(EVariant::Run, 300.f));
	TestFalse(TEXT("standing does not get the walk clip"), VariantAllowedForSpeed(EVariant::Walk, 0.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourWindowSillTest, "ActionRoguelike.Parkour.WindowSill", AR_TEST_FLAGS)
bool FARParkourWindowSillTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	TestTrue(TEXT("a wall that is vaulted"), ARMoveNeeds::IsVault(100.0, 20.0));
	TestTrue(TEXT("the deepest and highest of them"), ARMoveNeeds::IsVault(145.0, 59.0));
	TestFalse(TEXT("too deep: climbed onto"), ARMoveNeeds::IsVault(100.0, 60.0));
	TestFalse(TEXT("too high: climbed onto"), ARMoveNeeds::IsVault(146.0, 20.0));
	TestFalse(TEXT("a step"), ARMoveNeeds::IsVault(49.0, 20.0));
	TestTrue(TEXT("a crouched body's window is enough at 100 cm"), WindowMinOpening(100.0) <= 130.f);
	TestTrue(TEXT("the high vault raises a hand"), WindowMinOpening(140.0) > 135.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMoveNeedsTest, "ActionRoguelike.Parkour.MoveNeeds", AR_TEST_FLAGS)
bool FARMoveNeedsTest::RunTest(const FString& Parameters)
{
	using namespace ARMoveNeeds;
	TestTrue(TEXT("every move ends where the next higher one starts, or later"), Mantle.MaxHeight >= Climb.MinHeight && Climb.MaxHeight >= Hang.MinHeight && Hang.MaxHeight >= WallRun.MinHeight);

	TestTrue(TEXT("a run that has only just begun climbs as a walk does"), GetClipSpeed(300.0, 100.0, 300.0) < RunUpMinSpeed && GetClipSpeed(449.0, 300.0, 300.0) < RunUpMinSpeed);
	TestTrue(TEXT("so it vaults a fence"), GetClipSpeed(300.0, 80.0, 45.0) < RunUpMinSpeed && GetClipSpeed(300.0, 120.0, 45.0) < RunUpMinSpeed);
	TestEqual(TEXT("but not a higher one: a walk has only the standing vault there"), GetClipSpeed(300.0, 130.0, 45.0), 300.0);
	TestEqual(TEXT("a thin wall too high to vault is climbed"), GetClipSpeed(300.0, 180.0, 45.0), RunUpMinSpeed - 1.0);
	TestEqual(TEXT("a jog keeps its clip"), GetClipSpeed(RunClipMinSpeed, 100.0, 300.0), RunClipMinSpeed);
	TestEqual(TEXT("so does a walk"), GetClipSpeed(200.0, 100.0, 300.0), 200.0);

	TestEqual(TEXT("a walk goes up close before it reaches up"), GetHangDistance(200.0), GetHangDistance(0.0));
	TestTrue(TEXT("a faster body reaches from farther"), GetHangDistance(200.0) < GetHangDistance(300.0) && GetHangDistance(300.0) < Hang.MaxDistance);
	TestEqual(TEXT("a run from the whole distance"), GetHangDistance(WallRun.MinSpeed), Hang.MaxDistance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourTakeoffRunUpTest, "ActionRoguelike.Parkour.TakeoffRunUp", AR_TEST_FLAGS)
bool FARParkourTakeoffRunUpTest::RunTest(const FString& Parameters)
{
	using ARMoveNeeds::TakeoffRunUp;
	TestEqual(TEXT("a walk stops short of the standing vault"), TakeoffRunUp(200.0, 130.0, 20.0, 150.0), 55.0);
	TestEqual(TEXT("close enough for it"), TakeoffRunUp(200.0, 130.0, 20.0, 95.0), 0.0);
	TestEqual(TEXT("a lower wall has a walking clip"), TakeoffRunUp(200.0, 125.0, 20.0, 150.0), 0.0);
	TestEqual(TEXT("a walk climbs onto a deep wall from anywhere"), TakeoffRunUp(200.0, 120.0, 300.0, 215.0), 0.0);
	TestEqual(TEXT("a run goes closer before it climbs"), TakeoffRunUp(720.0, 120.0, 300.0, 373.0), 33.0);
	TestEqual(TEXT("a run vaults from anywhere"), TakeoffRunUp(720.0, 120.0, 20.0, 373.0), 0.0);
	TestEqual(TEXT("so does a high climb"), TakeoffRunUp(720.0, 180.0, 300.0, 373.0), 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourStartsAtTakeoffTest, "ActionRoguelike.Parkour.StartsAtTakeoff", AR_TEST_FLAGS)
bool FARParkourStartsAtTakeoffTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	TestTrue(TEXT("a sprint into a run vault starts at the takeoff"), StartsAtTakeoff(EMove::Vault, EVariant::Run, 650.f, 550.f));
	TestFalse(TEXT("a jog plays the run clip's approach"), StartsAtTakeoff(EMove::Vault, EVariant::Run, 450.f, 550.f));
	TestFalse(TEXT("a sprint into a stand clip keeps its step in"), StartsAtTakeoff(EMove::Vault, EVariant::Stand, 650.f, 550.f));
	TestFalse(TEXT("a sprint into a walk clip keeps its step in"), StartsAtTakeoff(EMove::Vault, EVariant::Walk, 650.f, 550.f));
	TestFalse(TEXT("a sprinting mantle keeps its approach: the hands must reach the edge"), StartsAtTakeoff(EMove::Mantle, EVariant::Run, 650.f, 550.f));
	TestTrue(TEXT("from exactly the threshold"), StartsAtTakeoff(EMove::Vault, EVariant::Run, 550.f, 550.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourReachTimeTest, "ActionRoguelike.Parkour.Traversal.ReachTime", AR_TEST_FLAGS)
bool FARParkourReachTimeTest::RunTest(const FString& Parameters)
{
	FARTraversalClip Clip;
	Clip.WarpEnd = 0.58f;
	TestEqual(TEXT("no contact"), Clip.GetReachTime(), 0.f);
	Clip.HandOverEdge = 8 * ARTraversalClip::SampleSeconds;
	TestEqual(TEXT("no contact at the edge: when the hand passes over it"), Clip.GetReachTime(), Clip.HandOverEdge);
	TestEqual(TEXT("which is no contact"), Clip.GetContactTime(), 0.f);
	// Manny Rfoot: one left wrist sample, two consecutive right wrist samples.
	Clip.HandStart[0] = Clip.HandEnd[0] = 16 * ARTraversalClip::SampleSeconds;
	TestEqual(TEXT("one sample leaves it at that"), Clip.GetReachTime(), Clip.HandOverEdge);
	Clip.HandOverEdge = 0.f;
	TestEqual(TEXT("one sample cannot trigger a warp"), Clip.GetReachTime(), 0.f);
	Clip.HandStart[1] = 15 * ARTraversalClip::SampleSeconds;
	Clip.HandEnd[1] = Clip.HandStart[0];
	TestEqual(TEXT("body reaches the ledge on the first right sample"), Clip.GetReachTime(), Clip.HandStart[1]);
	TestEqual(TEXT("which is a contact"), Clip.GetContactTime(), Clip.HandStart[1]);
	TestFalse(TEXT("brief touch does not pin either wrist"), Clip.HasHandContact(0) || Clip.HasHandContact(1));
	Clip.WarpEnd = Clip.HandStart[1];
	TestEqual(TEXT("no brief fallback at or after the warp end"), Clip.GetReachTime(), 0.f);
	Clip.WarpEnd = 0.58f;
	Clip.HandEnd[0] = 19 * ARTraversalClip::SampleSeconds;
	TestEqual(TEXT("a sustained hold takes priority over the earlier touch"), Clip.GetReachTime(), Clip.HandStart[0]);
	Clip.HandEnd[1] = Clip.HandEnd[0];
	TestEqual(TEXT("earliest of two sustained holds"), Clip.GetReachTime(), Clip.HandStart[1]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourSettleTimeTest, "ActionRoguelike.Parkour.Traversal.SettleTime", AR_TEST_FLAGS)
bool FARParkourSettleTimeTest::RunTest(const FString& Parameters)
{
	using ARTraversalClip::SampleSeconds;
	// A vault over a 100 cm wall: on the floor until frame 2, up to the top at frame 6, down again.
	FARTraversalClip Vault;
	Vault.WarpEnd = 1.5f * SampleSeconds;
	Vault.LedgeAboveRoot = {100.f, 100.f, 100.f, 75.f, 50.f, 25.f, 0.f, 50.f, 100.f};
	TestEqual(TEXT("60 cm wall: once the clip is 40 cm up"), Vault.GetSettleTime(60.f), 4 * SampleSeconds);
	TestEqual(TEXT("90 cm wall: sooner"), Vault.GetSettleTime(90.f), 3 * SampleSeconds);
	TestEqual(TEXT("the clip's own wall: first sample after the warp"), Vault.GetSettleTime(100.f), 2 * SampleSeconds);
	TestEqual(TEXT("a ledge under the clip's lowest"), Vault.GetSettleTime(-10.f), 0.f);
	TestEqual(TEXT("nothing sampled"), FARTraversalClip().GetSettleTime(60.f), 0.f);

	FARTraversalClip Climb;
	Climb.WarpEnd = Vault.WarpEnd;
	Climb.RiseEnd = 6 * SampleSeconds;
	Climb.LedgeAboveRootAtWarpEnd = 100.f;
	Climb.LedgeAboveRoot = {100.f, 100.f, 100.f, 75.f, 50.f, 25.f, 0.f};
	// The feet clear the floor under a 60 cm wall at frame 3, and one swings below it again at frame 4.
	Climb.LedgeAboveLowest = {100.f, 100.f, 100.f, 60.f, 70.f, 45.f, 0.f};
	TestEqual(TEXT("a climb waits until no foot goes under the floor again"), Climb.GetSettleTime(60.f), 5 * SampleSeconds);
	TestEqual(TEXT("a higher ledge: sooner"), Climb.GetSettleTime(72.f), 3 * SampleSeconds);
	TestEqual(TEXT("a ledge the clip never clears: its whole rise"), Climb.GetSettleTime(-10.f), Climb.RiseEnd);
	TestEqual(TEXT("10 cm too high is left to the whole rise"), Climb.GetSettleTime(90.f), Climb.RiseEnd);
	Climb.LedgeAboveLowest = {70.f, 70.f, 70.f, 60.f, 50.f, 25.f, 0.f};
	TestEqual(TEXT("not before the warp has ended"), Climb.GetSettleTime(75.f), 2 * SampleSeconds);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourSprintEntryTest, "ActionRoguelike.Parkour.Traversal.SprintEntry", AR_TEST_FLAGS)
bool FARParkourSprintEntryTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	TestEqual(TEXT("starts at the run's speed"), 600.f * SprintEntryPlayRate(720.f, 600.f, 0.f), 720.f, 0.1f);
	TestEqual(TEXT("ends at the clip's own"), SprintEntryPlayRate(720.f, 600.f, SprintEntrySeconds), 1.f, 0.001f);
	TestEqual(TEXT("never faster than still looks right"), SprintEntryPlayRate(720.f, 100.f, 0.f), SprintEntryMaxPlayRate);
	TestEqual(TEXT("a clip standing still does not divide by zero"), SprintEntryPlayRate(720.f, 0.f, 0.f), SprintEntryMaxPlayRate);
	TestEqual(TEXT("a clip faster than the run is not slowed down"), SprintEntryPlayRate(600.f, 700.f, 0.f), 1.f);
	TestEqual(TEXT("a jog plays the clip as made"), SprintEntryPlayRate(515.f, 400.f, 0.f), 1.f);
	float Last = SprintEntryPlayRate(720.f, 500.f, 0.f);
	for (float Seconds = 1.f / 60.f; Seconds < SprintEntrySeconds; Seconds += 1.f / 60.f)
	{
		const float Rate = SprintEntryPlayRate(720.f, 500.f, Seconds);
		TestTrue(FString::Printf(TEXT("%.2f s: slows by less than 25 cm/s a frame"), Seconds), Rate <= Last && 500.f * (Last - Rate) < 25.f);
		Last = Rate;
	}

	// 10 cm a sample towards the ledge, warped from 0.1 to 0.3 s; the clip ends that window 30 cm in front of the ledge.
	FARTraversalClip Clip;
	Clip.WarpStart = 0.1f;
	Clip.WarpEnd = 0.3f;
	Clip.LedgeAheadAtWarpEnd = 30.f;
	for (int32 Frame = 0; Frame < 13; ++Frame)
	{
		Clip.LedgeAhead.Add(120.f - 10.f * Frame);
	}
	TestEqual(TEXT("approach speed"), Clip.GetApproachSpeed(0.05f), 300.f, 0.1f);
	TestEqual(TEXT("no speed past the clip's end"), Clip.GetApproachSpeed(5.f), 0.f);
	TestEqual(TEXT("before the window the clip moves as made"), Clip.GetWarpScale(0.05f, 200.f), 1.f);
	TestEqual(TEXT("twice as far to go as the clip"), Clip.GetWarpScale(0.2f, 90.f), 2.f, 0.01f);
	TestEqual(TEXT("half as far"), Clip.GetWarpScale(0.2f, 45.f), 0.5f, 0.01f);
	TestEqual(TEXT("already closer than the clip gets"), Clip.GetWarpScale(0.2f, 10.f), 0.f);
	TestEqual(TEXT("after the window"), Clip.GetWarpScale(0.35f, 90.f), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourHandWeightTest, "ActionRoguelike.Parkour.HandIK.Weight", AR_TEST_FLAGS)
bool FARParkourHandWeightTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	// Window 1.0 .. 1.5 with a 0.2 s ramp on each side.
	TestEqual(TEXT("long before the window"), HandWeight(0.5f, 1.0f, 1.5f, 0.2f), 0.f);
	TestEqual(TEXT("ramp starts at Start - Ramp"), HandWeight(0.8f, 1.0f, 1.5f, 0.2f), 0.f);
	TestEqual(TEXT("halfway up the ramp"), HandWeight(0.9f, 1.0f, 1.5f, 0.2f), 0.5f, 0.001f);
	TestEqual(TEXT("full at Start"), HandWeight(1.0f, 1.0f, 1.5f, 0.2f), 1.f);
	TestEqual(TEXT("full inside"), HandWeight(1.25f, 1.0f, 1.5f, 0.2f), 1.f);
	TestEqual(TEXT("full at End"), HandWeight(1.5f, 1.0f, 1.5f, 0.2f), 1.f);
	TestEqual(TEXT("halfway down the ramp"), HandWeight(1.6f, 1.0f, 1.5f, 0.2f), 0.5f, 0.001f);
	TestEqual(TEXT("gone at End + Ramp"), HandWeight(1.7f, 1.0f, 1.5f, 0.2f), 0.f);
	TestEqual(TEXT("no ramp: a step"), HandWeight(0.99f, 1.0f, 1.5f, 0.f), 0.f);
	TestEqual(TEXT("no window (End <= Start): the animation keeps the hand"), HandWeight(1.0f, 1.0f, 1.0f, 0.2f), 0.f);
	TestEqual(TEXT("inverted window"), HandWeight(1.2f, 1.5f, 1.0f, 0.2f), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourHandReachTest, "ActionRoguelike.Parkour.HandIK.Reach", AR_TEST_FLAGS)
bool FARParkourHandReachTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	constexpr float Arm = 55.f;
	constexpr float Middle = 0.5f * (HandReachFull + HandReachNone);
	TestEqual(TEXT("goal at the shoulder"), HandReachWeight(0.f, Arm), 1.f);
	TestEqual(TEXT("goal a little past the fingers"), HandReachWeight(Arm * HandReachFull, Arm), 1.f, 0.001f);
	TestEqual(TEXT("halfway through letting go"), HandReachWeight(Arm * Middle, Arm), 0.5f, 0.001f);
	TestEqual(TEXT("goal out of reach"), HandReachWeight(Arm * HandReachNone, Arm), 0.f, 0.001f);
	TestEqual(TEXT("far away"), HandReachWeight(Arm * 10.f, Arm), 0.f);
	TestEqual(TEXT("a longer arm reaches the same goal"), HandReachWeight(Arm * HandReachNone, Arm * HandReachNone), 1.f);
	TestEqual(TEXT("no arm bones: the window alone decides"), HandReachWeight(100.f, 0.f), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourHandCandidateTest, "ActionRoguelike.Parkour.HandIK.Candidate", AR_TEST_FLAGS)
bool FARParkourHandCandidateTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	const FVector Edge(100.f, 0.f, 150.f);

	// Facing +X: right is +Y (UE's X forward, Y right), so side -1 is the left hand at -Y.
	const FVector Left = HandCandidate(Edge, FVector::ForwardVector, -1, 20.f, 5.f);
	const FVector Right = HandCandidate(Edge, FVector::ForwardVector, 1, 20.f, 5.f);
	TestTrue(TEXT("left hand: 5 cm onto the top, 20 cm to the left"), Left.Equals(FVector(105.f, -20.f, 150.f), 0.01f));
	TestTrue(TEXT("right hand: 5 cm onto the top, 20 cm to the right"), Right.Equals(FVector(105.f, 20.f, 150.f), 0.01f));

	// Facing +Y: right is -X.
	const FVector RightY = HandCandidate(Edge, FVector::RightVector, 1, 20.f, 5.f);
	TestTrue(TEXT("rotated wall: the offsets follow the move direction"), RightY.Equals(FVector(80.f, 5.f, 150.f), 0.01f));

	// A tilted direction is flattened: the target stays on the edge height.
	const FVector Tilted = HandCandidate(Edge, FVector(1.f, 0.f, 0.5f), 1, 20.f, 5.f);
	TestEqual(TEXT("height is the edge height"), Tilted.Z, 150.0, 0.01);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourLedgeClearanceTest, "ActionRoguelike.Parkour.IK.LedgeClearance", AR_TEST_FLAGS)
bool FARParkourLedgeClearanceTest::RunTest(const FString& Parameters)
{
	const FBox Box(FVector(0, -50, -100), FVector(40, 50, 0));
	const FVector Axis = FVector::ForwardVector;
	const FVector Hip(-20, 0, 10);
	const FVector Knee(12, 0, -20);
	const FVector Adjusted = ARParkour::ClearThigh(Box, Axis, Hip, Knee);
	TestTrue(TEXT("knee clears the front face with a margin"), Adjusted.X < 0.0);
	TestTrue(TEXT("thigh length preserved"), FMath::IsNearlyEqual((Adjusted - Hip).Size(), (Knee - Hip).Size()));
	const FVector NearFace(-0.02, 0, -20);
	TestTrue(TEXT("near miss leaves the knee alone"), ARParkour::ClearThigh(Box, Axis, Hip, NearFace).Equals(NearFace));
	const FVector NearHip(-0.02, 0, -5);
	TestTrue(TEXT("hip inside padding retains the unpadded solve"),
		ARParkour::ClearThigh(Box, Axis, NearHip, Knee).Equals(ARParkour::ClearLedge(Box, Axis, NearHip, Knee)));

	// Round 2 right knee at montage time 2.059 s, before the post-rig adjustment.
	const FBox Climb(FVector(1000, -900, -1), FVector(1300, -500, 240));
	const FVector WalkHip(981.739, -685.157, 255.052);
	const FVector WalkKnee(1015.119, -686.576, 227.442);
	const FVector Raised = ARParkour::ClearThigh(Climb, Axis, WalkHip, WalkKnee);
	TestTrue(TEXT("thigh clears the top by one percent of its radius"), FMath::IsNearlyEqual(Raised.Z - Climb.Max.Z, 0.09, 1.e-6));
	TestTrue(TEXT("climb thigh length preserved"), FMath::IsNearlyEqual((Raised - WalkHip).Size(), (WalkKnee - WalkHip).Size()));
	const FVector Elbow(20, 0, 10);
	const FVector Wrist(-10, 0, -10);
	const FVector Hand = ARParkour::ClearLedge(Box, Axis, Elbow, Wrist);
	TestTrue(TEXT("both ends outside but forearm cuts the corner"), Hand.Z >= 0.5 * Hand.X - UE_KINDA_SMALL_NUMBER);
	const FVector Clear(-10, 0, -4);
	TestTrue(TEXT("clear forearm stays still"), ARParkour::ClearLedge(Box, Axis, Elbow, Clear).Equals(Clear));
	const FVector Ball(12, 0, -6);
	const FVector Ankle = ARParkour::ClearLedge(Box, Axis, FVector(5, 0, 40), FVector(15, 0, 3), Ball);
	TestTrue(TEXT("sole clears the top without pitching the foot"), (Ankle + Ball).Z >= -UE_KINDA_SMALL_NUMBER);
	const FVector Behind(55, 0, -15);
	TestTrue(TEXT("past the far face"), ARParkour::ClearLedge(Box, Axis, FVector(46, 0, 10), Behind).Equals(Behind));

	// Synthetic folded leg: the thigh clears the top with a small swing, but the toe must come up too.
	const FVector BentHip(-11.4, 0, 6.3);
	const FVector BentKnee(27.6, 0, -12.6);
	const FVector BentAnkle(-14, 0, -19.8);
	const FVector ToeOffset(13.4, 0, -9.9);
	const FVector NewKnee = ARParkour::ClearThigh(Box, Axis, BentHip, BentKnee);
	const FVector Reach = NewKnee + (BentAnkle - NewKnee).GetSafeNormal() * (BentAnkle - BentKnee).Size();
	const FVector NewAnkle = ARParkour::ClearLedge(Box, Axis, NewKnee, Reach, ToeOffset);
	const double KneeMove = (NewKnee - BentKnee).Size();
	const double AnkleMove = (NewAnkle - BentAnkle).Size();
	TestTrue(TEXT("old combined cap rejects this solution"), KneeMove < 20.0 && AnkleMove > 20.0);
	TestTrue(TEXT("thigh and toe clear the top"), NewKnee.Z >= -UE_KINDA_SMALL_NUMBER && NewAnkle.Z + ToeOffset.Z >= -UE_KINDA_SMALL_NUMBER);
	TestTrue(TEXT("keep the coupled correction"), ARParkour::ShouldApplyClearance(true, KneeMove, AnkleMove, 20.0));
	TestTrue(TEXT("a large knee swing alone also clears"), ARParkour::ShouldApplyClearance(true, 21.0, 0.0, 20.0));
	TestFalse(TEXT("isolated foot still capped"), ARParkour::ShouldApplyClearance(true, 0.0, AnkleMove, 20.0));
	TestFalse(TEXT("arm still capped"), ARParkour::ShouldApplyClearance(false, KneeMove, AnkleMove, 20.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourHandTurnTest, "ActionRoguelike.Parkour.HandIK.FingersOffLedge", AR_TEST_FLAGS)
bool FARParkourHandTurnTest::RunTest(const FString&)
{
	constexpr float Frame = 1.f / 60.f;
	auto Degrees = [](const FQuat& Turn) { return FMath::RadiansToDegrees(Turn.AngularDistance(FQuat::Identity)); };
	const FQuat Small(FVector::RightVector, FMath::DegreesToRadians(10.f));
	TestTrue(TEXT("a small turn is done in one frame"), ARParkour::EaseHandTurn(FQuat::Identity, Small, Frame).Equals(Small, 1.e-3));

	const FQuat Large(FVector::RightVector, FMath::DegreesToRadians(80.f));
	FQuat Turn = ARParkour::EaseHandTurn(FQuat::Identity, Large, Frame);
	TestEqual(TEXT("a large one takes 15 degrees per frame"), Degrees(Turn), 15.0, 0.1);
	for (int32 Step = 0; Step < 10; ++Step)
	{
		Turn = ARParkour::EaseHandTurn(Turn, Large, Frame);
	}
	TestEqual(TEXT("and stops at 45 degrees"), Degrees(Turn), 45.0, 0.1);
	Turn = ARParkour::EaseHandTurn(Turn, FQuat::Identity, Frame);
	TestEqual(TEXT("letting go takes half that speed"), Degrees(Turn), 37.5, 0.1);
	for (int32 Step = 0; Step < 10; ++Step)
	{
		Turn = ARParkour::EaseHandTurn(Turn, FQuat::Identity, Frame);
	}
	TestTrue(TEXT("until nothing is left"), Turn.IsIdentity(0.f));

	// The forearm comes down onto the ledge; turning the fingers up bends the wrist back.
	auto FingersAt = [](double Bend) { return FVector(FMath::Sin(FMath::DegreesToRadians(Bend)), 0.0, -FMath::Cos(FMath::DegreesToRadians(Bend))) * 18.0; };
	auto BendAfter = [&](double Bend, double Up)
	{
		const FVector Forearm(0.0, 0.0, -25.0);
		const FVector Fingers = FingersAt(Bend);
		const FQuat Limited = ARParkour::LimitWristBend(Forearm, Fingers, FQuat(FVector::RightVector, -FMath::DegreesToRadians(Up)));
		return FMath::RadiansToDegrees(FMath::Acos(Forearm.GetSafeNormal().Dot(Limited.RotateVector(Fingers).GetSafeNormal())));
	};
	TestEqual(TEXT("a turn that keeps the wrist under 90 degrees is whole"), BendAfter(60.0, 20.0), 80.0, 0.1);
	TestEqual(TEXT("one past 90 stops there"), BendAfter(70.0, 40.0), 90.0, 1.0);
	TestEqual(TEXT("a wrist already past it is not bent more"), BendAfter(110.0, 20.0), 110.0, 1.0);
	TestEqual(TEXT("but may straighten"), BendAfter(110.0, -20.0), 90.0, 0.1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourFootLiftTest, "ActionRoguelike.Parkour.FootIK.Lift", AR_TEST_FLAGS)
bool FARParkourFootLiftTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	TestEqual(TEXT("sole 10 below the ledge: lift 10"), FootLift(0.f, -10.f, 0.f, 20.f), 10.f);
	TestEqual(TEXT("already lifted 10 and the sole is on the ledge: keep 10"), FootLift(10.f, 0.f, 0.f, 20.f), 10.f);
	TestEqual(TEXT("sole 4 above the ledge after a lift of 10: ease back to 6"), FootLift(10.f, 4.f, 0.f, 20.f), 6.f);
	TestEqual(TEXT("sole well above the ledge: no lift"), FootLift(0.f, 30.f, 0.f, 20.f), 0.f);
	TestEqual(TEXT("capped"), FootLift(0.f, -50.f, 0.f, 20.f), 20.f);
	TestEqual(TEXT("a hovering sole is only pulled down when lowering is allowed"), FootLift(0.f, 9.f, 0.f, 20.f, -15.f), -9.f);
	TestEqual(TEXT("pulling down is capped"), FootLift(0.f, 40.f, 0.f, 20.f, -15.f), -15.f);
	TestEqual(TEXT("already pulled down 9 and the sole is on the ledge: keep -9"), FootLift(-9.f, 0.f, 0.f, 20.f, -15.f), -9.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourMoveCancelTest, "ActionRoguelike.Parkour.MoveCancel", AR_TEST_FLAGS)
bool FARParkourMoveCancelTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	TestTrue(TEXT("after the cancel time, input held, on the target"), MoveCancelAllowed(1.2f, 1.0f, true, 2.f));
	TestFalse(TEXT("a clip without a cancel time always plays out"), MoveCancelAllowed(1.2f, 0.f, true, 2.f));
	TestFalse(TEXT("too early in the clip"), MoveCancelAllowed(0.8f, 1.0f, true, 2.f));
	TestFalse(TEXT("no input: the clip goes on"), MoveCancelAllowed(1.2f, 1.0f, false, 2.f));
	TestFalse(TEXT("not on the target yet: no pop"), MoveCancelAllowed(1.2f, 1.0f, true, MoveCancelArrivalCm + 1.f));
	TestTrue(TEXT("exactly at the cancel time"), MoveCancelAllowed(1.0f, 1.0f, true, MoveCancelArrivalCm));

	TestEqual(TEXT("no exit phase: the run cycle starts at 0"), ExitLocomotionPhase(-1.f, 0.9f, 0.8f, 2.f), 0.f);
	TestEqual(TEXT("ended at the cancel time: the clip's phase"), ExitLocomotionPhase(0.04f, 0.8f, 0.8f, 2.f), 0.04f, 0.0001f);
	TestEqual(TEXT("ended 0.1 s later: moved on by 0.1 of a 2 s cycle"), ExitLocomotionPhase(0.04f, 0.9f, 0.8f, 2.f), 0.09f, 0.0001f);
	TestEqual(TEXT("wraps past the end of the cycle"), ExitLocomotionPhase(0.98f, 0.9f, 0.8f, 2.f), 0.03f, 0.0001f);

	TestTrue(TEXT("sprinting 650, 80 cm too far: held (0.12 s)"), ReachesClipInTime(80.f, 650.f, 0.6f));
	TestFalse(TEXT("walking 150, 250 cm too far: a plain jump (1.7 s)"), ReachesClipInTime(250.f, 150.f, 0.6f));
	TestFalse(TEXT("already close enough: nothing to hold"), ReachesClipInTime(-10.f, 650.f, 0.6f));

	const FVector Forward(1.0, 0.0, 0.0);
	TestEqual(TEXT("on the top, target 50 cm straight ahead: arrived"), MoveCancelDistance(FVector(50.0, 0.0, 2.0), Forward), 0.f);
	TestEqual(TEXT("still below the top: the real distance"), MoveCancelDistance(FVector(50.0, 0.0, 30.0), Forward), static_cast<float>(FVector(50.0, 0.0, 30.0).Size()), 0.01f);
	TestEqual(TEXT("target off to the side: the real distance"), MoveCancelDistance(FVector(50.0, 20.0, 0.0), Forward), static_cast<float>(FVector(50.0, 20.0, 0.0).Size()), 0.01f);
	TestEqual(TEXT("past the target: the real distance"), MoveCancelDistance(FVector(-20.0, 0.0, 0.0), Forward), 20.f, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourStartMatchTest, "ActionRoguelike.Parkour.StartMatch", AR_TEST_FLAGS)
bool FARParkourStartMatchTest::RunTest(const FString& Parameters)
{
	using namespace ARParkour;
	// A clip that accelerates: 0.0 s at 0 cm/s with 200 cm of approach left, 0.1 s at 150 with 120, 0.2 s at 300 with 40.
	const TArray<FStartCandidate> Clip = {{0.0f, 200.f, 0.f}, {0.1f, 120.f, 150.f}, {0.2f, 40.f, 300.f}};

	TestEqual(TEXT("empty list: nothing to start from"), ChooseStart({}, 100.f, 100.f), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("standing, far from the wall: the start of the clip"), ChooseStart(Clip, 200.f, 0.f), 0);
	TestEqual(TEXT("running, 40 cm left: the late candidate"), ChooseStart(Clip, 40.f, 300.f), 2);
	TestEqual(TEXT("walking, 120 cm left: the middle one"), ChooseStart(Clip, 120.f, 150.f), 1);
	// Speed and distance disagree: 100 cm to cover while running at 300 cm/s. Costs: candidate 0 = 16 + 9, candidate 1 = 0.64 + 2.25, candidate 2 = 5.76 + 0.
	TestEqual(TEXT("both count: the middle candidate fits best"), ChooseStart(Clip, 100.f, 300.f), 1);
	TestEqual(TEXT("first wins a tie"), ChooseStart({{0.f, 100.f, 100.f}, {0.1f, 100.f, 100.f}}, 100.f, 100.f), 0);

	// The warp scales the root speed by needed / remaining: a clip that moves at 200 cm/s with 50 cm of approach left moves at 400 when 100 cm are needed.
	float Cost = -1.f;
	ChooseStart({{0.f, 50.f, 200.f}}, 100.f, 400.f, &Cost);
	// Distance (50 / 25)^2 = 4, speed 0, the legs step at 200 while the body moves at 400: slip (200 / 100)^2 = 4.
	TestEqual(TEXT("the cost counts the distance error, the scaled speed and the slip"), Cost, 8.f, 0.001f);	// Backing away from the wall is worse than a clip that is slower than the character: 90 cm to the wall, the clip needs 120 of approach.
	float Backing = 0.f;
	float Slow = 0.f;
	ChooseStart({{0.f, 30.f, 400.f}}, -30.f, 500.f, &Backing);
	ChooseStart({{0.f, 30.f, 200.f}}, 18.f, 500.f, &Slow);
	TestTrue(TEXT("backing away costs more than a slower clip"), Backing > Slow);

	// The feet: two candidates that fit equally in distance and speed, the one whose feet are closer to the character's feet wins.
	FStartCandidate A;
	A.Time = 0.f;
	A.Remaining = 100.f;
	A.Speed = 100.f;
	A.Feet = FVector4(30.0, 0.0, -30.0, 0.0);
	A.bHasFeet = true;
	FStartCandidate B = A;
	B.Time = 0.1f;
	B.Feet = FVector4(-30.0, 0.0, 30.0, 0.0);
	const FVector4 Query(-25.0, 0.0, 25.0, 0.0);
	TestEqual(TEXT("closer feet win"), ChooseStart({A, B}, 100.f, 100.f, nullptr, &Query), 1);
	TestEqual(TEXT("no feet query: the first wins"), ChooseStart({A, B}, 100.f, 100.f), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourBufferedJumpTest, "ActionRoguelike.Parkour.BufferedJump", AR_TEST_FLAGS)
bool FARParkourBufferedJumpTest::RunTest(const FString& Parameters)
{
	using ARParkour::BufferedJumpStep;
	using ARParkour::EBufferedJump;
	TestTrue(TEXT("pressed during a move: waits for its end"), BufferedJumpStep(true, true, 5.0, 1.0) == EBufferedJump::Extend);
	TestTrue(TEXT("pressed before the move that just started: used up"), BufferedJumpStep(true, false, 0.5, 1.0) == EBufferedJump::Drop);
	TestTrue(TEXT("after the move, inside the window: keeps trying"), BufferedJumpStep(false, true, 0.9, 1.0) == EBufferedJump::Keep);
	TestTrue(TEXT("window over: dropped, no plain jump"), BufferedJumpStep(false, true, 1.1, 1.0) == EBufferedJump::Drop);

	using ARParkour::JumpsAfterLostBuffer;
	TestTrue(TEXT("running press, wait fell through at once, on the ground: jumps"), JumpsAfterLostBuffer(false, 0.05, true));
	TestTrue(TEXT("at the age limit: still jumps"), JumpsAfterLostBuffer(false, ARParkour::LostPressJumpSeconds, true));
	TestFalse(TEXT("older press: no late jump"), JumpsAfterLostBuffer(false, 0.3, true));
	TestFalse(TEXT("fallen too far off a ledge: no jump"), JumpsAfterLostBuffer(false, 0.05, false));
	TestFalse(TEXT("pressed during a move: ADR-14 keeps it from becoming a jump"), JumpsAfterLostBuffer(true, 0.05, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourRunThroughRateTest, "ActionRoguelike.Parkour.RunThroughRate", AR_TEST_FLAGS)
bool FARParkourRunThroughRateTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a sprint plays the 515 cm/s clip faster"), ARParkour::RunThroughPlayRate(650.f, 515.f), 650.f / 515.f, 0.001f);
	TestEqual(TEXT("a jog plays it slower"), ARParkour::RunThroughPlayRate(450.f, 515.f), 450.f / 515.f, 0.001f);
	TestEqual(TEXT("never faster than still looks right"), ARParkour::RunThroughPlayRate(1200.f, 515.f), 1.3f);
	TestEqual(TEXT("a clip without root travel plays as made"), ARParkour::RunThroughPlayRate(650.f, 0.f), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourBrakingDistanceTest, "ActionRoguelike.Parkour.BrakingDistance", AR_TEST_FLAGS)
bool FARParkourBrakingDistanceTest::RunTest(const FString& Parameters)
{
	using ARParkour::BrakingDistance;
	TestEqual(TEXT("deceleration only: v^2 / 2a"), BrakingDistance(400.f, 0.f, 2000.f), 40.f, 0.01f);
	TestEqual(TEXT("friction only: v / f"), BrakingDistance(400.f, 8.f, 0.f), 50.f, 0.01f);
	// 600 / 8 - 2048 / 64 * ln(1 + 8 * 600 / 2048) = 75 - 32 * 1.2071
	TestEqual(TEXT("the engine defaults (friction 8, deceleration 2048) from 600 cm/s"), BrakingDistance(600.f, 8.f, 2048.f), 36.37f, 0.05f);
	TestTrue(TEXT("friction shortens the slide"), BrakingDistance(600.f, 8.f, 2048.f) < BrakingDistance(600.f, 0.f, 2048.f));
	TestEqual(TEXT("standing still"), BrakingDistance(0.f, 8.f, 2048.f), 0.f);
	TestEqual(TEXT("nothing brakes: it never stops"), BrakingDistance(400.f, 0.f, 0.f), MAX_flt);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
