// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AbilitySystemComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ARThrow.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARGameplayTags.h"
#include "Throw/ARThrowable.h"
#include "Throw/ARThrowComponent.h"
#include "Throw/ARThrownBottle.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	template <typename T>
	T* SpawnThrowTestActor(UWorld* World, const FVector& Location)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return World->SpawnActor<T>(Location, FRotator::ZeroRotator, Params);
	}

	/** A 2000 x 2000 cm floor whose top is at Z = 0. */
	void SpawnFloor(UWorld* World)
	{
		AStaticMeshActor* Floor = SpawnThrowTestActor<AStaticMeshActor>(World, FVector(0.f, 0.f, -50.f));
		// A spawned static mesh actor is Static: it refuses a mesh set after registration.
		Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Floor->SetActorScale3D(FVector(20.f, 20.f, 1.f));
	}

	AARThrownBottle* FindBottle(UWorld* World)
	{
		for (TActorIterator<AARThrownBottle> It(World); It; ++It)
		{
			if (IsValid(*It))
			{
				return *It;
			}
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowPickupTest, "ActionRoguelike.Throw.PickUpUpToThree", AR_TEST_FLAGS)
bool FARThrowPickupTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	UARThrowComponent* Carrier = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	if (!TestNotNull(TEXT("player with a throw component"), Carrier))
	{
		return false;
	}
	TestEqual(TEXT("starts empty"), Carrier->GetCount(), 0);

	// Walking into a bottle: spawning one on the player starts the overlap.
	AARThrowable* Touched = SpawnThrowTestActor<AARThrowable>(World, Player->GetActorLocation());
	WorldWrapper.TickTestWorld(0.1f);
	TestEqual(TEXT("overlap picks the bottle up"), Carrier->GetCount(), 1);
	TestTrue(TEXT("the picked bottle is gone"), !IsValid(Touched));

	AARThrowable* Second = SpawnThrowTestActor<AARThrowable>(World, FVector(1000.f, 0.f, 0.f));
	AARThrowable* Third = SpawnThrowTestActor<AARThrowable>(World, FVector(1000.f, 300.f, 0.f));
	AARThrowable* Fourth = SpawnThrowTestActor<AARThrowable>(World, FVector(1000.f, 600.f, 0.f));
	TestTrue(TEXT("second"), Second->TryPickUp(Player));
	TestTrue(TEXT("third"), Third->TryPickUp(Player));
	TestEqual(TEXT("three carried"), Carrier->GetCount(), 3);
	TestFalse(TEXT("a fourth is left lying"), Fourth->TryPickUp(Player));
	TestTrue(TEXT("the fourth stays in the level"), IsValid(Fourth));
	TestEqual(TEXT("still three"), Carrier->GetCount(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowAbilityTest, "ActionRoguelike.Throw.ThrowUsesOneAndKeepsCrouch", AR_TEST_FLAGS)
bool FARThrowAbilityTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnFloor(World);
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	UARThrowComponent* Carrier = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	UAbilitySystemComponent* ASC = Player ? Player->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
	if (!TestNotNull(TEXT("throw component"), Carrier) || !TestNotNull(TEXT("ability system"), ASC))
	{
		return false;
	}
	const FVector Target(800.f, 0.f, 0.f);

	// Nothing to throw: no throw.
	Player->ARThrowAt(Target.X, Target.Y, Target.Z);
	TestFalse(TEXT("empty-handed: no throw"), ASC->HasMatchingGameplayTag(TAG_State_Throwing.GetTag()));

	// Crouched with one bottle: the throw keeps the crouch.
	UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Walking);
	Player->ARCrouch();
	Movement->Crouch(false);
	Carrier->AddThrowable();
	const FVector Expected = Carrier->GetLaunchVelocity(Target);
	Player->ARThrowAt(Target.X, Target.Y, Target.Z);
	TestTrue(TEXT("throwing"), ASC->HasMatchingGameplayTag(TAG_State_Throwing.GetTag()));
	TestNull(TEXT("no bottle before the release"), FindBottle(World));

	// Timers fire a tick or two late in the test world: well past the 0.2 s release.
	for (int32 Tick = 0; Tick < 6; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	AARThrownBottle* Bottle = FindBottle(World);
	TestNotNull(TEXT("a bottle flies"), Bottle);
	TestEqual(TEXT("one used"), Carrier->GetCount(), 0);
	TestFalse(TEXT("the throw ended"), ASC->HasMatchingGameplayTag(TAG_State_Throwing.GetTag()));
	TestTrue(TEXT("still crouching"), Movement->bWantsToCrouch);
	if (Bottle)
	{
		TestTrue(TEXT("flies the previewed arc: horizontal direction"), Bottle->GetVelocity().GetSafeNormal2D().Equals(Expected.GetSafeNormal2D(), 1e-3));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrownBottleTest, "ActionRoguelike.Throw.BottleFollowsArcAndBreaks", AR_TEST_FLAGS)
bool FARThrownBottleTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnFloor(World);

	const FVector Start(0.f, 0.f, 150.f);
	const FVector Velocity = ARThrow::LaunchToward(Start, FVector(700.f, 0.f, 0.f), 1500.0, World->GetGravityZ());
	AARThrownBottle* Bottle = SpawnThrowTestActor<AARThrownBottle>(World, Start);
	if (!TestNotNull(TEXT("bottle"), Bottle))
	{
		return false;
	}
	Bottle->Launch(Velocity);

	// Mid-flight it is where the preview formula puts it.
	double Elapsed = 0.0;
	for (int32 Tick = 0; Tick < 10; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
		Elapsed += 0.02;
	}
	if (TestTrue(TEXT("still flying after 0.2 s"), IsValid(Bottle)))
	{
		const FVector Predicted = ARThrow::PointAt(Start, Velocity, World->GetGravityZ(), Elapsed);
		TestTrue(FString::Printf(TEXT("within 10 cm of the preview (off by %.1f cm)"), FVector::Dist(Bottle->GetActorLocation(), Predicted)),
			FVector::Dist(Bottle->GetActorLocation(), Predicted) <= 10.0);
	}

	for (int32 Tick = 0; Tick < 100 && IsValid(Bottle); ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	TestFalse(TEXT("breaks on the floor"), IsValid(Bottle));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
