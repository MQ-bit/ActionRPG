// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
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
	F.Push(0, 1);
	TestTrue(TEXT("no hold in reach and no top here"), F.HoldsAt(0, 267));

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
	TestFalse(TEXT("jump with down held lets go"), F.IsOn());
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
	TestTrue(TEXT("no floor near enough to step down to"), F.HoldsAt(0, 334));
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
