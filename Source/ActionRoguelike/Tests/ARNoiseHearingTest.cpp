// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AI/AREnemyAIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Vector.h"
#include "Character/AREnemyCharacter.h"
#include "Character/ARPlayerCharacter.h"
#include "Engine/World.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISenseConfig_Hearing.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	template <typename T>
	T* SpawnAt(UWorld* World, const FVector& Location)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return World->SpawnActor<T>(Location, FRotator::ZeroRotator, Params);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARNoiseHearingConfigTest, "ActionRoguelike.Noise.EnemyHearsWithinHearingRange", AR_TEST_FLAGS)
bool FARNoiseHearingConfigTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}

	AAREnemyCharacter* Enemy = SpawnAt<AAREnemyCharacter>(WorldWrapper.GetTestWorld(), FVector::ZeroVector);
	AAREnemyAIController* Controller = Enemy ? Cast<AAREnemyAIController>(Enemy->GetController()) : nullptr;
	if (!TestNotNull(TEXT("enemy AI controller"), Controller))
	{
		return false;
	}

	// By class: the test world has no AI system, so sense IDs are not registered and a lookup by ID matches the first config.
	const UAISenseConfig_Hearing* Hearing = nullptr;
	for (auto It = Controller->GetPerceptionComponent()->GetSensesConfigIterator(); It && !Hearing; ++It)
	{
		Hearing = Cast<UAISenseConfig_Hearing>(*It);
	}
	if (!TestNotNull(TEXT("hearing sense configured"), Hearing))
	{
		return false;
	}
	TestEqual(TEXT("hearing range is the noise radius cap"), Hearing->HearingRange, ARNoise::HearingRangeCm);
	TestTrue(TEXT("hears enemies (the player's team)"), Hearing->DetectionByAffiliation.bDetectEnemies);
	TestFalse(TEXT("ignores friendlies (other enemies)"), Hearing->DetectionByAffiliation.bDetectFriendlies);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARNoiseInvestigateTest, "ActionRoguelike.Noise.EnemyPicksNoiseToInvestigate", AR_TEST_FLAGS)
bool FARNoiseInvestigateTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	// A blackboard needs the AI system, which the test world does not create by itself.
	World->CreateAISystem();

	AAREnemyCharacter* Enemy = SpawnAt<AAREnemyCharacter>(World, FVector::ZeroVector);
	AAREnemyAIController* Controller = Enemy ? Cast<AAREnemyAIController>(Enemy->GetController()) : nullptr;
	if (!TestNotNull(TEXT("enemy AI controller"), Controller))
	{
		return false;
	}

	// The native enemy has no behavior tree: give the controller a blackboard with the two keys the tree asset defines.
	UBlackboardData* Data = NewObject<UBlackboardData>(GetTransientPackage());
	Data->UpdatePersistentKey<UBlackboardKeyType_Object>(ARBlackboard::TargetActor);
	Data->UpdatePersistentKey<UBlackboardKeyType_Vector>(ARBlackboard::InvestigateLocation);
	Data->UpdateKeyIDs();
	UBlackboardComponent* Blackboard = nullptr;
	if (!TestTrue(TEXT("blackboard in use"), Controller->UseBlackboard(Data, Blackboard)) || !TestNotNull(TEXT("blackboard component"), Blackboard))
	{
		return false;
	}

	const FVector EnemyLocation = Enemy->GetActorLocation();
	ARNoise::FARNoiseEvent Noise;
	TestFalse(TEXT("nothing heard yet"), Controller->GetLastHeardNoise(Noise));

	// Score = radius - distance. A: 1200 - 800 = 400.
	const FVector A = EnemyLocation + FVector(800.f, 0.f, 0.f);
	Controller->HandleHeardNoise(A, 1200.f);
	TestTrue(TEXT("A heard"), Controller->GetLastHeardNoise(Noise));
	TestTrue(TEXT("A is the noise to investigate"), Blackboard->GetValueAsVector(ARBlackboard::InvestigateLocation).Equals(A));

	// B: 400 - 300 = 100, weaker than A: A stays while it waits to be investigated.
	const FVector B = EnemyLocation + FVector(0.f, 300.f, 0.f);
	Controller->HandleHeardNoise(B, 400.f);
	TestTrue(TEXT("a weaker noise does not replace a pending one"), Blackboard->GetValueAsVector(ARBlackboard::InvestigateLocation).Equals(A));

	// C: 1500 - 200 = 1300, stronger: it replaces A.
	const FVector C = EnemyLocation + FVector(-200.f, 0.f, 0.f);
	Controller->HandleHeardNoise(C, 1500.f);
	TestTrue(TEXT("a stronger noise replaces the pending one"), Blackboard->GetValueAsVector(ARBlackboard::InvestigateLocation).Equals(C));

	// The tree has looked (key cleared): the weak B now counts.
	Blackboard->ClearValue(ARBlackboard::InvestigateLocation);
	Controller->HandleHeardNoise(B, 400.f);
	TestTrue(TEXT("after the look any noise counts"), Blackboard->GetValueAsVector(ARBlackboard::InvestigateLocation).Equals(B));

	// A seen target: noises are ignored (sight wins).
	Blackboard->ClearValue(ARBlackboard::InvestigateLocation);
	AARPlayerCharacter* Player = SpawnAt<AARPlayerCharacter>(World, EnemyLocation + FVector(500.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("player"), Player))
	{
		return false;
	}
	Blackboard->SetValueAsObject(ARBlackboard::TargetActor, Player);
	Controller->HandleHeardNoise(A, 1200.f);
	TestFalse(TEXT("no noise to investigate while a target is seen"), Blackboard->IsVectorValueSet(ARBlackboard::InvestigateLocation));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
