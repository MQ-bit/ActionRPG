// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AbilitySystemComponent.h"
#include "AI/AREnemyAIController.h"
#include "BrainComponent.h"
#include "Character/AREnemyCharacter.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARAttributeSet.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARGE_Damage.h"
#include "NavigationPath.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig.h"
#include "Perception/AISense_Sight.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** A test world with one enemy; its ASC and attribute set are initialised by BeginPlay. */
	struct FARCombatFixture
	{
		FTestWorldWrapper WorldWrapper;
		AAREnemyCharacter* Enemy = nullptr;
		UARAbilitySystemComponent* ASC = nullptr;
		UARAttributeSet* Set = nullptr;

		template <typename T>
		T* Spawn()
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return WorldWrapper.GetTestWorld()->SpawnActor<T>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
		}

		bool Init(FAutomationTestBase& Test)
		{
			if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
			{
				WorldWrapper.ForwardErrorMessages(&Test);
				return false;
			}

			Enemy = Spawn<AAREnemyCharacter>();
			ASC = Enemy ? Enemy->FindComponentByClass<UARAbilitySystemComponent>() : nullptr;
			Set = ASC ? const_cast<UARAttributeSet*>(ASC->GetSet<UARAttributeSet>()) : nullptr;
			return Test.TestNotNull(TEXT("enemy spawned with an ASC and attribute set"), Set);
		}

		/** Its top is at Z = 0. */
		void SpawnFloor()
		{
			// A spawned static mesh actor is Static: it refuses a mesh set after registration.
			UStaticMeshComponent* Floor = Spawn<AStaticMeshActor>()->GetStaticMeshComponent();
			Floor->SetMobility(EComponentMobility::Movable);
			Floor->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Floor->GetOwner()->SetActorScale3D(FVector(20.f, 20.f, 1.f));
			Floor->GetOwner()->SetActorLocation(FVector(0.f, 0.f, -50.f));
		}

		/** Only the Blueprint enemy has a mesh, an anim instance and a death montage. */
		AAREnemyCharacter* SpawnBlueprintEnemyOnFloor(FAutomationTestBase& Test, const FVector& Location)
		{
			SpawnFloor();
			UClass* EnemyClass = LoadClass<AAREnemyCharacter>(nullptr, TEXT("/Game/Blueprints/Enemy/BP_Enemy.BP_Enemy_C"));
			if (!Test.TestNotNull(TEXT("BP_Enemy loaded"), EnemyClass)) { return nullptr; }
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AAREnemyCharacter* BlueprintEnemy = WorldWrapper.GetTestWorld()->SpawnActor<AAREnemyCharacter>(EnemyClass, Location, FRotator::ZeroRotator, Params);
			if (!Test.TestNotNull(TEXT("enemy spawned"), BlueprintEnemy)) { return nullptr; }
			BlueprintEnemy->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			return BlueprintEnemy;
		}

		void ApplyDamage(float Amount)
		{
			FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UARGE_Damage::StaticClass(), 1.f, ASC->MakeEffectContext());
			Spec.Data->SetSetByCallerMagnitude(TAG_Data_Damage.GetTag(), Amount);
			ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHealthDelegateTest, "ActionRoguelike.Combat.HealthDelegateReportsChange", AR_TEST_FLAGS)
bool FARHealthDelegateTest::RunTest(const FString& Parameters)
{
	FARCombatFixture F;
	if (!F.Init(*this)) { return false; }

	int32 Calls = 0;
	float LastOld = -1.f, LastNew = -1.f, LastMax = -1.f;
	const FDelegateHandle Handle = F.Set->OnHealthChanged.AddLambda([&](float Old, float New, float Max)
	{
		++Calls; LastOld = Old; LastNew = New; LastMax = Max;
	});

	F.ApplyDamage(-30.f);
	TestEqual(TEXT("one broadcast per Health change"), Calls, 1);
	TestEqual(TEXT("old value"), LastOld, 100.f);
	TestEqual(TEXT("new value"), LastNew, 70.f);
	TestEqual(TEXT("max health"), LastMax, 100.f);

	F.Set->OnHealthChanged.Remove(Handle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARDeathTest, "ActionRoguelike.Combat.ZeroHealthKillsOnce", AR_TEST_FLAGS)
bool FARDeathTest::RunTest(const FString& Parameters)
{
	FARCombatFixture F;
	if (!F.Init(*this)) { return false; }

	int32 DiedCount = 0;
	const FDelegateHandle Handle = F.Enemy->OnDied.AddLambda([&](AARCharacterBase*) { ++DiedCount; });

	F.ApplyDamage(-60.f);
	TestFalse(TEXT("alive at 40 health"), F.Enemy->IsDead());
	TestEqual(TEXT("no death yet"), DiedCount, 0);

	F.ApplyDamage(-100.f);
	TestTrue(TEXT("dead at 0 health"), F.Enemy->IsDead());
	TestTrue(TEXT("State.Dead tag is set"), F.ASC->HasMatchingGameplayTag(TAG_State_Dead.GetTag()));
	TestEqual(TEXT("died broadcast once"), DiedCount, 1);
	TestTrue(TEXT("collision is off"), F.Enemy->GetCapsuleComponent()->GetCollisionEnabled() == ECollisionEnabled::NoCollision);

	F.ApplyDamage(-10.f);
	TestEqual(TEXT("hitting a corpse does not kill it again"), DiedCount, 1);

	F.Enemy->OnDied.Remove(Handle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARCorpseFallsTest, "ActionRoguelike.Combat.CorpseLiesOnTheFloor", AR_TEST_FLAGS)
bool FARCorpseFallsTest::RunTest(const FString& Parameters)
{
	FARCombatFixture F;
	if (!F.Init(*this)) { return false; }

	AAREnemyCharacter* Enemy = F.SpawnBlueprintEnemyOnFloor(*this, FVector(300.f, 0.f, 98.f));
	if (!Enemy) { return false; }
	USkeletalMeshComponent* Mesh = Enemy->GetMesh();

	F.ASC = Enemy->FindComponentByClass<UARAbilitySystemComponent>();
	F.ApplyDamage(-1000.f);
	TestFalse(TEXT("the death montage plays before physics takes over"), Mesh->IsSimulatingPhysics());

	constexpr float Dt = 1.f / 60.f;
	float StartHeight = 0.f, PeakHeight = 0.f;
	for (float Time = 0.f; Time < 3.f; Time += Dt)
	{
		F.WorldWrapper.TickTestWorld(Dt);
		if (!TestTrue(TEXT("body is still there"), IsValid(Enemy))) { return false; }
		if (Mesh->IsSimulatingPhysics())
		{
			const float HeadHeight = Mesh->GetBoneLocation(TEXT("head")).Z;
			StartHeight = StartHeight == 0.f ? HeadHeight : StartHeight;
			PeakHeight = FMath::Max(PeakHeight, HeadHeight);
		}
	}
	TestTrue(FString::Printf(TEXT("the body does not spring up when physics starts (%.1f cm)"), PeakHeight - StartHeight), PeakHeight - StartHeight < 10.f);

	TestTrue(TEXT("the body is a ragdoll"), Mesh->IsSimulatingPhysics());
	TestFalse(TEXT("traces and sweeps ignore the corpse"), Mesh->IsQueryCollisionEnabled());
	for (const FName Bone : {FName("pelvis"), FName("head")})
	{
		const float Height = Mesh->GetBoneLocation(Bone).Z;
		TestTrue(FString::Printf(TEXT("%s lies on the floor (%.1f cm)"), *Bone.ToString(), Height), Height > 0.f && Height < 40.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPlayerDeathInAirTest, "ActionRoguelike.Combat.PlayerKilledInTheAirFallsToTheFloor", AR_TEST_FLAGS)
bool FARPlayerDeathInAirTest::RunTest(const FString& Parameters)
{
	FARCombatFixture F;
	if (!F.Init(*this)) { return false; }
	F.SpawnFloor();

	AARPlayerCharacter* Player = F.Spawn<AARPlayerCharacter>();
	USkeletalMesh* Manny = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	if (!TestNotNull(TEXT("player"), Player) || !TestNotNull(TEXT("mesh"), Manny)) { return false; }
	USkeletalMeshComponent* Mesh = Player->GetMesh();
	Mesh->SetSkeletalMeshAsset(Manny);
	Player->SetActorLocation(FVector(0.f, 0.f, 300.f));
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	Player->GetCharacterMovement()->Velocity = FVector(300.f, 0.f, 0.f);

	F.ASC = Player->FindComponentByClass<UARAbilitySystemComponent>();
	F.ApplyDamage(-1000.f);
	TestTrue(TEXT("without a death montage physics takes over at once"), Mesh->IsSimulatingPhysics());

	constexpr float Dt = 1.f / 60.f;
	for (float Time = 0.f; Time < 3.f; Time += Dt)
	{
		F.WorldWrapper.TickTestWorld(Dt);
	}
	for (const FName Bone : {FName("pelvis"), FName("head")})
	{
		const float Height = Mesh->GetBoneLocation(Bone).Z;
		TestTrue(FString::Printf(TEXT("%s lies on the floor (%.1f cm)"), *Bone.ToString(), Height), Height > 0.f && Height < 40.f);
	}
	TestTrue(TEXT("the capsule, and with it the camera, stays with the body"),
		FVector::Dist(Player->GetActorLocation(), Mesh->GetBoneLocation(TEXT("pelvis"))) < 5.0);
	const float Travel = Mesh->GetBoneLocation(TEXT("pelvis")).X;
	TestTrue(FString::Printf(TEXT("the body keeps the speed it had (%.1f cm on)"), Travel), Travel > 60.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAREnemyWalkAnimationTest, "ActionRoguelike.Combat.EnemyLegsMoveOnAPath", AR_TEST_FLAGS)
bool FAREnemyWalkAnimationTest::RunTest(const FString& Parameters)
{
	FARCombatFixture F;
	if (!F.Init(*this)) { return false; }
	AAREnemyCharacter* Enemy = F.SpawnBlueprintEnemyOnFloor(*this, FVector(-800.f, 300.f, 98.f));
	AAIController* Controller = Enemy ? Cast<AAIController>(Enemy->GetController()) : nullptr;
	if (!TestNotNull(TEXT("enemy has an AI controller"), Controller)) { return false; }
	if (UBrainComponent* Brain = Controller->GetBrainComponent()) { Brain->StopLogic(TEXT("test")); }

	constexpr float Dt = 1.f / 60.f;
	for (int32 Tick = 0; Tick < 30; ++Tick) { F.WorldWrapper.TickTestWorld(Dt); }

	// The test world has no nav mesh, so the path is given by hand; the engine's path following still moves the enemy.
	const FVector Start = Enemy->GetActorLocation();
	const FVector Goal = Start + FVector(1500.f, 0.f, 0.f);
	const FNavPathSharedPtr Path = MakeShared<FNavigationPath, ESPMode::ThreadSafe>(TArray<FVector>{ Start, Goal });
	Enemy->GetCharacterMovement()->MaxWalkSpeed = 200.f;
	TestTrue(TEXT("path accepted"), Controller->GetPathFollowingComponent()->RequestMove(FAIMoveRequest(Goal), Path).IsValid());

	FFloatInterval FootAhead(UE_BIG_NUMBER, -UE_BIG_NUMBER);
	for (float Time = 0.f; Time < 3.f; Time += Dt)
	{
		F.WorldWrapper.TickTestWorld(Dt);
		if (Time > 1.f)
		{
			const USkeletalMeshComponent* Mesh = Enemy->GetMesh();
			FootAhead.Include((Mesh->GetBoneLocation(TEXT("foot_l")) - Mesh->GetBoneLocation(TEXT("pelvis"))) | Enemy->GetActorForwardVector());
		}
	}
	const float Moved = FVector::Dist2D(Start, Enemy->GetActorLocation());
	TestTrue(FString::Printf(TEXT("the enemy walked (%.0f cm)"), Moved), Moved > 400.f);
	TestTrue(FString::Printf(TEXT("the left foot swings instead of sliding (%.0f cm)"), FootAhead.Size()), FootAhead.Size() > 40.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARTeamAttitudeTest, "ActionRoguelike.Combat.TeamAttitudeBetweenCharacters", AR_TEST_FLAGS)
bool FARTeamAttitudeTest::RunTest(const FString& Parameters)
{
	FARCombatFixture F;
	if (!F.Init(*this)) { return false; }

	AAREnemyCharacter* OtherEnemy = F.Spawn<AAREnemyCharacter>();
	AARPlayerCharacter* Player = F.Spawn<AARPlayerCharacter>();
	if (!TestNotNull(TEXT("second enemy"), OtherEnemy) || !TestNotNull(TEXT("player"), Player)) { return false; }

	TestTrue(TEXT("enemy sees the player as hostile"), F.Enemy->GetTeamAttitudeTowards(*Player) == ETeamAttitude::Hostile);
	TestTrue(TEXT("player sees the enemy as hostile"), Player->GetTeamAttitudeTowards(*F.Enemy) == ETeamAttitude::Hostile);
	TestTrue(TEXT("enemies are friendly to each other"), F.Enemy->GetTeamAttitudeTowards(*OtherEnemy) == ETeamAttitude::Friendly);
	TestEqual(TEXT("enemy team id"), (int32)F.Enemy->GetGenericTeamId().GetId(), (int32)ARTeam::Enemy);
	TestEqual(TEXT("player team id"), (int32)Player->GetGenericTeamId().GetId(), (int32)ARTeam::Player);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPlayerDeathTest, "ActionRoguelike.Combat.PlayerDeathKeepsControllerAndBlocksMovement", AR_TEST_FLAGS)
bool FARPlayerDeathTest::RunTest(const FString& Parameters)
{
	FARCombatFixture F;
	if (!F.Init(*this)) { return false; }

	AARPlayerCharacter* Player = F.Spawn<AARPlayerCharacter>();
	APlayerController* PC = F.Spawn<APlayerController>();
	if (!TestNotNull(TEXT("player"), Player) || !TestNotNull(TEXT("player controller"), PC)) { return false; }
	PC->Possess(Player);

	UARAbilitySystemComponent* PlayerASC = Player->FindComponentByClass<UARAbilitySystemComponent>();
	if (!TestNotNull(TEXT("player ASC"), PlayerASC)) { return false; }

	int32 DiedCount = 0;
	const FDelegateHandle Handle = Player->OnDied.AddLambda([&](AARCharacterBase*) { ++DiedCount; });

	FGameplayEffectSpecHandle Spec = PlayerASC->MakeOutgoingSpec(UARGE_Damage::StaticClass(), 1.f, PlayerASC->MakeEffectContext());
	Spec.Data->SetSetByCallerMagnitude(TAG_Data_Damage.GetTag(), -1000.f);
	PlayerASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());

	TestTrue(TEXT("player is dead"), Player->IsDead());
	TestEqual(TEXT("died broadcast once"), DiedCount, 1);
	TestTrue(TEXT("State.Dead tag is set"), PlayerASC->HasMatchingGameplayTag(TAG_State_Dead.GetTag()));
	TestTrue(TEXT("a dead player keeps its controller (the camera stays)"), Player->GetController() == PC);
	TestTrue(TEXT("movement is disabled"), Player->GetCharacterMovement()->MovementMode == MOVE_None);
	TestTrue(TEXT("collision is off"), Player->GetCapsuleComponent()->GetCollisionEnabled() == ECollisionEnabled::NoCollision);

	Player->OnDied.Remove(Handle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAREnemyTurnsInPlaceTest, "ActionRoguelike.Combat.EnemyCanTurnWhileStanding", AR_TEST_FLAGS)
bool FAREnemyTurnsInPlaceTest::RunTest(const FString& Parameters)
{
	FARCombatFixture F;
	if (!F.Init(*this)) { return false; }

	// The attack branch waits on BTTask_RotateToFaceBBEntry, which only ends if a standing pawn follows the controller.
	const UCharacterMovementComponent* Movement = F.Enemy->GetCharacterMovement();
	TestTrue(TEXT("pawn follows the controller's desired rotation"), Movement->bUseControllerDesiredRotation);
	TestFalse(TEXT("orient-to-movement would not turn a standing pawn"), Movement->bOrientRotationToMovement);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAREnemyRemembersTargetTest, "ActionRoguelike.Combat.EnemyRemembersTargetAfterLosingSight", AR_TEST_FLAGS)
bool FAREnemyRemembersTargetTest::RunTest(const FString& Parameters)
{
	FARCombatFixture F;
	if (!F.Init(*this)) { return false; }

	AAREnemyAIController* Controller = Cast<AAREnemyAIController>(F.Enemy->GetController());
	if (!TestNotNull(TEXT("enemy AI controller"), Controller)) { return false; }

	const UAISenseConfig* Sight = Controller->GetPerceptionComponent()->GetSenseConfig(UAISense::GetSenseID<UAISense_Sight>());
	if (!TestNotNull(TEXT("sight config"), Sight)) { return false; }
	TestEqual(TEXT("sight stimuli age out after ARAI::TargetMemorySeconds"), Sight->GetMaxAge(), ARAI::TargetMemorySeconds);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARDeadEnemyDetachesControllerTest, "ActionRoguelike.Combat.DeadEnemyLosesItsController", AR_TEST_FLAGS)
bool FARDeadEnemyDetachesControllerTest::RunTest(const FString& Parameters)
{
	FARCombatFixture F;
	if (!F.Init(*this)) { return false; }

	TestNotNull(TEXT("enemy has an AI controller before death"), F.Enemy->GetController());
	F.ApplyDamage(-1000.f);
	TestNull(TEXT("a dead enemy loses its controller, which stops its behavior tree"), F.Enemy->GetController());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
