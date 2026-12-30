// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AbilitySystemComponent.h"
#include "AIController.h"
#include "AI/ARAIAssetLibrary.h"
#include "AI/AREnemyAIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "Character/AREnemyCharacter.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GAS/ARAttributeSet.h"
#include "GAS/ARGA_StunGun.h"
#include "GAS/ARGE_Damage.h"
#include "GAS/ARGameplayTags.h"
#include "Throw/ARThrowable.h"
#include "UI/ARCrosshairWidget.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** A player at the origin looking along +X and an enemy with the project blackboard in front of it, on a floor. Yaw 0: its back to the player. */
	struct FARStunGunFixture
	{
		FTestWorldWrapper WorldWrapper;
		AARPlayerCharacter* Player = nullptr;
		AAIController* View = nullptr;
		UARGA_StunGun* Gun = nullptr;
		AAREnemyCharacter* Enemy = nullptr;
		AAREnemyAIController* Brain = nullptr;
		UBlackboardComponent* Blackboard = nullptr;

		template <typename T>
		T* Spawn(const FVector& Location)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return WorldWrapper.GetTestWorld()->SpawnActor<T>(Location, FRotator::ZeroRotator, Params);
		}

		AStaticMeshActor* SpawnBlock(const FVector& Location, const FVector& Scale)
		{
			AStaticMeshActor* Block = Spawn<AStaticMeshActor>(Location);
			Block->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			Block->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Block->SetActorScale3D(Scale);
			return Block;
		}

		bool Init(FAutomationTestBase& Test, float EnemyDistance, float EnemyYaw = 0.f)
		{
			if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
			{
				WorldWrapper.ForwardErrorMessages(&Test);
				return false;
			}
			WorldWrapper.GetTestWorld()->CreateAISystem();
			SpawnBlock(FVector(0.f, 0.f, -50.f), FVector(40.f, 40.f, 1.f));
			Player = Spawn<AARPlayerCharacter>(FVector(0.f, 0.f, 97.f));
			View = Spawn<AAIController>(FVector::ZeroVector);
			Enemy = Spawn<AAREnemyCharacter>(FVector(EnemyDistance, 0.f, 97.f));
			Brain = Enemy ? Cast<AAREnemyAIController>(Enemy->GetController()) : nullptr;
			if (!Test.TestNotNull(TEXT("player"), Player) || !Test.TestNotNull(TEXT("enemy AI"), Brain) || !View)
			{
				return false;
			}
			Enemy->SetActorRotation(FRotator(0.f, EnemyYaw, 0.f));
			Brain->SetControlRotation(FRotator(0.f, EnemyYaw, 0.f));
			View->Possess(Player);
			View->bSetControlRotationFromPawnOrientation = false;
			for (const FGameplayAbilitySpec& Spec : Player->GetAbilitySystemComponent()->GetActivatableAbilities())
			{
				Gun = Gun ? Gun : Cast<UARGA_StunGun>(Spec.GetPrimaryInstance());
			}
			Tick(0.2f);
			// After the ticks: they can collect garbage, and nothing holds the data before UseBlackboard.
			UBlackboardData* Data = NewObject<UBlackboardData>(GetTransientPackage());
			UARAIAssetLibrary::SetupEnemyBlackboard(Data);
			return Test.TestNotNull(TEXT("the player has the stun gun"), Gun) && Test.TestTrue(TEXT("blackboard in use"), Brain->UseBlackboard(Data, Blackboard));
		}

		void Tick(float Seconds)
		{
			for (int32 I = FMath::RoundToInt(Seconds / 0.02f); I > 0; --I)
			{
				WorldWrapper.TickTestWorld(0.02f);
			}
		}

		void Shoot()
		{
			Player->ARFire(true);
			Tick(0.3f);
			Player->ARFire(false);
		}

		bool Has(const FGameplayTag& Tag) const { return Player->GetAbilitySystemComponent()->HasMatchingGameplayTag(Tag); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunShotTest, "ActionRoguelike.StunGun.ShotStaggersThenRecharges", AR_TEST_FLAGS)
bool FARStunGunShotTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f, 180.f))
	{
		return false;
	}
	F.Player->ARFire(true);
	TestTrue(TEXT("held: aiming"), F.Player->IsAimingGun());
	F.Tick(0.4f);
	TestFalse(TEXT("held: no shot yet"), F.Enemy->IsStunned() || F.Has(TAG_Cooldown_StunGun.GetTag()));

	F.Player->ARFire(false);
	TestTrue(TEXT("released: the enemy that faces the player is staggered"), F.Enemy->IsStunned() && !F.Enemy->IsKnockedOut());
	TestTrue(TEXT("the gun recharges"), F.Has(TAG_Cooldown_StunGun.GetTag()) && !F.Gun->IsCharged());
	TestEqual(TEXT("no damage"), F.Enemy->GetAttributeSet()->GetHealth(), 100.f);
	TestEqual(TEXT("no energy spent"), F.Player->GetAttributeSet()->GetEnergy(), 100.f);
	F.Tick(0.6f);
	TestFalse(TEXT("the aim ends after the shot"), F.Player->IsAimingGun());
	F.Tick(0.6f);
	TestFalse(TEXT("the stagger ends after a second"), F.Enemy->IsStunned());

	F.Player->ARFire(true);
	TestTrue(TEXT("can aim while it recharges"), F.Player->IsAimingGun());
	F.Tick(0.4f);
	F.Player->ARFire(false);
	TestFalse(TEXT("but does not shoot"), F.Enemy->IsStunned());
	TestFalse(TEXT("and the aim is over at once"), F.Player->IsAimingGun());

	F.Tick(2.f);
	TestFalse(TEXT("3.6 s after the shot: not charged"), F.Gun->IsCharged());
	F.Tick(0.6f);
	TestTrue(TEXT("4.2 s after the shot: charged"), F.Gun->IsCharged());
	F.Shoot();
	TestTrue(TEXT("and staggers again"), F.Enemy->IsStunned());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunKnockOutTest, "ActionRoguelike.StunGun.ShotFromBehindKnocksOutForTenSeconds", AR_TEST_FLAGS)
bool FARStunGunKnockOutTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f))
	{
		return false;
	}
	const FVector ShotFrom = F.Player->GetActorLocation();
	const auto SearchesNear = [&F](const FVector& Place)
	{
		return F.Blackboard->IsVectorValueSet(ARBlackboard::LastKnownLocation) && FVector::Dist2D(F.Blackboard->GetValueAsVector(ARBlackboard::LastKnownLocation), Place) < 5.f;
	};
	F.Shoot();
	TestTrue(TEXT("shot in the back: knocked out"), F.Enemy->IsKnockedOut() && F.Enemy->IsStunned());
	TestEqual(TEXT("no damage"), F.Enemy->GetAttributeSet()->GetHealth(), 100.f);
	F.Tick(0.5f);
	TestTrue(TEXT("it will search where the shot came from"), SearchesNear(ShotFrom));

	// The player walks around in front of the body, makes noise, hits it and shoots it again.
	F.Player->SetActorLocation(FVector(800.f, 0.f, 97.f));
	F.View->SetControlRotation(FRotator(0.f, 180.f, 0.f));
	F.Brain->HandleSight(F.Player, true, F.Player->GetActorLocation());
	F.Brain->HandleHeardNoise(FVector(0.f, 700.f, 0.f), 1500.f);
	F.Tick(4.f);
	TestNull(TEXT("does not notice the player in front of it"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor));
	TestTrue(TEXT("nor the noise"), SearchesNear(ShotFrom));
	TestFalse(TEXT("no alert marker over the body"), F.Enemy->IsAlertMarkerShown());
	const FVector LiesAt = F.Enemy->GetActorLocation();
	F.Enemy->Stagger(FVector(600.f, 0.f, 200.f), 0.2f);
	F.Shoot();
	TestFalse(TEXT("the second shot was fired (control case)"), F.Gun->IsCharged());
	F.Tick(0.5f);
	TestTrue(TEXT("a stagger does not shorten the knockout"), F.Enemy->IsKnockedOut());
	TestTrue(TEXT("nor push the body"), FVector::Dist(LiesAt, F.Enemy->GetActorLocation()) < 1.f);
	F.Tick(4.f);
	TestTrue(TEXT("9.3 s after the shot: still out"), F.Enemy->IsKnockedOut());
	F.Tick(1.f);
	TestFalse(TEXT("10.3 s after it: awake, the second shot did not prolong it"), F.Enemy->IsKnockedOut() || F.Enemy->IsStunned());
	TestTrue(TEXT("and it sees the player in front of it at once"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor) == F.Player);

	// Hunting: a shot in the back only staggers.
	F.Tick(4.f);
	F.Player->SetActorLocation(FVector(0.f, 0.f, 97.f));
	F.View->SetControlRotation(FRotator::ZeroRotator);
	F.Enemy->SetActorLocationAndRotation(FVector(500.f, 0.f, 97.f), FRotator::ZeroRotator);
	F.Player->ARFire(true);
	F.Tick(0.3f);
	F.Blackboard->SetValueAsObject(ARBlackboard::TargetActor, F.Player);
	F.Brain->UpdateAlert(0.f);
	F.Player->ARFire(false);
	TestTrue(TEXT("a hunting enemy shot in the back staggers"), F.Enemy->IsStunned() && !F.Enemy->IsKnockedOut());

	// The hunt has just ended: the alert state still says hunting until its next update.
	F.Tick(5.f);
	F.Enemy->SetActorLocationAndRotation(FVector(500.f, 0.f, 97.f), FRotator::ZeroRotator);
	F.Player->ARFire(true);
	F.Tick(0.3f);
	F.Blackboard->SetValueAsObject(ARBlackboard::TargetActor, F.Player);
	F.Brain->UpdateAlert(0.f);
	F.Blackboard->ClearValue(ARBlackboard::TargetActor);
	F.Player->ARFire(false);
	TestTrue(TEXT("shot in the back right after it lost the player: knocked out"), F.Enemy->IsKnockedOut());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunLyingDeathTest, "ActionRoguelike.StunGun.DeathWhileKnockedOutStaysDown", AR_TEST_FLAGS)
bool FARStunGunLyingDeathTest::RunTest(const FString& Parameters)
{
	for (const bool bKnockedOut : {false, true})
	{
		FARStunGunFixture F;
		if (!F.Init(*this, 500.f))
		{
			return false;
		}
		USkeletalMeshComponent* Body = F.Enemy->GetMesh();
		Body->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple")));
		// Set in the Blueprint only; a body without a death clip falls at once either way.
		CastFieldChecked<FObjectProperty>(AARCharacterBase::StaticClass()->FindPropertyByName(TEXT("DeathMontage")))
			->SetObjectPropertyValue_InContainer(F.Enemy, NewObject<UAnimMontage>());
		if (bKnockedOut)
		{
			F.Enemy->KnockOut(10.f);
		}
		F.Tick(3.f);
		UAbilitySystemComponent* ASC = F.Enemy->GetAbilitySystemComponent();
		const FGameplayEffectSpecHandle Kill = ASC->MakeOutgoingSpec(UARGE_Damage::StaticClass(), 1.f, ASC->MakeEffectContext());
		Kill.Data->SetSetByCallerMagnitude(TAG_Data_Damage.GetTag(), -1000.f);
		ASC->ApplyGameplayEffectSpecToSelf(*Kill.Data.Get());
		TestTrue(TEXT("dead"), F.Enemy->IsDead());
		TestEqual(bKnockedOut ? TEXT("knocked out: physics takes over at once") : TEXT("standing: the death clip starts first (control case)"),
			Body->IsSimulatingPhysics(), bKnockedOut);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunLyingBodyTest, "ActionRoguelike.StunGun.LyingBodyDoesNotBlock", AR_TEST_FLAGS)
bool FARStunGunLyingBodyTest::RunTest(const FString& Parameters)
{
	// Floors are of either type in the maps; props have the second.
	for (const auto& [FloorType, bInAir] : {MakeTuple(ECC_WorldStatic, false), MakeTuple(ECC_WorldDynamic, false), MakeTuple(ECC_WorldDynamic, true)})
	{
		FARStunGunFixture F;
		if (!F.Init(*this, 500.f))
		{
			return false;
		}
		USkeletalMeshComponent* Body = F.Enemy->GetMesh();
		Body->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple")));
		UPrimitiveComponent* Floor = F.Enemy->GetMovementBase();
		if (!TestNotNull(TEXT("the enemy stands on the floor"), Floor))
		{
			return false;
		}
		Floor->SetCollisionObjectType(FloorType);

		const auto WalksPast = [&F]()
		{
			const FVector Feet = F.Enemy->GetActorLocation();
			FHitResult Hit;
			F.Player->SetActorLocation(Feet - FVector(200.f, 0.f, 0.f));
			F.Player->SetActorLocation(Feet + FVector(200.f, 0.f, 0.f), true, &Hit);
			return !Hit.bBlockingHit;
		};
		const auto PropHits = [&F]()
		{
			const FVector At = F.Enemy->GetActorLocation();
			const FCollisionQueryParams Params(NAME_None, false, F.Player);
			FHitResult Hit;
			F.WorldWrapper.GetTestWorld()->SweepSingleByChannel(Hit, At - FVector(0.f, 200.f, 0.f), At + FVector(0.f, 200.f, 0.f), FQuat::Identity,
				ECC_WorldDynamic, FCollisionShape::MakeSphere(5.f), Params);
			return Hit.GetComponent();
		};

		const FVector Stood = F.Enemy->GetActorLocation();
		TestFalse(TEXT("standing: blocks the player (control case)"), WalksPast());
		TestTrue(TEXT("standing: a prop hits the capsule (control case)"), PropHits() == F.Enemy->GetRootComponent());

		if (bInAir)
		{
			F.Enemy->LaunchCharacter(FVector(0.f, 0.f, 300.f), true, true);
			F.Tick(0.1f);
			TestTrue(TEXT("in the air when it is knocked out"), F.Enemy->GetCharacterMovement()->IsFalling());
		}
		F.Enemy->KnockOut(5.f);
		F.Tick(3.f);
		TestTrue(TEXT("lying: the player walks past"), WalksPast());
		TestTrue(TEXT("lying: a prop hits the body"), PropHits() == Body);
		// A walking capsule floats up to 2.4 cm over the floor; one that just landed touches it.
		TestTrue(TEXT("lying: does not sink through the floor"), F.Enemy->GetActorLocation().Equals(Stood, 2.4f));

		F.Player->SetActorLocation(Stood + FVector(20.f, 0.f, 0.f));
		F.Tick(2.5f);
		TestTrue(TEXT("awake and on its feet"), !F.Enemy->IsStunned() && F.Enemy->GetCharacterMovement()->IsMovingOnGround());
		TestTrue(TEXT("waking does not push the player who stands on the spot"), FVector::Dist2D(F.Player->GetActorLocation(), Stood) < 21.0);

		F.Player->SetActorLocation(Stood + FVector(300.f, 0.f, 0.f));
		F.Tick(0.3f);
		TestFalse(TEXT("the player has left: the enemy blocks again"), WalksPast());
		TestTrue(TEXT("and props hit the capsule again"), PropHits() == F.Enemy->GetRootComponent());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunFoundTest, "ActionRoguelike.StunGun.AlliesInSightCheckOnTheFallen", AR_TEST_FLAGS)
bool FARStunGunFoundTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f))
	{
		return false;
	}
	// Out of everyone's sight: only the fallen enemy is left to notice.
	F.Player->SetActorLocation(FVector(-1900.f, -1900.f, 97.f));
	const auto AddAlly = [&F](const FVector& Location, float Yaw)
	{
		AAREnemyCharacter* Ally = F.Spawn<AAREnemyCharacter>(Location);
		Ally->SetActorRotation(FRotator(0.f, Yaw, 0.f));
		AAREnemyAIController* AllyBrain = CastChecked<AAREnemyAIController>(Ally->GetController());
		AllyBrain->SetControlRotation(FRotator(0.f, Yaw, 0.f));
		UBlackboardComponent* AllyBlackboard = nullptr;
		AllyBrain->UseBlackboard(F.Blackboard->GetBlackboardAsset(), AllyBlackboard);
		return AllyBrain;
	};
	const auto SpotOf = [](const AAREnemyAIController* Ally)
	{
		const UBlackboardComponent* Keys = Ally->GetBlackboardComponent();
		return Keys->IsVectorValueSet(ARBlackboard::InvestigateLocation) ? Keys->GetValueAsVector(ARBlackboard::InvestigateLocation) : FVector::ZeroVector;
	};
	const FVector Noise(1900.f, 1500.f, 0.f);

	AAREnemyAIController* Seer = AddAlly(FVector(1500.f, 0.f, 97.f), 180.f);
	AAREnemyAIController* Turned = AddAlly(FVector(500.f, 900.f, 97.f), 90.f);
	AAREnemyAIController* Far = AddAlly(FVector(500.f, -1600.f, 97.f), 90.f);
	AAREnemyAIController* BehindCover = AddAlly(FVector(-300.f, 0.f, 97.f), 0.f);
	F.SpawnBlock(FVector(430.f, 0.f, 50.f), FVector(0.2f, 2.f, 1.f));
	AAREnemyAIController* Hunting = AddAlly(FVector(1500.f, 300.f, 97.f), 180.f);
	Hunting->GetBlackboardComponent()->SetValueAsObject(ARBlackboard::TargetActor, F.Player);
	AAREnemyAIController* Searching = AddAlly(FVector(1500.f, -300.f, 97.f), 180.f);
	Searching->GetBlackboardComponent()->SetValueAsVector(ARBlackboard::LastKnownLocation, Noise);
	AAREnemyAIController* Listening = AddAlly(FVector(1500.f, 600.f, 97.f), 180.f);
	Listening->GetBlackboardComponent()->SetValueAsVector(ARBlackboard::InvestigateLocation, Noise);

	F.Tick(0.3f);
	TestTrue(TEXT("everyone on their feet: nothing to check (control case)"), SpotOf(Seer).IsZero());

	F.Enemy->KnockOut(5.f);
	F.Tick(0.3f);
	TestTrue(TEXT("an ally in sight goes to the fallen"), FVector::Dist2D(SpotOf(Seer), F.Enemy->GetActorLocation()) < 1.0);
	TestTrue(TEXT("and shows a question mark"), Seer->GetAlertState() == ARAlert::EState::Suspicious && Cast<AAREnemyCharacter>(Seer->GetPawn())->IsAlertMarkerShown());
	TestTrue(TEXT("one that looks away does not"), SpotOf(Turned).IsZero());
	TestTrue(TEXT("nor one 16 m away"), SpotOf(Far).IsZero());
	TestTrue(TEXT("nor one behind 1 m cover"), SpotOf(BehindCover).IsZero());
	TestTrue(TEXT("nor one that hunts"), SpotOf(Hunting).IsZero());
	TestTrue(TEXT("nor one that searches"), SpotOf(Searching).IsZero());
	TestTrue(TEXT("one on its way to a noise keeps going there"), SpotOf(Listening).Equals(Noise));

	Seer->GetBlackboardComponent()->ClearValue(ARBlackboard::InvestigateLocation);
	Listening->GetBlackboardComponent()->ClearValue(ARBlackboard::InvestigateLocation);
	F.Tick(0.3f);
	TestTrue(TEXT("it has looked: it does not come again"), SpotOf(Seer).IsZero());
	TestFalse(TEXT("the noise was checked: now the fallen is noticed"), SpotOf(Listening).IsZero());

	F.Tick(5.f);
	TestFalse(TEXT("awake"), F.Enemy->IsKnockedOut());
	F.Enemy->KnockOut(5.f);
	F.Tick(0.3f);
	TestFalse(TEXT("knocked out again: the ally comes again"), SpotOf(Seer).IsZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunTraceTest, "ActionRoguelike.StunGun.WallsRangeAndTeamStopTheShot", AR_TEST_FLAGS)
bool FARStunGunTraceTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f))
	{
		return false;
	}
	FHitResult Hit;
	TestTrue(TEXT("an enemy 5 m ahead is hit (control case)"), F.Gun->TraceShot(Hit) == F.Enemy);

	AStaticMeshActor* Wall = F.SpawnBlock(FVector(250.f, 0.f, 150.f), FVector(0.2f, 3.f, 3.f));
	TestTrue(TEXT("a wall stops the shot"), !F.Gun->TraceShot(Hit) && Hit.GetActor() == Wall);
	Wall->Destroy();

	F.View->SetControlRotation(FRotator(0.f, 20.f, 0.f));
	TestNull(TEXT("looking 20 degrees past the enemy misses"), F.Gun->TraceShot(Hit));
	F.View->SetControlRotation(FRotator::ZeroRotator);

	F.Enemy->SetActorLocation(FVector(1000.f, 0.f, 97.f));
	TestNull(TEXT("an enemy 10 m ahead is out of range"), F.Gun->TraceShot(Hit));
	TestTrue(TEXT("a miss ends at the range"), !Hit.bBlockingHit && FMath::IsNearlyEqual(FVector::Dist(Hit.TraceStart, Hit.TraceEnd), 800.0, 1.0));
	F.Enemy->SetActorLocation(FVector(800.f, 0.f, 97.f));
	TestTrue(TEXT("8 m ahead is in range"), F.Gun->TraceShot(Hit) == F.Enemy);

	AARPlayerCharacter* Friend = F.Spawn<AARPlayerCharacter>(FVector(400.f, 0.f, 97.f));
	TestTrue(TEXT("a teammate stops the shot and is no target"), !F.Gun->TraceShot(Hit) && Hit.GetActor() == Friend);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunReticleTest, "ActionRoguelike.StunGun.ReticleShowsWhatAShotWouldDo", AR_TEST_FLAGS)
bool FARStunGunReticleTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f))
	{
		return false;
	}
	TestTrue(TEXT("not aiming: hidden"), F.Player->GetReticle() == EARReticle::Hidden);
	F.Player->ARFire(true);
	F.Tick(0.3f);
	TestTrue(TEXT("an enemy's back: knockout"), F.Player->GetReticle() == EARReticle::KnockOut);

	F.Enemy->SetActorRotation(FRotator(0.f, 180.f, 0.f));
	TestTrue(TEXT("its face: normal"), F.Player->GetReticle() == EARReticle::Normal);
	F.Enemy->SetActorRotation(FRotator::ZeroRotator);

	F.Blackboard->SetValueAsObject(ARBlackboard::TargetActor, F.Player);
	TestTrue(TEXT("the back of a hunting enemy: normal"), F.Player->GetReticle() == EARReticle::Normal);
	F.Blackboard->ClearValue(ARBlackboard::TargetActor);

	AStaticMeshActor* Wall = F.SpawnBlock(FVector(250.f, 0.f, 150.f), FVector(0.2f, 3.f, 3.f));
	TestTrue(TEXT("a wall between: no target"), F.Player->GetReticle() == EARReticle::NoTarget);
	Wall->Destroy();

	F.Enemy->SetActorLocation(FVector(1000.f, 0.f, 97.f));
	TestTrue(TEXT("out of range: no target"), F.Player->GetReticle() == EARReticle::NoTarget);
	F.Enemy->SetActorLocation(FVector(500.f, 0.f, 97.f));

	TestTrue(TEXT("knockout again before the shot"), F.Player->GetReticle() == EARReticle::KnockOut);
	F.Player->ARFire(false);
	TestTrue(TEXT("the shot does what the reticle showed"), F.Enemy->IsKnockedOut());
	TestTrue(TEXT("after the shot: recharging"), F.Player->GetReticle() == EARReticle::Recharging);

	F.Tick(4.2f);
	F.Player->ARFire(true);
	F.Tick(0.1f);
	TestTrue(TEXT("recharged: an enemy that is already out is no target"), F.Enemy->IsKnockedOut() && F.Player->GetReticle() == EARReticle::NoTarget);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunTapTest, "ActionRoguelike.StunGun.TapAimsFirstAndCancelDoesNotShoot", AR_TEST_FLAGS)
bool FARStunGunTapTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f))
	{
		return false;
	}
	// ARPistol mid-aim, a stagger mid-aim and a stagger between a tap and its shot.
	F.Player->ARFire(true);
	F.Player->CallFunctionByNameWithArguments(TEXT("ARPistol"), *GLog, nullptr, true);
	TestFalse(TEXT("ARPistol ends the aim"), F.Player->IsAimingGun());
	F.Player->ARFire(false);
	F.Tick(0.4f);
	F.Player->ARFire(true);
	F.Player->Stagger(FVector::ZeroVector, 0.2f);
	TestFalse(TEXT("so does a stagger"), F.Player->IsAimingGun());
	F.Player->ARFire(true);
	TestFalse(TEXT("no aiming while staggered"), F.Player->IsAimingGun());
	F.Tick(0.4f);
	F.Player->ARFire(true);
	F.Player->ARFire(false);
	F.Player->Stagger(FVector::ZeroVector, 0.2f);
	F.Tick(0.5f);
	TestTrue(TEXT("none of them shot"), F.Gun->IsCharged() && !F.Enemy->IsStunned());

	F.Player->ARFire(true);
	F.Player->ARFire(false);
	F.Tick(0.1f);
	TestTrue(TEXT("a tap aims first"), F.Player->IsAimingGun() && F.Gun->IsCharged());
	F.Tick(0.2f);
	TestTrue(TEXT("then shoots"), !F.Gun->IsCharged() && F.Enemy->IsStunned());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunViewTest, "ActionRoguelike.StunGun.AimMovesCameraAndStopsSprint", AR_TEST_FLAGS)
bool FARStunGunViewTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f))
	{
		return false;
	}
	const USpringArmComponent* Boom = F.Player->FindComponentByClass<USpringArmComponent>();
	const float FollowLength = Boom->TargetArmLength;
	F.Player->ARSprint(true);
	TestTrue(TEXT("sprints before the aim (control case)"), F.Player->IsSprinting());
	F.Player->ARFire(true);
	F.Tick(1.f);
	TestFalse(TEXT("no sprint while aiming"), F.Player->IsSprinting());
	TestTrue(TEXT("the camera comes closer"), Boom->TargetArmLength < FollowLength - 100.f);
	TestTrue(TEXT("the body faces the camera"), F.Player->GetCharacterMovement()->bUseControllerDesiredRotation);
	F.Player->ARFire(false);
	F.Tick(1.5f);
	TestTrue(TEXT("after the shot the camera is back"), FMath::IsNearlyEqual(Boom->TargetArmLength, FollowLength, 1.f));
	TestTrue(TEXT("and the held sprint counts again"), F.Player->IsSprinting());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunInputTest, "ActionRoguelike.StunGun.PressAfterShotAimsAgainAndThrowEndsAim", AR_TEST_FLAGS)
bool FARStunGunInputTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f))
	{
		return false;
	}
	F.Player->ARFire(true);
	F.Tick(0.4f);
	F.Player->ARFire(false);
	F.Tick(0.1f);
	F.Player->ARFire(true);
	F.Tick(1.f);
	TestTrue(TEXT("pressed right after a shot and held: still aiming a second later"), F.Player->IsAimingGun());

	AARThrowable* Bottle = F.Spawn<AARThrowable>(FVector(100.f, 0.f, 20.f));
	F.Tick(0.1f);
	F.Player->ARThrowAt(500.f, 300.f, 100.f);
	TestTrue(TEXT("the throw started (control case)"), Bottle && F.Has(TAG_State_Throwing.GetTag()));
	TestFalse(TEXT("a throw ends the aim"), F.Player->IsAimingGun());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunPistolStanceTest, "ActionRoguelike.StunGun.PistolStance", AR_TEST_FLAGS)
bool FARStunGunPistolStanceTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f))
	{
		return false;
	}
	const UStaticMeshComponent* Pistol = nullptr;
	for (const UActorComponent* Component : F.Player->GetComponents())
	{
		Pistol = Component->GetFName() == TEXT("PistolMesh") ? Cast<UStaticMeshComponent>(Component) : Pistol;
	}
	const FBoolProperty* Enabled = FindFProperty<FBoolProperty>(AARPlayerCharacter::StaticClass(), TEXT("bPistolStance"));
	if (!TestNotNull(TEXT("pistol"), Pistol) || !TestTrue(TEXT("switch"), Enabled != nullptr))
	{
		return false;
	}
	F.Player->ARFire(true);
	F.Tick(0.1f);
	TestTrue(TEXT("off by default: the aim keeps the normal motion"), F.Player->IsAimingGun() && !F.Player->IsInPistolStance() && Pistol->bHiddenInGame);

	Enabled->SetPropertyValue_InContainer(F.Player, true);
	F.Tick(0.1f);
	TestTrue(TEXT("aiming on foot takes the stance and shows the pistol"), F.Player->IsInPistolStance() && !Pistol->bHiddenInGame);
	TestTrue(TEXT("at the walk clips' speed"), F.Player->GetCharacterMovement()->GetMaxSpeed() <= 300.f);
	F.Player->Crouch();
	F.Tick(0.1f);
	TestTrue(TEXT("crouching leaves it, still aiming"), F.Player->IsAimingGun() && !F.Player->IsInPistolStance() && Pistol->bHiddenInGame);
	F.Player->UnCrouch();
	F.Tick(0.1f);
	TestTrue(TEXT("standing up takes it again"), F.Player->IsInPistolStance());
	F.Player->LaunchCharacter(FVector(0.f, 0.f, 400.f), true, true);
	F.Tick(0.1f);
	TestFalse(TEXT("not in the air"), F.Player->IsInPistolStance());
	F.Tick(1.2f);
	TestTrue(TEXT("back after the landing"), F.Player->IsInPistolStance());
	F.Player->ARFire(false);
	TestTrue(TEXT("kept through the shot"), F.Player->IsInPistolStance());
	F.Tick(0.6f);
	TestTrue(TEXT("over with the aim"), !F.Player->IsInPistolStance() && Pistol->bHiddenInGame);
	TestTrue(TEXT("at the normal speed again"), F.Player->GetCharacterMovement()->GetMaxSpeed() > 300.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
