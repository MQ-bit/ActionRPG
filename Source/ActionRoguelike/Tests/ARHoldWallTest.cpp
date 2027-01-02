// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ARFootStands.h"
#include "Core/ARHoldWall.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARGA_HoldWall.h"
#include "GAS/ARGameplayTags.h"
#include "Tests/ARTestBox.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** A player at the origin in front of a wall with holds, their fronts at FrontX. Without clips the ability moves the capsule alone. */
	struct FARHoldWallFixture
	{
		static constexpr double FrontX = 70.0;
		static constexpr double WallTop = 401.0;

		FTestWorldWrapper WorldWrapper;
		AARPlayerCharacter* Player = nullptr;
		UARAbilitySystemComponent* ASC = nullptr;

		void AddHold(double Y, double TopZ, bool bTagged = true)
		{
			AActor* Hold = ARTest::AddBox(WorldWrapper.GetTestWorld(), FVector(FrontX + ARHoldWall::HoldDepth * 0.5, Y, TopZ - 4.0), FVector(ARHoldWall::HoldDepth * 0.5, 20.0, 4.0));
			CastChecked<UPrimitiveComponent>(Hold->GetRootComponent())->SetCollisionProfileName(TEXT("IgnoreOnlyPawn"));
			if (bTagged)
			{
				Hold->GetRootComponent()->ComponentTags.Add(ARHoldWall::HoldTag);
			}
		}

		bool Init(FAutomationTestBase& Test, bool bHasAbility = true)
		{
			if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
			{
				WorldWrapper.ForwardErrorMessages(&Test);
				return false;
			}
			ARTest::AddBox(WorldWrapper.GetTestWorld(), FVector(0.0, 0.0, -50.0), FVector(5000.0, 5000.0, 50.0));
			ARTest::AddBox(WorldWrapper.GetTestWorld(), FVector(FrontX + ARHoldWall::HoldDepth + 150.0, 0.0, WallTop * 0.5), FVector(150.0, 600.0, WallTop * 0.5));

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Player = WorldWrapper.GetTestWorld()->SpawnActor<AARPlayerCharacter>(AARPlayerCharacter::StaticClass(), FVector(0.0, 0.0, 98.0), FRotator::ZeroRotator, Params);
			ASC = Player ? Player->FindComponentByClass<UARAbilitySystemComponent>() : nullptr;
			if (!Test.TestNotNull(TEXT("player with an ASC"), ASC))
			{
				return false;
			}
			// Without a controller it would not fall.
			Player->GetCharacterMovement()->bRunPhysicsWithNoController = true;
			Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			if (bHasAbility)
			{
				ASC->GiveAbility(FGameplayAbilitySpec(UARGA_HoldWall::StaticClass(), 1));
			}
			return true;
		}

		bool Grab()
		{
			const bool bGrabbed = ASC->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_HoldWall.GetTag()));
			Tick(0.8f);
			return bGrabbed && IsOn();
		}

		bool IsOn() const { return ASC->HasMatchingGameplayTag(TAG_State_HoldWall.GetTag()) && ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()); }
		UARGA_HoldWall* Ability() const { return Cast<UARGA_HoldWall>(ASC->FindAbilitySpecFromClass(UARGA_HoldWall::StaticClass())->GetPrimaryInstance()); }
		EMovementMode Mode() const { return Player->GetCharacterMovement()->MovementMode; }
		double FeetZ() const { return Player->GetActorLocation().Z - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); }

		bool HoldsAt(double Y, double TopZ) const
		{
			// The capsule of this player is wider than the one the clips are made for, so it stays a little farther out.
			const FVector Feet = ARHoldWall::HangFeet(FVector(FrontX, Y, TopZ), FVector::ForwardVector);
			return IsOn() && FMath::Abs(Player->GetActorLocation().Y - Y) < 2.0 && FMath::Abs(FeetZ() - Feet.Z) < 2.0 && FMath::Abs(Player->GetActorLocation().X - Feet.X) < 5.0;
		}

		/** One press of the move keys, and the move it starts. */
		void Push(double X, double Y)
		{
			Player->ARMove(X, Y);
			Tick(0.8f);
		}

		void Hold(double X, double Y, float Seconds)
		{
			for (float Time = 0.f; Time < Seconds && IsOn(); Time += 0.02f)
			{
				Player->ARMove(X, Y);
				Tick(0.02f);
			}
			Tick(0.1f);
		}

		void Leap(double X, double Y)
		{
			Ability()->Leap(FVector2D(X, Y));
			Tick(0.8f);
		}

		void Tick(float Seconds)
		{
			for (float Time = 0.f; Time < Seconds; Time += 0.02f)
			{
				WorldWrapper.TickTestWorld(0.02f);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallPickHoldTest, "ActionRoguelike.HoldWall.PickHold", AR_TEST_FLAGS)
bool FARHoldWallPickHoldTest::RunTest(const FString& Parameters)
{
	using namespace ARHoldWall;
	// A grid with a hold every 52 aside and 67 up, and one to leap to on each side of it.
	TArray<FVector2D> Grid;
	for (int32 X = -1; X <= 1; ++X)
	{
		for (int32 Y = -1; Y <= 1; ++Y)
		{
			Grid.Add(FVector2D(X * 52.0, Y * 67.0));
		}
	}
	Grid.Append({FVector2D(0.0, 134.0), FVector2D(180.0, 0.0), FVector2D(-180.0, 0.0), FVector2D(0.0, 260.0), FVector2D(120.0, 100.0)});
	const auto Picked = [&Grid](const FVector2D& Way, bool bLeap) { const int32 Index = PickHold(Grid, Way.GetSafeNormal(), bLeap); return Index == INDEX_NONE ? FVector2D::ZeroVector : Grid[Index]; };
	for (const FVector2D& Way : {FVector2D(0, 1), FVector2D(0, -1), FVector2D(1, 0), FVector2D(-1, 0), FVector2D(1, 1), FVector2D(-1, 1), FVector2D(1, -1), FVector2D(-1, -1)})
	{
		TestEqual(FString::Printf(TEXT("step %s"), *Way.ToString()), Picked(Way, false), FVector2D(Way.X * 52.0, Way.Y * 67.0));
	}
	TestEqual(TEXT("leap up"), Picked(FVector2D(0, 1), true), FVector2D(0.0, 134.0));
	TestEqual(TEXT("leap right"), Picked(FVector2D(1, 0), true), FVector2D(180.0, 0.0));
	TestEqual(TEXT("leap left"), Picked(FVector2D(-1, 0), true), FVector2D(-180.0, 0.0));
	TestEqual(TEXT("no leap on a slant"), Picked(FVector2D(1, 1), true), FVector2D::ZeroVector);

	TestEqual(TEXT("up takes a hold off to the side when there is none straight up"), PickHold({FVector2D(52.0, 67.0)}, FVector2D(0, 1), false), 0);
	TestEqual(TEXT("up does not go aside"), PickHold({FVector2D(104.0, 0.0), FVector2D(104.0, 30.0)}, FVector2D(0, 1), false), static_cast<int32>(INDEX_NONE));

	const FVector Inward = FVector::ForwardVector;
	TestEqual(TEXT("up stays up with the view along the wall"), WayOf(FVector2D(0, 1), FVector::RightVector, Inward), FVector2D(0, 1));
	TestEqual(TEXT("seen from the front the sides change"), WayOf(FVector2D(1, 0), -Inward, Inward), FVector2D(-1, 0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallPickClipTest, "ActionRoguelike.HoldWall.PickClip", AR_TEST_FLAGS)
bool FARHoldWallPickClipTest::RunTest(const FString& Parameters)
{
	using namespace ARHoldWall;
	const TArray<FVector2D> Travels = {FVector2D(0, 67), FVector2D(0, 67), FVector2D(103, 0), FVector2D(51, 51)};
	TestEqual(TEXT("up"), PickClip(Travels, FVector2D(0, 70), INDEX_NONE), 0);
	TestEqual(TEXT("up again with the other hand"), PickClip(Travels, FVector2D(0, 70), 0), 1);
	TestEqual(TEXT("and back"), PickClip(Travels, FVector2D(0, 70), 1), 0);
	TestEqual(TEXT("the only clip that way plays again"), PickClip(Travels, FVector2D(104, 0), 2), 2);
	TestEqual(TEXT("the nearest"), PickClip(Travels, FVector2D(52, 67), 0), 3);
	TestEqual(TEXT("no clips"), PickClip({}, FVector2D(52, 67), 0), static_cast<int32>(INDEX_NONE));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallPickFootholdTest, "ActionRoguelike.HoldWall.PickFoothold", AR_TEST_FLAGS)
bool FARHoldWallPickFootholdTest::RunTest(const FString& Parameters)
{
	using namespace ARHoldWall;
	const auto Stands = [this](const TCHAR* What, TConstArrayView<FVector2D> Holds, const FVector2D& Expected)
	{
		const TOptional<FVector2D> Way = PickFoothold(Holds);
		TestTrue(What, Way && Way->Equals(Expected, 0.01));
	};
	Stands(TEXT("straight up onto a hold over it"), {FVector2D(5.0, 11.0)}, FVector2D(0.0, 11.0 + BallHeight));
	Stands(TEXT("in from beside it"), {FVector2D(21.0, 11.0)}, FVector2D(21.0 - BallAside, 11.0 + BallHeight));
	Stands(TEXT("the nearest"), {FVector2D(0.0, -35.0), FVector2D(0.0, 11.0)}, FVector2D(0.0, 11.0 + BallHeight));
	Stands(TEXT("a leg stretches farther down than it bends up"), {FVector2D(0.0, 30.0), FVector2D(0.0, -35.0)}, FVector2D(0.0, -35.0 + BallHeight));
	TestFalse(TEXT("too far aside"), PickFoothold({FVector2D(BallAside + FootReachAside + 1.0, 0.0)}).IsSet());
	TestFalse(TEXT("no holds"), PickFoothold({}).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallFootWayTest, "ActionRoguelike.HoldWall.FootWay", AR_TEST_FLAGS)
bool FARHoldWallFootWayTest::RunTest(const FString& Parameters)
{
	// The clip steps 67 cm up in a quarter of a second, and the holds are 11 cm over both of its places.
	const FVector Low = FVector::ZeroVector;
	const FVector High(0.0, 0.0, 67.0);
	const FVector Over(0.0, 0.0, 11.0);
	const TArray<FARFootStand> Stands = {{FFloatInterval(0.f, 0.5f), Low, Low + Over}, {FFloatInterval(0.75f, MAX_flt), High, High + Over}};
	const auto InClip = [&](float Time) { return FMath::Lerp(Low, High, FMath::SmoothStep(0.5f, 0.75f, Time)); };
	constexpr float Frame = 1.f / 60.f;
	double Fastest = 0.0;
	double FastestInClip = 0.0;
	for (float Time = Frame; Time < 1.f; Time += Frame)
	{
		const FVector Now = ARFootStands::Place(Stands, Time, InClip(Time));
		Fastest = FMath::Max(Fastest, FVector::Dist(Now, ARFootStands::Place(Stands, Time - Frame, InClip(Time - Frame))));
		FastestInClip = FMath::Max(FastestInClip, FVector::Dist(InClip(Time), InClip(Time - Frame)));
	}
	TestTrue(FString::Printf(TEXT("the foot (%.1f cm a frame) is about as fast as in the clip (%.1f)"), Fastest, FastestInClip), Fastest < FastestInClip * 1.25);
	TestTrue(TEXT("stands on the first hold"), ARFootStands::Place(Stands, 0.2f, Low).Equals(Low + Over, 0.01));
	TestTrue(TEXT("and on the next"), ARFootStands::Place(Stands, 0.9f, High).Equals(High + Over, 0.01));
	TestTrue(TEXT("holds still while the foot of the clip drifts"), FVector::Dist(ARFootStands::Place(Stands, 0.2f, Low + FVector(0.0, 3.0, 0.0)), Low + Over) < 0.6);

	TArray<FARFootStand> FromFloor = Stands;
	FromFloor[0] = {FFloatInterval(0.f, 0.5f), FVector::ZeroVector, FVector::ZeroVector, false};
	const FVector Anywhere(20.0, 30.0, -50.0);
	TestTrue(TEXT("a foot that is not held is where the clip has it"), ARFootStands::Place(FromFloor, 0.2f, Anywhere).Equals(Anywhere, 0.01));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallClimbTest, "ActionRoguelike.HoldWall.Climb", AR_TEST_FLAGS)
bool FARHoldWallClimbTest::RunTest(const FString& Parameters)
{
	FARHoldWallFixture F;
	if (!F.Init(*this))
	{
		return false;
	}
	for (const FVector2D& Hold : {FVector2D(0, 200), FVector2D(0, 267), FVector2D(0, 401), FVector2D(104, 200), FVector2D(52, 252), FVector2D(284, 200)})
	{
		F.AddHold(Hold.X, Hold.Y);
	}
	TestTrue(TEXT("grabs the first hold"), F.Grab() && F.HoldsAt(0, 200));
	TestEqual(TEXT("off the floor"), F.Mode(), MOVE_Flying);
	F.Push(1, 1);
	TestTrue(TEXT("up and right"), F.HoldsAt(52, 252));
	F.Push(1, -1);
	TestTrue(TEXT("down and right"), F.HoldsAt(104, 200));
	F.Push(1, 0);
	TestTrue(TEXT("a step does not reach the far hold"), F.HoldsAt(104, 200));
	F.Leap(1, 0);
	TestTrue(TEXT("a leap does"), F.HoldsAt(284, 200));
	F.Leap(-1, 0);
	F.Push(-1, 0);
	TestTrue(TEXT("back to the first hold"), F.HoldsAt(0, 200));
	F.Push(0, 1);
	TestTrue(TEXT("up"), F.HoldsAt(0, 267));

	// Pressed during a move, a leap waits for its end.
	F.Player->ARMove(0, -1);
	F.Tick(0.1f);
	F.Player->ARMove(0, -1);
	F.Ability()->Leap(FVector2D(0, 1));
	F.Tick(0.7f);
	TestEqual(TEXT("the end of the step leaves the leap alone"), F.Mode(), MOVE_Custom);
	F.Tick(0.9f);
	TestTrue(TEXT("leaps to the nearest hold up there"), F.HoldsAt(0, 267));
	F.Leap(0, 1);
	TestTrue(TEXT("leaps up"), F.HoldsAt(0, 401));
	F.Push(0, 1);
	TestFalse(TEXT("lets go of the last hold on top"), F.IsOn());
	TestTrue(TEXT("stands on the wall"), F.Mode() == MOVE_Walking && FMath::IsNearlyEqual(F.FeetZ(), FARHoldWallFixture::WallTop, 5.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallBlockedTest, "ActionRoguelike.HoldWall.Blocked", AR_TEST_FLAGS)
bool FARHoldWallBlockedTest::RunTest(const FString& Parameters)
{
	FARHoldWallFixture F;
	if (!F.Init(*this))
	{
		return false;
	}
	F.AddHold(0, 200);
	F.AddHold(0, 267);
	F.AddHold(45, 255);
	// Over the head of the body that hangs from the second one.
	ARTest::AddBox(F.WorldWrapper.GetTestWorld(), FVector(40.0, 0.0, 262.0), FVector(10.0, 10.0, 6.0));
	TestTrue(TEXT("grabs"), F.Grab());
	F.Push(0, 1);
	TestTrue(TEXT("with something over the nearest hold, the next one that way"), F.HoldsAt(45, 255));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallFirstHoldTest, "ActionRoguelike.HoldWall.FirstHold", AR_TEST_FLAGS)
bool FARHoldWallFirstHoldTest::RunTest(const FString& Parameters)
{
	const auto Grabs = [this](double Y, double TopZ)
	{
		FARHoldWallFixture F;
		if (!F.Init(*this))
		{
			return false;
		}
		F.AddHold(Y, TopZ);
		return F.Grab() && F.HoldsAt(Y, TopZ);
	};
	TestTrue(TEXT("the lowest"), Grabs(0, 199));
	TestFalse(TEXT("lower, the feet would be in the floor"), Grabs(0, 190));
	TestTrue(TEXT("aside"), Grabs(55, 200));
	TestFalse(TEXT("too far aside, though its end is in reach"), Grabs(70, 200));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallRunUpTest, "ActionRoguelike.HoldWall.RunUp", AR_TEST_FLAGS)
bool FARHoldWallRunUpTest::RunTest(const FString& Parameters)
{
	const auto Grabs = [this](double TopZ, double Speed, double Distance, bool bHasRunUp = true, bool bHasBox = false)
	{
		FARHoldWallFixture F;
		if (!F.Init(*this))
		{
			return false;
		}
		F.AddHold(0, TopZ);
		if (bHasBox)
		{
			ARTest::AddBox(F.WorldWrapper.GetTestWorld(), FVector(0.0, 0.0, 40.0), FVector(10.0, 100.0, 40.0));
		}
		if (bHasRunUp)
		{
			// Without its clip the capsule moves there alone.
			for (const TCHAR* Name : {TEXT("RunGrabs"), TEXT("LowRunGrabs")})
			{
				const FArrayProperty* Moves = FindFProperty<FArrayProperty>(UARGA_HoldWall::StaticClass(), Name);
				FScriptArrayHelper(Moves, Moves->ContainerPtrToValuePtr<void>(F.Ability())).AddValue();
			}
		}
		F.Player->SetActorLocation(FVector(FARHoldWallFixture::FrontX - Distance, 0.0, F.Player->GetActorLocation().Z));
		F.Player->GetCharacterMovement()->Velocity = FVector(Speed, 0.0, 0.0);
		return F.Grab() && F.HoldsAt(0, TopZ);
	};
	TestTrue(TEXT("a run gets to a hold that a stand does not"), Grabs(334, 500, 200));
	TestFalse(TEXT("a walk does not"), Grabs(334, 200, 200));
	TestFalse(TEXT("nor does a run from right in front of it"), Grabs(334, 500, 90));
	TestFalse(TEXT("nor one to a hold that is too high"), Grabs(370, 500, 200));
	TestFalse(TEXT("nor one without the clips for it"), Grabs(334, 500, 200, false));
	TestFalse(TEXT("nor one with a box in the way"), Grabs(334, 500, 200, true, true));
	TestTrue(TEXT("a run takes off for a low hold from as far"), Grabs(200, 500, 200));
	TestTrue(TEXT("and grabs it from right in front too"), Grabs(200, 500, 80));
	TestFalse(TEXT("a walk has to come nearer"), Grabs(200, 200, 200));
	TestFalse(TEXT("and so has a run without the clips for it"), Grabs(200, 500, 200, false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallLeaveTest, "ActionRoguelike.HoldWall.Leave", AR_TEST_FLAGS)
bool FARHoldWallLeaveTest::RunTest(const FString& Parameters)
{
	FARHoldWallFixture F;
	if (!F.Init(*this))
	{
		return false;
	}
	F.AddHold(0, 200);
	F.AddHold(0, 267);
	TestTrue(TEXT("grabs"), F.Grab());
	F.Push(0, -1);
	TestTrue(TEXT("down from the lowest hold is a step to the floor"), !F.IsOn() && F.Mode() == MOVE_Walking && F.FeetZ() < 5.0);

	TestTrue(TEXT("grabs again"), F.Grab());
	F.Push(0, 1);
	TestTrue(TEXT("one higher"), F.HoldsAt(0, 267));
	F.Leap(0, -1);
	TestTrue(TEXT("jump with down held goes down as down alone does"), F.HoldsAt(0, 200));
	F.Push(0, 1);
	F.Ability()->LetGo();
	F.Tick(1.f);
	TestTrue(TEXT("lands"), F.Mode() == MOVE_Walking && F.FeetZ() < 5.0);

	F.Player->SetActorLocation(FVector(0.0, 0.0, 98.0));
	TestTrue(TEXT("grabs a third time"), F.Grab());
	F.Player->ARCrouch();
	TestTrue(TEXT("crouch lets go too"), !F.IsOn() && F.Mode() == MOVE_Falling);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallCatchInAirTest, "ActionRoguelike.HoldWall.CatchInAir", AR_TEST_FLAGS)
bool FARHoldWallCatchInAirTest::RunTest(const FString& Parameters)
{
	FARHoldWallFixture F;
	if (!F.Init(*this))
	{
		return false;
	}
	F.AddHold(0, 334);
	TestFalse(TEXT("too high from the floor"), F.Grab());
	F.Player->SetActorLocation(FVector(0.0, 0.0, 98.0 + 150.0));
	F.Player->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	TestTrue(TEXT("caught in the air"), F.Grab() && F.HoldsAt(0, 334));
	F.Push(0, -1);
	TestFalse(TEXT("down lets go with nothing below"), F.IsOn());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallFarHoldsTest, "ActionRoguelike.HoldWall.FarHolds", AR_TEST_FLAGS)
bool FARHoldWallFarHoldsTest::RunTest(const FString& Parameters)
{
	FARHoldWallFixture F;
	if (!F.Init(*this))
	{
		return false;
	}
	// 95 and 145 apart: too far for a step, near enough for a leap.
	for (const double TopZ : {290.0, 385.0, 530.0, 597.0})
	{
		F.AddHold(0, TopZ);
	}
	F.AddHold(180, 530);
	TestTrue(TEXT("grabs"), F.Grab() && F.HoldsAt(0, 290));
	F.Hold(0, 1, 4.f);
	TestTrue(TEXT("up held leaps from hold to hold"), F.HoldsAt(0, 597));
	F.Hold(0, -1, 3.f);
	TestTrue(TEXT("down held stops over a wide gap"), F.HoldsAt(0, 530));
	F.Hold(1, 0, 1.f);
	TestTrue(TEXT("a gap to the side needs the jump"), F.HoldsAt(0, 530));
	F.Leap(1, 0);
	TestTrue(TEXT("and gets over with it"), F.HoldsAt(180, 530));
	F.Leap(-1, 0);
	F.Hold(0, -1, 2.f);
	TestTrue(TEXT("a new press of down leaps once"), F.HoldsAt(0, 385));
	F.Push(1, -1);
	TestTrue(TEXT("a slanting press neither leaps nor lets go"), F.HoldsAt(0, 385));
	F.Push(0, -1);
	TestTrue(TEXT("and once more"), F.HoldsAt(0, 290));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallLetGoBelowTest, "ActionRoguelike.HoldWall.LetGoBelow", AR_TEST_FLAGS)
bool FARHoldWallLetGoBelowTest::RunTest(const FString& Parameters)
{
	FARHoldWallFixture F;
	if (!F.Init(*this))
	{
		return false;
	}
	// The feet end 70 over the floor: a small drop, but still one that only a press starts.
	F.AddHold(0, 268);
	F.AddHold(0, 335);
	TestTrue(TEXT("grabs"), F.Grab() && F.HoldsAt(0, 268));
	F.Push(0, 1);
	F.Hold(0, -1, 2.f);
	TestTrue(TEXT("down held stops at the lowest hold"), F.HoldsAt(0, 268));
	F.Hold(0, -1, 0.1f);
	TestFalse(TEXT("a new press lets go"), F.IsOn());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHoldWallOnlyHoldsTest, "ActionRoguelike.HoldWall.OnlyHolds", AR_TEST_FLAGS)
bool FARHoldWallOnlyHoldsTest::RunTest(const FString& Parameters)
{
	FARHoldWallFixture F;
	if (!F.Init(*this))
	{
		return false;
	}
	F.AddHold(0, 200, false);
	F.AddHold(0, 320);
	TestFalse(TEXT("neither a block without the tag nor a hold out of reach"), F.Grab());

	FARHoldWallFixture Default;
	if (!Default.Init(*this, false))
	{
		return false;
	}
	Default.AddHold(0, 200);
	TestFalse(TEXT("the default player has no such move"), Default.Grab());
	return true;
}

#endif
