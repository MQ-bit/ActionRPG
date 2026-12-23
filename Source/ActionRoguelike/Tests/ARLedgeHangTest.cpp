// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "Character/AREnemyCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Core/ARLedgeHang.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARGA_LedgeHang.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARParkourProbe.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** A floor (top at z 0) and a character at the origin facing +X. It has no anim instance, so the ability moves the capsule without clips. */
	struct FARLedgeHangFixture
	{
		static constexpr float WallX = 80.f;

		FTestWorldWrapper WorldWrapper;
		AAREnemyCharacter* Actor = nullptr;
		UARAbilitySystemComponent* ASC = nullptr;

		AActor* AddBox(const FVector& Center, const FVector& Extent)
		{
			AActor* Box = WorldWrapper.GetTestWorld()->SpawnActor<AActor>(Center, FRotator::ZeroRotator);
			UBoxComponent* Component = NewObject<UBoxComponent>(Box);
			Component->SetBoxExtent(Extent);
			Component->SetCollisionProfileName(TEXT("BlockAll"));
			Box->SetRootComponent(Component);
			Component->RegisterComponent();
			Box->SetActorLocation(Center);
			return Box;
		}

		/** A wall from BottomZ to TopZ whose near face is at WallX. */
		AActor* AddWall(float TopZ, float BottomZ = 0.f)
		{
			return AddBox(FVector(WallX + 150.f, 0.f, (TopZ + BottomZ) * 0.5f), FVector(150.f, 300.f, (TopZ - BottomZ) * 0.5f));
		}

		bool Init(FAutomationTestBase& Test)
		{
			if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
			{
				WorldWrapper.ForwardErrorMessages(&Test);
				return false;
			}
			AddBox(FVector(0.f, 0.f, -50.f), FVector(5000.f, 5000.f, 50.f));

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Actor = WorldWrapper.GetTestWorld()->SpawnActor<AAREnemyCharacter>(FVector(0.f, 0.f, 98.f), FRotator::ZeroRotator, Params);
			ASC = Actor ? Actor->FindComponentByClass<UARAbilitySystemComponent>() : nullptr;
			if (!Test.TestNotNull(TEXT("character spawned with an ASC"), ASC))
			{
				return false;
			}
			Actor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			ASC->GiveAbility(FGameplayAbilitySpec(UARGA_LedgeHang::StaticClass(), 1));
			return true;
		}

		bool Finds() const
		{
			FARHangLedge Ledge;
			return ARParkourProbe::FindHangLedge(*Actor, 120.f, Ledge);
		}

		bool TryHang() const { return ASC->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_LedgeHang.GetTag())); }
		bool HasHangTags() const { return ASC->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()) && ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()); }
		UARGA_LedgeHang* Ability() const { return Cast<UARGA_LedgeHang>(ASC->GetActivatableAbilities()[0].GetPrimaryInstance()); }
		double FeetZ() const { return Actor->GetActorLocation().Z - Actor->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); }
		EMovementMode Mode() const { return Actor->GetCharacterMovement()->MovementMode; }
		bool IgnoresAnything() const { return Actor->GetCapsuleComponent()->GetMoveIgnoreComponents().Num() > 0; }

		void Tick(float Seconds)
		{
			for (float Time = 0.f; Time < Seconds; Time += 0.02f)
			{
				WorldWrapper.TickTestWorld(0.02f);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangRuleTest, "ActionRoguelike.LedgeHang.Rules", AR_TEST_FLAGS)
bool FARLedgeHangRuleTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("too low: the feet would be in the floor"), ARLedgeHang::CanGrab(ARLedgeHang::MinLedgeHeight - 1.0));
	TestTrue(TEXT("lowest"), ARLedgeHang::CanGrab(ARLedgeHang::MinLedgeHeight));
	TestTrue(TEXT("highest"), ARLedgeHang::CanGrab(ARLedgeHang::MaxLedgeHeight));
	TestFalse(TEXT("too high"), ARLedgeHang::CanGrab(ARLedgeHang::MaxLedgeHeight + 1.0));

	const FVector Feet = ARLedgeHang::HangFeet(FVector(100.0, 50.0, 300.0), FVector(0.0, 1.0, 0.0));
	TestEqual(TEXT("in front of the wall and below the ledge"), Feet,
		FVector(100.0, 50.0 - ARLedgeHang::WallDistance, 300.0 - ARLedgeHang::LedgeAboveFeet));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangProbeTest, "ActionRoguelike.LedgeHang.Probe", AR_TEST_FLAGS)
bool FARLedgeHangProbeTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	TestFalse(TEXT("no wall"), F.Finds());

	AActor* Wall = F.AddWall(300.f);
	FARHangLedge Ledge;
	TestTrue(TEXT("300 cm wall"), ARParkourProbe::FindHangLedge(*F.Actor, 120.f, Ledge));
	TestTrue(TEXT("edge at the top of the near face"), Ledge.Edge.Equals(FVector(FARLedgeHangFixture::WallX, 0.0, 300.0), 0.5));
	TestTrue(TEXT("into the wall"), Ledge.Inward.Equals(FVector::ForwardVector, 0.01));
	TestTrue(TEXT("stands on the top, behind the edge"), Ledge.StandCenter.X > FARLedgeHangFixture::WallX && FMath::IsNearlyEqual(Ledge.StandCenter.Z, 300.0 + 96.0, 3.0));

	F.Actor->SetActorRotation(FRotator(0.f, 180.f, 0.f));
	TestFalse(TEXT("facing away"), F.Finds());
	F.Actor->SetActorRotation(FRotator::ZeroRotator);

	AActor* Ceiling = F.AddBox(FVector(230.f, 0.f, 420.f), FVector(150.f, 300.f, 20.f));
	TestFalse(TEXT("no room to stand on top"), F.Finds());
	Ceiling->Destroy();
	AActor* Overhang = F.AddBox(FVector(0.f, 0.f, 240.f), FVector(60.f, 300.f, 10.f));
	TestFalse(TEXT("something above the head on the way up"), F.Finds());
	Overhang->Destroy();
	AActor* Beam = F.AddBox(FVector(10.f, 0.f, 420.f), FVector(20.f, 300.f, 20.f));
	TestFalse(TEXT("something above the hanging body, the spot on top is free"), F.Finds());
	Beam->Destroy();
	TestTrue(TEXT("clear again"), F.Finds());
	Wall->Destroy();

	for (const float Height : {200.f, 340.f})
	{
		AActor* Other = F.AddWall(Height);
		TestFalse(FString::Printf(TEXT("%.0f cm wall"), Height), F.Finds());
		Other->Destroy();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangClimbTest, "ActionRoguelike.LedgeHang.GrabHangClimb", AR_TEST_FLAGS)
bool FARLedgeHangClimbTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	TestFalse(TEXT("nothing to grab: the press stays a jump"), F.TryHang());

	F.AddWall(300.f);
	if (!TestTrue(TEXT("grabs"), F.TryHang())) { return false; }
	TestTrue(TEXT("tags on"), F.HasHangTags());
	F.Ability()->ClimbUp();
	F.Tick(1.f);
	TestTrue(TEXT("a press on the way up is ignored: hangs"), F.HasHangTags());
	TestEqual(TEXT("hang height"), F.FeetZ(), 300.0 - ARLedgeHang::LedgeAboveFeet, 1.0);

	const FVector Hanging = F.Actor->GetActorLocation();
	F.Tick(3.f);
	TestTrue(TEXT("stays where it hangs"), F.Actor->GetActorLocation().Equals(Hanging, 0.1));

	FARHangLedge Ledge;
	AActor* Blocker = F.AddBox(FVector(FARLedgeHangFixture::WallX + 60.f, 0.f, 380.f), FVector(20.f, 20.f, 60.f));
	F.Ability()->ClimbUp();
	F.Tick(1.f);
	TestTrue(TEXT("something stands on top: keeps hanging"), F.HasHangTags() && F.Actor->GetActorLocation().Equals(Hanging, 0.1));
	Blocker->Destroy();
	AActor* Beam = F.AddBox(FVector(10.f, 0.f, 420.f), FVector(20.f, 300.f, 20.f));
	F.Ability()->ClimbUp();
	F.Tick(1.f);
	TestTrue(TEXT("something came above the body: keeps hanging"), F.HasHangTags() && F.Actor->GetActorLocation().Equals(Hanging, 0.1));
	Beam->Destroy();

	F.Ability()->ClimbUp();
	F.Tick(1.2f);
	TestFalse(TEXT("tags off"), F.ASC->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()) || F.ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()));
	TestEqual(TEXT("stands on the top"), F.FeetZ(), 300.0, 4.0);
	TestTrue(TEXT("walking"), F.Mode() == MOVE_Walking);
	TestFalse(TEXT("collides with the wall again"), F.IgnoresAnything());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangLeaveTest, "ActionRoguelike.LedgeHang.LetGoAndCancel", AR_TEST_FLAGS)
bool FARLedgeHangLeaveTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	F.AddWall(300.f);

	for (const bool bStagger : {false, true})
	{
		const FString Case = bStagger ? TEXT("stagger: ") : TEXT("let go: ");
		F.Actor->SetActorLocation(FVector(0.f, 0.f, 98.f), false, nullptr, ETeleportType::ResetPhysics);
		F.Tick(0.1f);
		if (!TestTrue(Case + TEXT("grabs"), F.TryHang())) { return false; }
		F.Tick(1.f);
		TestTrue(Case + TEXT("hangs"), F.HasHangTags());

		if (bStagger)
		{
			F.Actor->Stagger(FVector::ZeroVector, 0.5f);
		}
		else
		{
			F.Ability()->LetGo();
		}
		F.Tick(0.2f);
		TestFalse(Case + TEXT("tags off"), F.ASC->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()) || F.ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()));
		TestFalse(Case + TEXT("collides with the wall again"), F.IgnoresAnything());
		F.Tick(1.5f);
		TestEqual(Case + TEXT("back on the floor"), F.FeetZ(), 0.0, 4.0);
		TestTrue(Case + TEXT("in front of the wall"), F.Actor->GetActorLocation().X < FARLedgeHangFixture::WallX);
	}
	return true;
}

#endif
