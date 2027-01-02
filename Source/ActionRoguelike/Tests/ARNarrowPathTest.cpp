// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SplineComponent.h"
#include "Core/ARNarrowPathActor.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARGA_NarrowPath.h"
#include "GAS/ARGameplayTags.h"
#include "Tests/ARTestBox.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** A floor (top at z 0) and the player. It has no anim instance, so the ability moves the capsule without clips, and no controller, so the view looks along +X. */
	struct FARNarrowPathFixture
	{
		/** The straight paths of the tests run along +X between these. */
		static constexpr double StartX = 100.0;
		static constexpr double EndX = 400.0;

		FTestWorldWrapper WorldWrapper;
		AARPlayerCharacter* Player = nullptr;
		UARAbilitySystemComponent* ASC = nullptr;

		/** A block from the floor up to z 200. */
		void AddWall(double MinX, double MaxX, double MinY, double MaxY)
		{
			AddBox(FBox(FVector(MinX, MinY, 0.0), FVector(MaxX, MaxY, 200.0)));
		}

		void AddBox(const FBox& Bounds)
		{
			ARTest::AddBox(WorldWrapper.GetTestWorld(), Bounds.GetCenter(), Bounds.GetExtent());
		}

		AARNarrowPath* AddPath(EARNarrowPathKind Kind, const TArray<FVector>& Points)
		{
			AARNarrowPath* Path = WorldWrapper.GetTestWorld()->SpawnActorDeferred<AARNarrowPath>(AARNarrowPath::StaticClass(), FTransform::Identity);
			Path->Kind = Kind;
			Path->Line->SetSplinePoints(Points, ESplineCoordinateSpace::World);
			Path->FinishSpawning(FTransform::Identity);
			return Path;
		}

		/** A straight path of its kind with the walls it needs, the one behind the body on the right. */
		AARNarrowPath* AddStraightPath(EARNarrowPathKind Kind)
		{
			if (Kind != EARNarrowPathKind::Beam)
			{
				AddWall(StartX, EndX, 23.0, 100.0);
			}
			if (Kind == EARNarrowPathKind::Gap)
			{
				AddWall(StartX, EndX, -100.0, -29.0);
			}
			return AddPath(Kind, {FVector(StartX, 0.0, 0.0), FVector(EndX, 0.0, 0.0)});
		}

		bool Init(FAutomationTestBase& Test)
		{
			if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
			{
				WorldWrapper.ForwardErrorMessages(&Test);
				return false;
			}
			AddBox(FBox(FVector(-5000.0, -5000.0, -100.0), FVector(5000.0, 5000.0, 0.0)));

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Player = WorldWrapper.GetTestWorld()->SpawnActor<AARPlayerCharacter>(FVector(0.0, 0.0, 98.0), FRotator::ZeroRotator, Params);
			ASC = Player ? Player->FindComponentByClass<UARAbilitySystemComponent>() : nullptr;
			if (!Test.TestNotNull(TEXT("player spawned with an ASC"), ASC))
			{
				return false;
			}
			Player->GetCharacterMovement()->bRunPhysicsWithNoController = true;
			Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			return true;
		}

		bool IsOnPath() const { return ASC->HasMatchingGameplayTag(TAG_State_NarrowPath.GetTag()) && ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()); }
		bool HasPathTags() const { return ASC->HasMatchingGameplayTag(TAG_State_NarrowPath.GetTag()) || ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()); }
		UARGA_NarrowPath* Ability() const { return Cast<UARGA_NarrowPath>(ASC->FindAbilitySpecFromClass(UARGA_NarrowPath::StaticClass())->GetPrimaryInstance()); }
		FVector Location() const { return Player->GetActorLocation(); }
		double FeetZ() const { return Location().Z - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); }
		EMovementMode Mode() const { return Player->GetCharacterMovement()->MovementMode; }
		bool Faces(const FVector& Direction) const { return FVector::DotProduct(Player->GetActorForwardVector(), Direction) > 0.99; }
		bool IgnoresAnything() const
		{
			return Player->GetCapsuleComponent()->GetMoveIgnoreComponents().ContainsByPredicate([](const UPrimitiveComponent* Wall) { return IsValid(Wall); });
		}

		void StandAt(double X, double Y)
		{
			Player->SetActorLocationAndRotation(FVector(X, Y, 98.0), FRotator::ZeroRotator, false, nullptr, ETeleportType::ResetPhysics);
			Tick(0.1f);
		}

		/** Holds the up (1) or down (-1) key: along +X or -X. */
		void HoldUp(float Up, float Seconds)
		{
			for (float Time = 0.f; Time < Seconds; Time += 0.02f)
			{
				Player->ARMove(0.f, Up);
				WorldWrapper.TickTestWorld(0.02f);
			}
		}

		/** Holds the key until the path is left. */
		bool HoldUpUntilOff(float Up)
		{
			for (int32 Tries = 0; Tries < 150 && HasPathTags(); ++Tries)
			{
				HoldUp(Up, 0.1f);
			}
			return !HasPathTags();
		}

		/** From in front of the start of a straight path to where the enter clip ends. */
		bool EnterFromStart()
		{
			StandAt(StartX - 40.0, 0.0);
			HoldUp(1.f, 0.04f);
			const bool bEntered = IsOnPath();
			Tick(1.f);
			return bEntered && IsOnPath();
		}

		void Tick(float Seconds)
		{
			for (float Time = 0.f; Time < Seconds; Time += 0.02f)
			{
				WorldWrapper.TickTestWorld(0.02f);
			}
		}
	};

	constexpr EARNarrowPathKind AllKinds[] = {EARNarrowPathKind::Ledge, EARNarrowPathKind::Gap, EARNarrowPathKind::Beam};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARNarrowPathRuleTest, "ActionRoguelike.NarrowPath.Rules", AR_TEST_FLAGS)
bool FARNarrowPathRuleTest::RunTest(const FString& Parameters)
{
	for (const EARNarrowPathKind Kind : AllKinds)
	{
		const double ClipStep = ARNarrowPath::MovesOf(Kind).Step;
		TestEqual(TEXT("already past the place: no step"), ARNarrowPath::NextStep(-20.0, ClipStep), 0.0);
		TestEqual(TEXT("less than the shortest step left: no step"), ARNarrowPath::NextStep(ClipStep * ARNarrowPath::ShortestStep - 1.0, ClipStep), 0.0);
		for (double Way = ClipStep * ARNarrowPath::ShortestStep; Way < 500.0; Way += 1.0)
		{
			double Left = Way;
			bool bStepsFit = true;
			for (int32 Steps = 0; Steps < 50; ++Steps)
			{
				const double Step = ARNarrowPath::NextStep(Left, ClipStep);
				if (Step <= 0.0)
				{
					break;
				}
				bStepsFit &= Step >= ClipStep * ARNarrowPath::ShortestStep - 0.01 && Step <= ClipStep * ARNarrowPath::LongestStep + 0.01;
				Left -= Step;
			}
			TestTrue(FString::Printf(TEXT("%.0f cm in steps of about %.0f: each fits its clip and the last one ends there"), Way, ClipStep), bStepsFit && FMath::IsNearlyZero(Left, 0.01));
		}
	}

	const FVector Along = FVector::ForwardVector;
	const auto Turned = [&Along](double Degrees) { return Along.RotateAngleAxis(Degrees, FVector::UpVector); };
	TestEqual(TEXT("along"), ARNarrowPath::PushWay(Turned(40.0) * 0.3, Along), 1);
	TestEqual(TEXT("back"), ARNarrowPath::PushWay(Turned(140.0), Along), -1);
	TestEqual(TEXT("across"), ARNarrowPath::PushWay(Turned(90.0), Along), 0);
	TestEqual(TEXT("no push"), ARNarrowPath::PushWay(FVector::ZeroVector, Along), 0);

	const auto Enters = [&Along](const FVector& Push, const FVector& FromEnd) { return ARNarrowPath::LeftToEnter(Push, FromEnd, Along).Get(1.0) <= 0.0; };
	TestTrue(TEXT("enters from in front of the end"), Enters(Along, FVector(-40.0, 0.0, 2.0)));
	TestTrue(TEXT("enters from beside it"), Enters(Along, FVector(0.0, 50.0, 2.0)));
	TestFalse(TEXT("too far in front"), Enters(Along, FVector(-60.0, 0.0, 2.0)));
	TestEqual(TEXT("... and has this far to go"), ARNarrowPath::LeftToEnter(Along, FVector(-60.0, 0.0, 2.0), Along).Get(0.0), 15.0);
	TestFalse(TEXT("too far in"), Enters(Along, FVector(40.0, 0.0, 2.0)));
	TestFalse(TEXT("too far aside"), Enters(Along, FVector(0.0, 80.0, 2.0)));
	TestFalse(TEXT("on the floor below"), Enters(Along, FVector(0.0, 0.0, -100.0)));
	TestFalse(TEXT("walks past"), Enters(Turned(90.0), FVector(0.0, 0.0, 2.0)));
	TestFalse(TEXT("walks in aslant"), Enters(Turned(60.0), FVector(0.0, 0.0, 2.0)));
	TestFalse(TEXT("walks away"), Enters(-Along, FVector(0.0, 0.0, 2.0)));

	TestEqual(TEXT("nothing behind the body: a little aslant"), ARNarrowPath::ViewToWall(ARNarrowPath::ViewArm), ARNarrowPath::MinViewToWall);
	TestEqual(TEXT("a wall behind it: from the side"), ARNarrowPath::ViewToWall(ARNarrowPath::WallGap + ARNarrowPath::PastCorner), ARNarrowPath::MaxViewToWall);
	TestEqual(TEXT("up still goes on then"), ARNarrowPath::PushWay(Turned(ARNarrowPath::MaxViewToWall), Along), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARNarrowPathCrossTest, "ActionRoguelike.NarrowPath.WalkAcross", AR_TEST_FLAGS)
bool FARNarrowPathCrossTest::RunTest(const FString& Parameters)
{
	for (const EARNarrowPathKind Kind : AllKinds)
	{
		const FString Case = UEnum::GetValueAsString(Kind) + TEXT(": ");
		FARNarrowPathFixture F;
		if (!F.Init(*this)) { return false; }
		F.AddStraightPath(Kind);

		for (int32 Tries = 0; Tries < 50 && !F.HasPathTags(); ++Tries)
		{
			F.HoldUp(1.f, 0.02f);
		}
		if (!TestTrue(Case + TEXT("walking into the end enters"), F.IsOnPath())) { return false; }
		TestTrue(Case + TEXT("before the narrow part"), F.Location().X < FARNarrowPathFixture::StartX);
		TestTrue(Case + TEXT("leaves with the key held"), F.HoldUpUntilOff(1.f));
		TestTrue(Case + TEXT("past the other end"), F.Location().X > FARNarrowPathFixture::EndX + 30.0);
		TestTrue(Case + TEXT("on the floor, walking"), F.Mode() == MOVE_Walking && FMath::IsNearlyZero(F.FeetZ(), 4.0));
		TestFalse(Case + TEXT("collides with the walls again"), F.IgnoresAnything());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARNarrowPathBackTest, "ActionRoguelike.NarrowPath.StopAndGoBack", AR_TEST_FLAGS)
bool FARNarrowPathBackTest::RunTest(const FString& Parameters)
{
	for (const EARNarrowPathKind Kind : AllKinds)
	{
		const FString Case = UEnum::GetValueAsString(Kind) + TEXT(": ");
		FARNarrowPathFixture F;
		if (!F.Init(*this)) { return false; }
		F.AddStraightPath(Kind);
		if (!TestTrue(Case + TEXT("enters"), F.EnterFromStart())) { return false; }
		TestEqual(Case + TEXT("where the enter clip ends"), F.Location().X, FARNarrowPathFixture::StartX + ARNarrowPath::MovesOf(Kind).EnterTo, 1.0);

		F.HoldUp(1.f, 0.1f);
		F.Tick(1.f);
		const FVector Stopped = F.Location();
		TestTrue(Case + TEXT("a short press is one step"), Stopped.X > FARNarrowPathFixture::StartX + ARNarrowPath::MovesOf(Kind).EnterTo + 10.0);
		F.Player->ARCrouch();
		F.Tick(1.f);
		TestTrue(Case + TEXT("waits there, crouch does nothing"), F.IsOnPath() && F.Location().Equals(Stopped, 0.1) && !F.Player->bIsCrouched);

		F.HoldUp(-1.f, 0.1f);
		F.Tick(1.f);
		const bool bBackwards = Kind == EARNarrowPathKind::Gap;
		TestTrue(Case + TEXT("back: a gap backwards, the others turn around on the spot first"),
			bBackwards ? F.Faces(FVector::ForwardVector) && F.Location().X < Stopped.X - 10.0 : F.Faces(FVector::BackwardVector) && F.Location().Equals(Stopped, 1.0));
		TestTrue(Case + TEXT("leaves with the key held"), F.HoldUpUntilOff(-1.f));
		TestTrue(Case + TEXT("at the end it came in"), F.Location().X < FARNarrowPathFixture::StartX - 30.0 && F.Mode() == MOVE_Walking);
		TestFalse(Case + TEXT("collides with the walls again"), F.IgnoresAnything());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARNarrowPathCornerTest, "ActionRoguelike.NarrowPath.Corners", AR_TEST_FLAGS)
bool FARNarrowPathCornerTest::RunTest(const FString& Parameters)
{
	FARNarrowPathFixture F;
	if (!F.Init(*this)) { return false; }
	// Around the end of the first wall (outside corner), then along the second one that stands across the way (inside corner).
	F.AddWall(100.0, 277.0, 23.0, 223.0);
	F.AddWall(100.0, 500.0, 223.0, 423.0);
	const AARNarrowPath* Path = F.AddPath(EARNarrowPathKind::Ledge, {FVector(100.0, 0.0, 0.0), FVector(300.0, 0.0, 0.0), FVector(300.0, 200.0, 0.0), FVector(500.0, 200.0, 0.0)});
	TestEqual(TEXT("length"), Path->GetLength(), 600.0, 1.0);

	double Corner = 0.0;
	bool bInwards = false;
	TestTrue(TEXT("the first corner goes around the wall"), Path->FindCorner(66.0, 1, Corner, bInwards) && FMath::IsNearlyEqual(Corner, 200.0, 1.0) && !bInwards);
	TestTrue(TEXT("the second one is inside"), Path->FindCorner(245.0, 1, Corner, bInwards) && FMath::IsNearlyEqual(Corner, 400.0, 1.0) && bInwards);
	TestFalse(TEXT("then none"), Path->FindCorner(445.0, 1, Corner, bInwards));
	TestTrue(TEXT("the same from the other side"), Path->FindCorner(534.0, -1, Corner, bInwards) && FMath::IsNearlyEqual(Corner, 400.0, 1.0) && bInwards);
	TestTrue(TEXT("and the first one"), Path->FindCorner(355.0, -1, Corner, bInwards) && FMath::IsNearlyEqual(Corner, 200.0, 1.0) && !bInwards);

	for (const int32 Way : {1, -1})
	{
		const FString Case = Way > 0 ? TEXT("forwards: ") : TEXT("backwards: ");
		Way > 0 ? F.StandAt(60.0, 0.0) : F.StandAt(540.0, 200.0);
		F.HoldUp(Way, 0.04f);
		if (!TestTrue(Case + TEXT("enters"), F.IsOnPath())) { return false; }
		// The key is relative to the view, and backwards that looks at the body from ahead.
		double WorstOff = 0.0;
		float ViewYaw = F.Ability()->GetViewYaw();
		double FastestTurn = 0.0;
		for (float Time = 0.f; Time < 20.f && F.HasPathTags(); Time += 0.02f)
		{
			F.Ability()->Walk(FRotator(0.0, ViewYaw, 0.0).Vector() * Way);
			F.WorldWrapper.TickTestWorld(0.02f);
			const float NewYaw = F.Ability()->GetViewYaw();
			FastestTurn = FMath::Max(FastestTurn, FMath::Abs(FMath::FindDeltaAngleDegrees(ViewYaw, NewYaw)));
			ViewYaw = NewYaw;
			WorstOff = FMath::Max(WorstOff, FMath::Abs(F.FeetZ()));
		}
		TestFalse(Case + TEXT("gets to the other end"), F.HasPathTags());
		TestTrue(Case + TEXT("past it, away from the wall"), F.Location().Equals(Way > 0 ? FVector(537.6, 170.0, F.Location().Z) : FVector(62.4, -30.0, F.Location().Z), 3.0));
		TestTrue(Case + TEXT("faces out of the path"), F.Faces(FVector::ForwardVector * Way));
		TestTrue(Case + TEXT("stays on the ground"), WorstOff < 4.0);
		TestTrue(Case + TEXT("the view does not jump"), FastestTurn < 20.0);
		TestTrue(Case + TEXT("looks along the path again"), FMath::Abs(FMath::FindDeltaAngleDegrees(ViewYaw, 0.f)) < 2.f);
		TestFalse(Case + TEXT("collides with the walls again"), F.IgnoresAnything());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARNarrowPathFirstPersonTest, "ActionRoguelike.NarrowPath.FirstPersonView", AR_TEST_FLAGS)
bool FARNarrowPathFirstPersonTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* FirstPerson = IConsoleManager::Get().FindConsoleVariable(TEXT("ar.FirstPerson"));
	ON_SCOPE_EXIT { FirstPerson->Set(false, ECVF_SetByConsole); };
	for (const bool bFirstPerson : {false, true})
	{
		FARNarrowPathFixture F;
		if (!F.Init(*this)) { return false; }
		FirstPerson->Set(bFirstPerson, ECVF_SetByConsole);
		F.AddStraightPath(EARNarrowPathKind::Ledge);
		F.StandAt(60.0, 0.0);
		F.HoldUp(1, 2.f);
		if (!TestTrue(TEXT("walks the ledge"), F.IsOnPath())) { return false; }
		const double Turned = FMath::Abs(F.Ability()->GetViewYaw());
		TestEqual(bFirstPerson ? TEXT("the eyes look along the ledge, not into the wall") : TEXT("from behind the view turns to the wall"), Turned, bFirstPerson ? 0.0 : ARNarrowPath::MinViewToWall, 1.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARNarrowPathCancelTest, "ActionRoguelike.NarrowPath.CancelAndLosePath", AR_TEST_FLAGS)
bool FARNarrowPathCancelTest::RunTest(const FString& Parameters)
{
	for (const EARNarrowPathKind Kind : AllKinds)
	{
		for (const bool bLosesPath : {false, true})
		{
			const FString Case = UEnum::GetValueAsString(Kind) + (bLosesPath ? TEXT(", path destroyed: ") : TEXT(", stagger: "));
			FARNarrowPathFixture F;
			if (!F.Init(*this)) { return false; }
			AARNarrowPath* Path = F.AddStraightPath(Kind);
			if (!TestTrue(Case + TEXT("enters"), F.EnterFromStart())) { return false; }
			F.HoldUp(1.f, 0.2f);
			TestEqual(Case + TEXT("walls are ignored, a beam has none"), F.IgnoresAnything(), Kind != EARNarrowPathKind::Beam);

			if (bLosesPath)
			{
				Path->Destroy();
				F.Tick(1.f);
			}
			else
			{
				F.Player->Stagger(FVector::ZeroVector, 0.5f);
				F.Tick(0.2f);
			}
			TestFalse(Case + TEXT("tags off"), F.HasPathTags());
			TestFalse(Case + TEXT("collides with the walls again"), F.IgnoresAnything());
			F.Tick(1.5f);
			TestEqual(Case + TEXT("on the floor"), F.FeetZ(), 0.0, 4.0);
			if (Kind == EARNarrowPathKind::Ledge)
			{
				TestTrue(Case + TEXT("out of the wall"), F.Location().Y < -15.0);
			}
			else if (Kind == EARNarrowPathKind::Gap)
			{
				TestTrue(Case + TEXT("out of the gap at the nearer end"), F.Location().X < FARNarrowPathFixture::StartX - 30.0);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARNarrowPathStayOutTest, "ActionRoguelike.NarrowPath.StaysOut", AR_TEST_FLAGS)
bool FARNarrowPathStayOutTest::RunTest(const FString& Parameters)
{
	FARNarrowPathFixture F;
	if (!F.Init(*this)) { return false; }
	F.AddStraightPath(EARNarrowPathKind::Beam);

	F.StandAt(FARNarrowPathFixture::StartX - 30.0, 0.0);
	F.HoldUp(-1.f, 0.04f);
	TestFalse(TEXT("walks away from it"), F.HasPathTags());
	F.StandAt(FARNarrowPathFixture::StartX - 30.0, 0.0);
	F.Player->ARSprint(true);
	F.HoldUp(1.f, 0.04f);
	TestFalse(TEXT("sprints"), F.HasPathTags());
	F.Player->ARSprint(false);

	F.StandAt(FARNarrowPathFixture::StartX - 30.0, 0.0);
	F.Player->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	F.Player->ARMove(0.f, 1.f);
	TestFalse(TEXT("in the air"), F.HasPathTags());

	F.StandAt(FARNarrowPathFixture::StartX - 300.0, 0.0);
	double Fastest = 0.0;
	double AtTheEnd = 0.0;
	for (int32 Tries = 0; Tries < 100 && !F.IsOnPath(); ++Tries)
	{
		AtTheEnd = F.Player->GetVelocity().Size2D();
		Fastest = FMath::Max(Fastest, AtTheEnd);
		F.HoldUp(1.f, 0.02f);
	}
	TestTrue(TEXT("runs into it"), F.IsOnPath() && Fastest > 300.0);
	TestTrue(TEXT("and slows down before"), AtTheEnd < 120.0);
	return true;
}

#endif
