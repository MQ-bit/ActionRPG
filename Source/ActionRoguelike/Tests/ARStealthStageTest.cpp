// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "Character/AREnemyCharacter.h"
#include "Core/ARPatrol.h"
#include "Engine/World.h"
#include "UI/ARStageClearWidget.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPatrolNextIndexTest, "ActionRoguelike.Patrol.NextIndex", AR_TEST_FLAGS)
bool FARPatrolNextIndexTest::RunTest(const FString& Parameters)
{
	const TArray<FVector> Points = { FVector(0.f, 0.f, 0.f), FVector(1000.f, 0.f, 0.f), FVector(1000.f, 1000.f, 0.f) };
	TestEqual(TEXT("no points: none"), ARPatrol::NextIndex({}, INDEX_NONE, FVector::ZeroVector), INDEX_NONE);
	TestEqual(TEXT("first call: the nearest point"), ARPatrol::NextIndex(Points, INDEX_NONE, FVector(900.f, 100.f, 0.f)), 1);
	TestEqual(TEXT("arrived at 1: on to 2"), ARPatrol::NextIndex(Points, 1, FVector(1000.f, 100.f, 50.f)), 2);
	TestEqual(TEXT("arrived at the last: loops to 0"), ARPatrol::NextIndex(Points, 2, FVector(1000.f, 1000.f, 0.f)), 0);
	TestEqual(TEXT("back from a chase far from 2: the nearest instead"), ARPatrol::NextIndex(Points, 2, FVector(100.f, 50.f, 0.f)), 0);
	TestEqual(TEXT("a guard with one post stays on it"), ARPatrol::NextIndex({ FVector(5.f, 5.f, 0.f) }, 0, FVector::ZeroVector), 0);

	TestTrue(TEXT("faces the following point"), ARPatrol::LookAt(Points, 2, FVector::ForwardVector).Equals(Points[0]));
	TestTrue(TEXT("a guard faces its placed direction"),
		ARPatrol::LookAt({ FVector(5.f, 5.f, 0.f) }, 0, FVector(0.f, 1.f, 0.f)).Equals(FVector(5.f, 10005.f, 0.f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARStageResultTextTest, "ActionRoguelike.Stage.ResultText", AR_TEST_FLAGS)
bool FARStageResultTextTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("m:ss and the spotted count"), UARStageClearWidget::FormatResult(83.7f, 2), FString(TEXT("ESCAPED\nTime 1:23    Spotted 2")));
	TestEqual(TEXT("under a minute"), UARStageClearWidget::FormatResult(9.f, 0), FString(TEXT("ESCAPED\nTime 0:09    Spotted 0")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPatrolEnemyTest, "ActionRoguelike.Patrol.EnemyWalksItsPoints", AR_TEST_FLAGS)
bool FARPatrolEnemyTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!Wrapper.CreateTestWorld(EWorldType::Game) || !Wrapper.BeginPlayInTestWorld())
	{
		AddError(TEXT("could not create the test world"));
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAREnemyCharacter* Enemy = World->SpawnActor<AAREnemyCharacter>(FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator, Params);

	FVector Point;
	FVector Face;
	TestFalse(TEXT("no points: no patrol (stands still)"), Enemy->AdvancePatrol(Point, Face));

	Enemy->SetPatrolWorldPoints({ FVector(0.f, 0.f, 100.f), FVector(800.f, 0.f, 100.f) });
	TestTrue(TEXT("starts at the nearest point"), Enemy->AdvancePatrol(Point, Face) && Point.Equals(FVector(0.f, 0.f, 100.f)));
	TestTrue(TEXT("faces the next leg"), Face.Equals(FVector(800.f, 0.f, 100.f)));
	TestTrue(TEXT("standing on it: walks to the other"), Enemy->AdvancePatrol(Point, Face) && Point.Equals(FVector(800.f, 0.f, 100.f)));
	Enemy->SetActorLocation(FVector(790.f, 20.f, 100.f));
	TestTrue(TEXT("arrived: back to the first"), Enemy->AdvancePatrol(Point, Face) && Point.Equals(FVector(0.f, 0.f, 100.f)));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
