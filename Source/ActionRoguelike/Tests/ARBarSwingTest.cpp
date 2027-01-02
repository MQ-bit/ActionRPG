// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Core/ARBarSwing.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARGA_BarSwing.h"
#include "GAS/ARGameplayTags.h"
#include "Tests/ARTestBox.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
#define AR_BAR_TEST(Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARBarSwing##Name##Test, "ActionRoguelike.BarSwing." #Name, AR_TEST_FLAGS)

namespace
{
	constexpr double TestGravity = 980.0;

	/** A player in the air who flies towards a bar at X 0. Without clips the ability moves the capsule alone. */
	struct FARBarFixture
	{
		static constexpr double BarZ = 600.0;

		FTestWorldWrapper WorldWrapper;
		AARPlayerCharacter* Player = nullptr;
		UARAbilitySystemComponent* ASC = nullptr;

		void AddBar(double X, double Z, double Yaw = 0.0)
		{
			AActor* Bar = ARTest::AddBox(WorldWrapper.GetTestWorld(), FVector(X, 0.0, Z), FVector(3.0, 150.0, 3.0));
			UPrimitiveComponent* Mesh = CastChecked<UPrimitiveComponent>(Bar->GetRootComponent());
			Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
			Mesh->ComponentTags.Add(ARBarSwing::BarTag);
			Bar->SetActorRotation(FRotator(0.0, Yaw, 0.0));
		}

		/** The feet start at Feet from the bar. */
		bool Init(FAutomationTestBase& Test, const FVector2D& Feet, const FVector2D& Velocity)
		{
			if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
			{
				WorldWrapper.ForwardErrorMessages(&Test);
				return false;
			}
			ARTest::AddBox(WorldWrapper.GetTestWorld(), FVector(0.0, 0.0, -50.0), FVector(5000.0, 5000.0, 50.0));
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Player = WorldWrapper.GetTestWorld()->SpawnActor<AARPlayerCharacter>(AARPlayerCharacter::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
			ASC = Player ? Player->FindComponentByClass<UARAbilitySystemComponent>() : nullptr;
			if (!Test.TestNotNull(TEXT("player with an ASC"), ASC))
			{
				return false;
			}
			ASC->GiveAbility(FGameplayAbilitySpec(UARGA_BarSwing::StaticClass(), 1));
			Player->SetActorLocation(FVector(Feet.X, 0.0, BarZ + Feet.Y + HalfHeight()));
			Player->GetCharacterMovement()->bRunPhysicsWithNoController = true;
			Player->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
			Player->GetCharacterMovement()->Velocity = FVector(Velocity.X, 0.0, Velocity.Y);
			return true;
		}

		double HalfHeight() const { return Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); }
		bool IsOn() const { return ASC->HasMatchingGameplayTag(TAG_State_BarSwing.GetTag()) && ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()); }
		UARGA_BarSwing* Ability() const { return Cast<UARGA_BarSwing>(ASC->FindAbilitySpecFromClass(UARGA_BarSwing::StaticClass())->GetPrimaryInstance()); }
		FVector Velocity() const { return Player->GetCharacterMovement()->Velocity; }
		FVector2D FeetFrom(double BarX) const { return FVector2D(Player->GetActorLocation().X - BarX, Player->GetActorLocation().Z - HalfHeight() - BarZ); }

		/** What the player does every tick in the air. */
		bool FlyUntilOn(float Seconds)
		{
			for (float Time = 0.f; Time < Seconds && !IsOn(); Time += 0.016f)
			{
				ASC->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_BarSwing.GetTag()));
				WorldWrapper.TickTestWorld(0.016f);
			}
			return IsOn();
		}

		/** Up held all along. */
		bool SwingUntilOff(float Seconds)
		{
			for (float Time = 0.f; Time < Seconds && IsOn(); Time += 0.016f)
			{
				Ability()->SwingOn();
				WorldWrapper.TickTestWorld(0.016f);
			}
			return !IsOn();
		}

		void Tick(float Seconds)
		{
			for (float Time = 0.f; Time < Seconds; Time += 0.016f)
			{
				WorldWrapper.TickTestWorld(0.016f);
			}
		}
	};
}

AR_BAR_TEST(FindsTheCatch)
bool FARBarSwingFindsTheCatchTest::RunTest(const FString& /*Parameters*/)
{
	// A jog jump over level floor: 250 cm is a bar that a raised hand does not reach from it.
	const FVector2D Jump(500.0, 420.0);
	const auto From = [&](double Distance, double Height) { return ARBarSwing::FindCatch(FVector2D(-Distance, -Height), Jump, TestGravity, ARBarSwing::SwingCatches); };
	for (const double Distance : {200.0, 300.0, 380.0})
	{
		const TOptional<ARBarSwing::FCatch> Catch = From(Distance, 250.0);
		if (TestTrue(FString::Printf(TEXT("caught from %.0f"), Distance), Catch.IsSet()))
		{
			const FVector2D At = FVector2D(-Distance, -250.0) + Jump * Catch->Seconds - FVector2D(0.0, 0.5 * TestGravity * FMath::Square(Catch->Seconds));
			TestTrue(TEXT("the body is near the place then"), FMath::Abs(At.X - Catch->Place.Feet.X) <= ARBarSwing::CatchOff.X && FMath::Abs(At.Y - Catch->Place.Feet.Y) <= ARBarSwing::CatchOff.Y);
		}
	}
	TestFalse(TEXT("too far"), From(650.0, 250.0).IsSet());
	TestFalse(TEXT("too high"), From(300.0, 380.0).IsSet());
	TestFalse(TEXT("behind the body"), From(-100.0, 250.0).IsSet());
	TestTrue(TEXT("a slow body goes straight up"), ARBarSwing::CatchesAt(100.0).Num() == 1);
	TestTrue(TEXT("and gets to a bar overhead"), ARBarSwing::FindCatch(FVector2D(0.0, -280.0), FVector2D(0.0, 420.0), TestGravity, ARBarSwing::StillCatches).IsSet());
	return true;
}

AR_BAR_TEST(ReleasesToTheNextBar)
bool FARBarSwingReleasesToTheNextBarTest::RunTest(const FString& /*Parameters*/)
{
	for (const FVector2D& Next : {FVector2D(400.0, 0.0), FVector2D(450.0, 0.0), FVector2D(500.0, 60.0), FVector2D(550.0, -100.0)})
	{
		const TOptional<FVector2D> Velocity = ARBarSwing::ReleaseTo(Next, TestGravity);
		if (!TestTrue(FString::Printf(TEXT("a bar at %.0f %.0f is in reach"), Next.X, Next.Y), Velocity.IsSet()))
		{
			continue;
		}
		const TOptional<ARBarSwing::FCatch> Catch = ARBarSwing::FindCatch(ARBarSwing::ReleaseFeet - Next, *Velocity, TestGravity, ARBarSwing::SwingCatches);
		TestTrue(TEXT("and that flight is caught"), Catch.IsSet() && Velocity->X >= ARBarSwing::SwingSpeed);
	}
	TestFalse(TEXT("too near"), ARBarSwing::ReleaseTo(FVector2D(220.0, 0.0), TestGravity).IsSet());
	TestFalse(TEXT("too far"), ARBarSwing::ReleaseTo(FVector2D(750.0, 0.0), TestGravity).IsSet());
	TestFalse(TEXT("too high"), ARBarSwing::ReleaseTo(FVector2D(450.0, 200.0), TestGravity).IsSet());
	return true;
}

AR_BAR_TEST(HangsAndFliesOn)
bool FARBarSwingHangsAndFliesOnTest::RunTest(const FString& /*Parameters*/)
{
	FARBarFixture Fixture;
	if (!Fixture.Init(*this, FVector2D(-300.0, -250.0), FVector2D(500.0, 420.0)))
	{
		return false;
	}
	Fixture.AddBar(0.0, FARBarFixture::BarZ);
	TestTrue(TEXT("caught"), Fixture.FlyUntilOn(1.f));
	Fixture.Tick(1.f);
	TestTrue(TEXT("without a key it hangs there"), Fixture.IsOn() && FVector2D::Distance(Fixture.FeetFrom(0.0), ARBarSwing::HangFeet) < 3.0);
	TestEqual(TEXT("and does not fall"), Fixture.Player->GetCharacterMovement()->MovementMode.GetValue(), MOVE_Flying);

	TestTrue(TEXT("up lets it fly on"), Fixture.SwingUntilOff(1.5f));
	TestTrue(TEXT("at the speed of the swing"), FVector2D::Distance(FVector2D(Fixture.Velocity().X, Fixture.Velocity().Z), ARBarSwing::ReleaseVelocity) < 40.0);
	TestEqual(TEXT("falling"), Fixture.Player->GetCharacterMovement()->MovementMode.GetValue(), MOVE_Falling);
	TestFalse(TEXT("the same bar is not caught again"), Fixture.FlyUntilOn(0.5f));
	return true;
}

AR_BAR_TEST(GoesFromBarToBar)
bool FARBarSwingGoesFromBarToBarTest::RunTest(const FString& /*Parameters*/)
{
	FARBarFixture Fixture;
	if (!Fixture.Init(*this, FVector2D(-300.0, -250.0), FVector2D(500.0, 420.0)))
	{
		return false;
	}
	Fixture.AddBar(0.0, FARBarFixture::BarZ);
	Fixture.AddBar(450.0, FARBarFixture::BarZ);
	TestTrue(TEXT("caught"), Fixture.FlyUntilOn(1.f));
	TestTrue(TEXT("up held: it flies on by itself"), Fixture.SwingUntilOff(2.f));
	TestTrue(TEXT("and catches the next one"), Fixture.FlyUntilOn(1.f));
	Fixture.Tick(1.f);
	TestTrue(TEXT("where it hangs"), Fixture.IsOn() && FVector2D::Distance(Fixture.FeetFrom(450.0), ARBarSwing::HangFeet) < 3.0);

	Fixture.Ability()->LetGo();
	TestFalse(TEXT("let go"), Fixture.IsOn());
	TestFalse(TEXT("it drops past the bar"), Fixture.FlyUntilOn(0.5f));
	TestTrue(TEXT("straight down"), Fixture.Velocity().Z < 0.0 && FMath::Abs(Fixture.Velocity().X) < 5.0);
	return true;
}

AR_BAR_TEST(LeavesOtherBarsAlone)
bool FARBarSwingLeavesOtherBarsAloneTest::RunTest(const FString& /*Parameters*/)
{
	const auto Catches = [this](double Yaw, bool bFloorUnder, bool bJumps)
	{
		FARBarFixture Fixture;
		if (!Fixture.Init(*this, FVector2D(-300.0, -250.0), bJumps ? FVector2D(500.0, 420.0) : FVector2D::ZeroVector))
		{
			return false;
		}
		Fixture.AddBar(0.0, FARBarFixture::BarZ, Yaw);
		if (bFloorUnder)
		{
			ARTest::AddBox(Fixture.WorldWrapper.GetTestWorld(), FVector(100.0, 0.0, FARBarFixture::BarZ - 200.0), FVector(100.0, 200.0, 10.0));
		}
		return Fixture.FlyUntilOn(0.8f);
	};
	TestTrue(TEXT("a little askew is fine"), Catches(25.0, false, true));
	TestFalse(TEXT("along the way"), Catches(90.0, false, true));
	TestFalse(TEXT("no room for the legs"), Catches(0.0, true, true));
	TestFalse(TEXT("a body that only falls in front of it"), Catches(0.0, false, false));
	return true;
}

#undef AR_BAR_TEST
#undef AR_TEST_FLAGS

#endif // WITH_DEV_AUTOMATION_TESTS
