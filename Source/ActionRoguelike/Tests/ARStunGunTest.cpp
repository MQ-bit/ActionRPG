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
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GAS/ARAttributeSet.h"
#include "GAS/ARGA_StunGun.h"
#include "GAS/ARGameplayTags.h"
#include "Throw/ARThrowable.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** A player at the origin looking along +X and an enemy with the project blackboard in front of it, on a floor. */
	struct FARStunGunFixture
	{
		FTestWorldWrapper WorldWrapper;
		AARPlayerCharacter* Player = nullptr;
		AAIController* View = nullptr;
		UARGA_StunGun* Gun = nullptr;
		AAREnemyCharacter* Enemy = nullptr;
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

		bool Init(FAutomationTestBase& Test, float EnemyDistance)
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
			AAREnemyAIController* Brain = Enemy ? Cast<AAREnemyAIController>(Enemy->GetController()) : nullptr;
			if (!Test.TestNotNull(TEXT("player"), Player) || !Test.TestNotNull(TEXT("enemy AI"), Brain) || !View)
			{
				return false;
			}
			View->Possess(Player);
			View->bSetControlRotationFromPawnOrientation = false;
			for (const FGameplayAbilitySpec& Spec : Player->GetAbilitySystemComponent()->GetActivatableAbilities())
			{
				Gun = Gun ? Gun : Cast<UARGA_StunGun>(Spec.GetPrimaryInstance());
			}
			UBlackboardData* Data = NewObject<UBlackboardData>(GetTransientPackage());
			UARAIAssetLibrary::SetupEnemyBlackboard(Data);
			Tick(0.2f);
			return Test.TestNotNull(TEXT("the player has the stun gun"), Gun) && Test.TestTrue(TEXT("blackboard in use"), Brain->UseBlackboard(Data, Blackboard));
		}

		void Tick(float Seconds)
		{
			for (int32 I = FMath::RoundToInt(Seconds / 0.02f); I > 0; --I)
			{
				WorldWrapper.TickTestWorld(0.02f);
			}
		}

		bool Has(const FGameplayTag& Tag) const { return Player->GetAbilitySystemComponent()->HasMatchingGameplayTag(Tag); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunShotTest, "ActionRoguelike.StunGun.ShotStaggersThenRecharges", AR_TEST_FLAGS)
bool FARStunGunShotTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f))
	{
		return false;
	}
	F.Player->ARFire(true);
	TestTrue(TEXT("held: aiming"), F.Player->IsAimingGun());
	F.Tick(0.4f);
	TestFalse(TEXT("held: no shot yet"), F.Enemy->IsStunned() || F.Has(TAG_Cooldown_StunGun.GetTag()));

	F.Player->ARFire(false);
	TestTrue(TEXT("released: the enemy is staggered"), F.Enemy->IsStunned());
	TestTrue(TEXT("the gun recharges"), F.Has(TAG_Cooldown_StunGun.GetTag()) && !F.Gun->IsCharged());
	TestEqual(TEXT("no damage"), F.Enemy->GetAttributeSet()->GetHealth(), 100.f);
	TestEqual(TEXT("no energy spent"), F.Player->GetAttributeSet()->GetEnergy(), 100.f);
	F.Tick(0.6f);
	TestFalse(TEXT("the aim ends after the shot"), F.Player->IsAimingGun());
	const FVector SearchesAt = F.Blackboard->GetValueAsVector(ARBlackboard::LastKnownLocation);
	TestTrue(FString::Printf(TEXT("the enemy searches where the shot came from (%s)"), *SearchesAt.ToCompactString()),
		F.Blackboard->IsVectorValueSet(ARBlackboard::LastKnownLocation) && FVector::Dist2D(SearchesAt, F.Player->GetActorLocation()) < 5.f);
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
	F.Player->ARFire(true);
	F.Tick(0.4f);
	F.Player->ARFire(false);
	TestTrue(TEXT("and staggers again"), F.Enemy->IsStunned());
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
	F.Enemy->SetActorLocation(FVector(800.f, 0.f, 97.f));
	TestTrue(TEXT("8 m ahead is in range"), F.Gun->TraceShot(Hit) == F.Enemy);

	AARPlayerCharacter* Friend = F.Spawn<AARPlayerCharacter>(FVector(400.f, 0.f, 97.f));
	TestTrue(TEXT("a teammate stops the shot and is no target"), !F.Gun->TraceShot(Hit) && Hit.GetActor() == Friend);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStunGunTapTest, "ActionRoguelike.StunGun.TapRaisesFirstAndCancelDoesNotShoot", AR_TEST_FLAGS)
bool FARStunGunTapTest::RunTest(const FString& Parameters)
{
	FARStunGunFixture F;
	if (!F.Init(*this, 500.f))
	{
		return false;
	}
	// Putting the pistol away mid-aim, a stagger mid-aim and a stagger between a tap and its shot.
	F.Player->ARFire(true);
	F.Player->CallFunctionByNameWithArguments(TEXT("ARPistol"), *GLog, nullptr, true);
	TestFalse(TEXT("putting the pistol away ends the aim"), F.Player->IsAimingGun());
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
	TestTrue(TEXT("a tap raises the gun first"), F.Player->IsAimingGun() && F.Gun->IsCharged());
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

#endif // WITH_DEV_AUTOMATION_TESTS
