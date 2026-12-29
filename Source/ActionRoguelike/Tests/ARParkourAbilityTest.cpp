// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AbilitySystemComponent.h"
#include "Character/AREnemyCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARGA_BasicAttack.h"
#include "GAS/ARGA_Parkour.h"
#include "GAS/ARGameplayTags.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/**
	 * A test world with a floor (top at z 0) and a character facing +X with its feet on the floor. An obstacle box is
	 * placed with its near face 100 cm in front of the character. Parkour is only probed here, the motion is not ticked.
	 */
	struct FARParkourFixture
	{
		FTestWorldWrapper WorldWrapper;
		AAREnemyCharacter* Actor = nullptr;
		UARAbilitySystemComponent* ASC = nullptr;

		void AddBox(const FVector& Center, const FVector& Extent)
		{
			AActor* Box = WorldWrapper.GetTestWorld()->SpawnActor<AActor>(Center, FRotator::ZeroRotator);
			UBoxComponent* Component = NewObject<UBoxComponent>(Box);
			Component->SetBoxExtent(Extent);
			Component->SetCollisionProfileName(TEXT("BlockAll"));
			Box->SetRootComponent(Component);
			Component->RegisterComponent();
			Box->SetActorLocation(Center);
		}

		/** FloorEndX: the floor stops there (x, cm). LowCeilingZ: a slab above the obstacle whose top is at this height (0 = none). */
		bool Init(FAutomationTestBase& Test, float ObstacleHeight, float Thickness, float FloorEndX = 5000.f, float LowCeilingZ = 0.f)
		{
			if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
			{
				WorldWrapper.ForwardErrorMessages(&Test);
				return false;
			}

			AddBox(FVector((FloorEndX - 5000.f) * 0.5f, 0.f, -50.f), FVector((FloorEndX + 5000.f) * 0.5f, 5000.f, 50.f));
			if (LowCeilingZ > 0.f)
			{
				// 70 cm thick slab from x 80 to 450, clear of the character at x 0.
				AddBox(FVector(265.f, 0.f, LowCeilingZ - 35.f), FVector(185.f, 300.f, 35.f));
			}
			if (ObstacleHeight > 0.f)
			{
				AddBox(FVector(100.f + Thickness * 0.5f, 0.f, ObstacleHeight * 0.5f), FVector(Thickness * 0.5f, 300.f, ObstacleHeight * 0.5f));
			}

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Actor = WorldWrapper.GetTestWorld()->SpawnActor<AAREnemyCharacter>(FVector(0.f, 0.f, 96.f), FRotator::ZeroRotator, Params);
			ASC = Actor ? Actor->FindComponentByClass<UARAbilitySystemComponent>() : nullptr;
			if (!Test.TestNotNull(TEXT("character spawned with an ASC"), ASC))
			{
				return false;
			}

			Actor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			ASC->GiveAbility(FGameplayAbilitySpec(UARGA_Parkour::StaticClass(), 1));
			ASC->GiveAbility(FGameplayAbilitySpec(UARGA_BasicAttack::StaticClass(), 1));
			return true;
		}

		bool TryParkour() const
		{
			return ASC->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_Parkour.GetTag()));
		}

		bool Parkouring() const { return ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()); }

		/** True when the capsule overlaps something blocking (the obstacle or the floor). */
		bool CapsuleBlocked() const
		{
			const UCapsuleComponent* Capsule = Actor->GetCapsuleComponent();
			FCollisionQueryParams Params(NAME_None, false, Actor);
			return WorldWrapper.GetTestWorld()->OverlapBlockingTestByChannel(Actor->GetActorLocation(), FQuat::Identity, ECC_Pawn,
				FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight()), Params);
		}

		/** Ticks the world until the ability ends; returns how many ticks the capsule overlapped geometry on the way. */
		int32 TickUntilDone(int32 MaxTicks = 60)
		{
			int32 Overlaps = 0;
			for (int32 i = 0; i < MaxTicks && Parkouring(); ++i)
			{
				WorldWrapper.TickTestWorld(0.05f);
				Overlaps += CapsuleBlocked() ? 1 : 0;
			}
			return Overlaps;
		}
	};
}

namespace
{
	/** Sets the ability's clip table for the duration of a test (the granted instance copies the class defaults). */
	struct FARClipTableGuard
	{
		TArray<FARParkourClip> Saved;

		explicit FARClipTableGuard(const TArray<FARParkourClip>& NewClips)
		{
			UARGA_Parkour* Defaults = GetMutableDefault<UARGA_Parkour>();
			Saved = Defaults->Clips;
			Defaults->Clips = NewClips;
		}

		~FARClipTableGuard() { GetMutableDefault<UARGA_Parkour>()->Clips = Saved; }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityClipFallbackTest, "ActionRoguelike.Parkour.Ability.ClipsWithoutMontageSupportFallBack", AR_TEST_FLAGS)
bool FARParkourAbilityClipFallbackTest::RunTest(const FString& Parameters)
{
	// A table is configured, but this character has no Motion Warping component and no animation instance (and the clip has
	// no montage asset): the ability must still move the character with the interpolated move.
	FARParkourClip Clip;
	Clip.Move = EARParkourMoveKind::Vault;
	Clip.MinHeight = 50.f;
	Clip.MaxHeight = 120.f;
	Clip.Variant = EARParkourVariant::Stand;
	const FARClipTableGuard Guard({Clip});

	FARParkourFixture F;
	if (!F.Init(*this, 90.f, 55.f)) { return false; }
	TestTrue(TEXT("vault starts with a clip table but no way to play it"), F.TryParkour());
	const int32 Overlaps = F.TickUntilDone();
	TestEqual(TEXT("the capsule never overlaps geometry on the way"), Overlaps, 0);
	TestFalse(TEXT("State.Parkouring is removed at the end"), F.Parkouring());
	TestEqual(TEXT("it arrives behind the wall"), F.Actor->GetActorLocation().X, 202.0, 5.0);
	TestTrue(TEXT("walking again"), F.Actor->GetCharacterMovement()->MovementMode == MOVE_Walking);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityBufferGapTest, "ActionRoguelike.Parkour.Ability.NoJumpBufferOverGap", AR_TEST_FLAGS)
bool FARParkourAbilityBufferGapTest::RunTest(const FString& Parameters)
{
	// Found in PIE: a press on a ledge facing a wall across a gap waited for a run-up that ran off the ledge, and never jumped.
	FARParkourClip Clip;
	Clip.Move = EARParkourMoveKind::Mantle;
	Clip.MinHeight = 100.f;
	Clip.MaxHeight = 200.f;
	Clip.Variant = EARParkourVariant::Run;

	struct FCase { const TCHAR* Name; float FloorEndX; float FloorAgainX; bool bWaits; };
	const FCase Cases[] = {
		{TEXT("open floor: the press waits for the run-up"), 5000.f, 0.f, true},
		// The capsule at the run-up's end (x 190) is clear of this edge.
		{TEXT("floor ends at x 120: no wait"), 120.f, 0.f, false},
		// Between the samples a midpoint-and-end check would take (x 95 and 190), wider than the capsule.
		{TEXT("100 cm gap from x 100 to 200: no wait"), 100.f, 200.f, false},
		// A seam the capsule rests across is floor.
		{TEXT("10 cm seam at x 120: the press waits"), 120.f, 130.f, true},
	};
	for (const FCase& Case : Cases)
	{
		FARParkourFixture F;
		if (!F.Init(*this, 0.f, 0.f, Case.FloorEndX)) { return false; }
		if (Case.FloorAgainX > 0.f)
		{
			F.AddBox(FVector((Case.FloorAgainX + 5000.f) * 0.5f, 0.f, -50.f), FVector((5000.f - Case.FloorAgainX) * 0.5f, 5000.f, 50.f));
		}
		// A 120 cm block whose face is 350 cm ahead: the run-up to the clip's start ends about 190 cm ahead.
		F.AddBox(FVector(500.f, 0.f, 60.f), FVector(150.f, 300.f, 60.f));
		UCharacterMovementComponent* Movement = F.Actor->GetCharacterMovement();
		Movement->Velocity = FVector(400.f, 0.f, 0.f);
		Movement->UpdateComponentVelocity();
		UARGA_Parkour* Parkour = nullptr;
		for (const FGameplayAbilitySpec& Spec : F.ASC->GetActivatableAbilities())
		{
			Parkour = Parkour ? Parkour : Cast<UARGA_Parkour>(Spec.GetPrimaryInstance());
		}
		if (!TestNotNull(TEXT("parkour ability instance"), Parkour)) { return false; }
		// Set on the instance: it does not pick up a clip table changed on the class defaults after it was created.
		Parkour->Clips = {Clip};
		TestEqual(Case.Name, Parkour->ShouldBufferJump(0.6f), Case.bWaits);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityVaultTest, "ActionRoguelike.Parkour.Ability.VaultAndMantle", AR_TEST_FLAGS)
bool FARParkourAbilityVaultTest::RunTest(const FString& Parameters)
{
	{
		FARParkourFixture F;
		if (!F.Init(*this, 90.f, 55.f)) { return false; }
		TestTrue(TEXT("a 90 cm wall can be vaulted"), F.TryParkour());
		TestTrue(TEXT("State.Parkouring is on while it runs"), F.Parkouring());
	}
	{
		FARParkourFixture F;
		if (!F.Init(*this, 200.f, 300.f)) { return false; }
		TestTrue(TEXT("a 200 cm ledge can be mantled"), F.TryParkour());
		TestTrue(TEXT("State.Parkouring is on while it runs"), F.Parkouring());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityRejectTest, "ActionRoguelike.Parkour.Ability.Rejected", AR_TEST_FLAGS)
bool FARParkourAbilityRejectTest::RunTest(const FString& Parameters)
{
	{
		FARParkourFixture F;
		if (!F.Init(*this, 0.f, 0.f)) { return false; }
		TestFalse(TEXT("no obstacle: no parkour"), F.TryParkour());
		TestFalse(TEXT("State.Parkouring stays off"), F.Parkouring());
	}
	{
		FARParkourFixture F;
		if (!F.Init(*this, 300.f, 300.f)) { return false; }
		TestFalse(TEXT("a 300 cm wall is too high"), F.TryParkour());
	}
	{
		FARParkourFixture F;
		if (!F.Init(*this, 90.f, 400.f)) { return false; }
		TestTrue(TEXT("a thick low block is climbed onto instead of vaulted"), F.TryParkour());
	}
	// Found in PIE: with no clip for the move, a low step 350 cm away was glided to by the interpolated move in the running pose.
	{
		FARParkourFixture F;
		if (!F.Init(*this, 0.f, 0.f)) { return false; }
		F.AddBox(FVector(400.f, 0.f, 29.f), FVector(150.f, 300.f, 29.f));
		TestFalse(TEXT("a low step 250 cm away without a clip is a plain jump"), F.TryParkour());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityNeighbourTest, "ActionRoguelike.Parkour.Ability.VaultWithObstacleBehind", AR_TEST_FLAGS)
bool FARParkourAbilityNeighbourTest::RunTest(const FString& Parameters)
{
	// Found in PIE: the back-face trace started 400 cm behind the wall, inside the next obstacle, and every wall
	// with another obstacle within 400 cm behind it was treated as thick. Wall x 100..160, ledge face 150 cm behind it.
	FARParkourFixture F;
	if (!F.Init(*this, 90.f, 60.f)) { return false; }
	F.AddBox(FVector(460.f, 0.f, 100.f), FVector(150.f, 300.f, 100.f));
	TestTrue(TEXT("a 60 cm wall with a ledge 150 cm behind it can be vaulted"), F.TryParkour());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityGapTest, "ActionRoguelike.Parkour.Ability.NoVaultOverGap", AR_TEST_FLAGS)
bool FARParkourAbilityGapTest::RunTest(const FString& Parameters)
{
	// Codex review: the floor was checked just past the obstacle edge, but the capsule lands one radius further.
	// Obstacle spans x 100..155; the floor ends at x 180, so the sampled point (160) has floor and the landing (194) does not.
	FARParkourFixture F;
	if (!F.Init(*this, 90.f, 55.f, 180.f)) { return false; }
	// Nothing to land on behind it: the obstacle is climbed onto, never vaulted over the gap.
	TestTrue(TEXT("no vault onto air: the top is climbed onto instead"), F.TryParkour());
	F.TickUntilDone();
	// The top is 55 cm deep, a capsule is wider than that: it stands in the middle of the top (x 100..155), not at its far edge.
	TestEqual(TEXT("it ends in the middle of the obstacle, not over the gap"), F.Actor->GetActorLocation().X, 127.5, 8.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityCeilingTest, "ActionRoguelike.Parkour.Ability.CeilingIsNotATop", AR_TEST_FLAGS)
bool FARParkourAbilityCeilingTest::RunTest(const FString& Parameters)
{
	// Codex review: a 90 cm wall under a slab whose upper surface is at 220 cm was mantled onto the slab.
	FARParkourFixture F;
	if (!F.Init(*this, 90.f, 55.f, 5000.f, 220.f)) { return false; }
	TestFalse(TEXT("the slab above is not the obstacle top"), F.TryParkour());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityShapeTest, "ActionRoguelike.Parkour.Ability.ThicknessAndWidth", AR_TEST_FLAGS)
bool FARParkourAbilityShapeTest::RunTest(const FString& Parameters)
{
	// Codex review: thickness was measured in 25 cm steps, so a 154 cm wall passed the 150 cm limit.
	{
		FARParkourFixture F;
		if (!F.Init(*this, 90.f, 58.f)) { return false; }
		TestTrue(TEXT("58 cm thick still vaults"), F.TryParkour());
	}
	{
		FARParkourFixture F;
		if (!F.Init(*this, 90.f, 154.f)) { return false; }
		TestTrue(TEXT("154 cm thick is climbed onto instead of vaulted"), F.TryParkour());
	}
	// Codex review: a 200 cm pillar only 30 cm deep was mantled; the capsule centre would stand beyond its top.
	{
		FARParkourFixture F;
		if (!F.Init(*this, 200.f, 30.f)) { return false; }
		TestFalse(TEXT("a narrow pillar cannot be mantled"), F.TryParkour());
	}
	{
		FARParkourFixture F;
		if (!F.Init(*this, 90.f, 30.f)) { return false; }
		TestTrue(TEXT("a low narrow pillar can still be vaulted"), F.TryParkour());
	}
	// A top deeper than 1.5 capsule radii but too shallow for the capsule at the usual spot: the capsule stands in the middle of it.
	{
		FARParkourFixture F;
		if (!F.Init(*this, 150.f, 70.f)) { return false; }
		if (!TestTrue(TEXT("a 70 cm deep top is mantled"), F.TryParkour())) { return false; }
		F.TickUntilDone(200);
		// The top spans x 100..170, the capsule is wider than half of it: it ends in the middle.
		TestEqual(TEXT("ends in the middle of the top"), F.Actor->GetActorLocation().X, 135.0, 6.0);
	}
	{
		FARParkourFixture F;
		if (!F.Init(*this, 150.f, 45.f)) { return false; }
		TestFalse(TEXT("a 45 cm deep top is too shallow to stand on"), F.TryParkour());
	}
	// The same for the width: a 150 cm high block, 100 cm deep, in front of the character.
	{
		FARParkourFixture F;
		if (!F.Init(*this, 0.f, 0.f)) { return false; }
		F.AddBox(FVector(150.f, 0.f, 75.f), FVector(50.f, 20.f, 75.f));
		TestFalse(TEXT("a block 40 cm wide is too narrow to stand on"), F.TryParkour());
	}
	{
		FARParkourFixture F;
		if (!F.Init(*this, 0.f, 0.f)) { return false; }
		F.AddBox(FVector(150.f, 0.f, 75.f), FVector(50.f, 100.f, 75.f));
		TestTrue(TEXT("a block 200 cm wide can be mantled"), F.TryParkour());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityMotionTest, "ActionRoguelike.Parkour.Ability.MotionReachesTarget", AR_TEST_FLAGS)
bool FARParkourAbilityMotionTest::RunTest(const FString& Parameters)
{
	{
		FARParkourFixture F;
		if (!F.Init(*this, 90.f, 55.f)) { return false; }
		TestTrue(TEXT("vault starts"), F.TryParkour());
		const int32 Overlaps = F.TickUntilDone();
		TestEqual(TEXT("vault: the capsule never overlaps geometry on the way"), Overlaps, 0);
		TestFalse(TEXT("vault: State.Parkouring is removed at the end"), F.Parkouring());
		TestEqual(TEXT("vault: ends 47 cm behind the back face"), F.Actor->GetActorLocation().X, 202.0, 5.0);
		TestEqual(TEXT("vault: ends standing on the floor"), F.Actor->GetActorLocation().Z, 97.0, 5.0);
		TestTrue(TEXT("vault: back in walking mode"), F.Actor->GetCharacterMovement()->MovementMode == MOVE_Walking);
	}
	{
		FARParkourFixture F;
		if (!F.Init(*this, 200.f, 300.f)) { return false; }
		TestTrue(TEXT("mantle starts"), F.TryParkour());
		const int32 Overlaps = F.TickUntilDone();
		TestEqual(TEXT("mantle: the capsule never overlaps geometry on the way"), Overlaps, 0);
		TestFalse(TEXT("mantle: State.Parkouring is removed at the end"), F.Parkouring());
		TestEqual(TEXT("mantle: ends on the ledge"), F.Actor->GetActorLocation().X, 152.0, 5.0);
		TestEqual(TEXT("mantle: ends standing on top"), F.Actor->GetActorLocation().Z, 297.0, 5.0);
		TestTrue(TEXT("mantle: back in walking mode"), F.Actor->GetCharacterMovement()->MovementMode == MOVE_Walking);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityHitchTest, "ActionRoguelike.Parkour.Ability.LongFrameDoesNotCutCorners", AR_TEST_FLAGS)
bool FARParkourAbilityHitchTest::RunTest(const FString& Parameters)
{
	// Codex review: a frame that spans a path corner swept the straight chord across it. At 0.2 s per frame the lift
	// ends inside the first frame; the chord from the start to the first position would run into the wall. The project
	// clamps frames to 0.05 s (ADR-48), so this world lifts the limit.
	FARParkourFixture F;
	if (!F.Init(*this, 90.f, 55.f)) { return false; }
	F.WorldWrapper.GetTestWorld()->GetWorldSettings()->MaxUndilatedFrameTime = 0.2f;
	TestTrue(TEXT("vault starts"), F.TryParkour());
	for (int32 i = 0; i < 10 && F.Parkouring(); ++i)
	{
		F.WorldWrapper.TickTestWorld(0.2f);
	}
	TestFalse(TEXT("the vault completed instead of being blocked and cancelled"), F.Parkouring());
	TestEqual(TEXT("it arrives behind the wall"), F.Actor->GetActorLocation().X, 202.0, 5.0);
	TestTrue(TEXT("walking again"), F.Actor->GetCharacterMovement()->MovementMode == MOVE_Walking);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourLongFrameTest, "ActionRoguelike.Parkour.LongFrameIsClamped", AR_TEST_FLAGS)
bool FARParkourLongFrameTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	WorldWrapper.CreateTestWorld(EWorldType::Game);
	WorldWrapper.BeginPlayInTestWorld();
	const UWorld* World = WorldWrapper.GetTestWorld();
	const double Before = World->GetTimeSeconds();
	WorldWrapper.TickTestWorld(0.28f);
	TestEqual(TEXT("a 0.28 s stall moves the game on by one 0.05 s step"), World->GetTimeSeconds() - Before, 0.05, 0.001);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityCancelTest, "ActionRoguelike.Parkour.Ability.CancelMidMove", AR_TEST_FLAGS)
bool FARParkourAbilityCancelTest::RunTest(const FString& Parameters)
{
	FARParkourFixture F;
	if (!F.Init(*this, 90.f, 55.f)) { return false; }
	TestTrue(TEXT("vault starts"), F.TryParkour());
	for (int32 i = 0; i < 4; ++i)
	{
		F.WorldWrapper.TickTestWorld(0.05f);
	}
	TestTrue(TEXT("still moving after 0.2 s"), F.Parkouring());

	F.ASC->CancelAbilities();
	TestFalse(TEXT("State.Parkouring is removed by a cancel"), F.Parkouring());
	TestTrue(TEXT("a cancelled move leaves the character falling, not stuck in custom mode"),
		F.Actor->GetCharacterMovement()->MovementMode == MOVE_Falling);
	TestFalse(TEXT("and not inside geometry"), F.CapsuleBlocked());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourAbilityBlockingTest, "ActionRoguelike.Parkour.Ability.BlocksAttack", AR_TEST_FLAGS)
bool FARParkourAbilityBlockingTest::RunTest(const FString& Parameters)
{
	{
		FARParkourFixture F;
		if (!F.Init(*this, 90.f, 55.f)) { return false; }
		F.ASC->AddLooseGameplayTag(TAG_State_Attacking.GetTag());
		TestFalse(TEXT("no parkour while attacking"), F.TryParkour());
	}
	{
		FARParkourFixture F;
		if (!F.Init(*this, 90.f, 55.f)) { return false; }
		TestTrue(TEXT("parkour starts"), F.TryParkour());
		TestFalse(TEXT("no attack while parkouring"), F.ASC->TryActivateAbilityByClass(UARGA_BasicAttack::StaticClass()));
	}
	{
		FARParkourFixture F;
		if (!F.Init(*this, 0.f, 0.f)) { return false; }
		TestTrue(TEXT("attack works when not parkouring (control case)"), F.ASC->TryActivateAbilityByClass(UARGA_BasicAttack::StaticClass()));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
