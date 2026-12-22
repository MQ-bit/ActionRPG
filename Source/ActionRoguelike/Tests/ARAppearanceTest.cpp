// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "Character/AREnemyCharacter.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	template <class TCharacter>
	TCharacter* SpawnWearing(UWorld* World, const TArray<USkeletalMesh*>& Meshes)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		// FollowerMeshes is a Blueprint default; a native test character has to receive it before construction runs.
		Params.CustomPreSpawnInitialization = [&Meshes](AActor* Actor)
		{
			const FArrayProperty* Property = FindFProperty<FArrayProperty>(TCharacter::StaticClass(), TEXT("FollowerMeshes"));
			TArray<TObjectPtr<USkeletalMesh>>* Value = Property->ContainerPtrToValuePtr<TArray<TObjectPtr<USkeletalMesh>>>(Actor);
			for (USkeletalMesh* Mesh : Meshes)
			{
				Value->Add(Mesh);
			}
		};
		return World->SpawnActor<TCharacter>(FVector(0.f, 0.f, 96.f), FRotator::ZeroRotator, Params);
	}

	TArray<USkeletalMeshComponent*> FollowersOf(const AARCharacterBase* Character)
	{
		TArray<USkeletalMeshComponent*> Followers;
		Character->GetComponents(Followers);
		Followers.Remove(Character->GetMesh());
		return Followers;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAREnemyFollowerMeshesTest, "ActionRoguelike.Enemy.Appearance.FollowerMeshesFollowBody", AR_TEST_FLAGS)
bool FAREnemyFollowerMeshesTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	USkeletalMesh* Cloth = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("engine skeletal mesh loaded"), Cloth))
	{
		return false;
	}

	const AAREnemyCharacter* Bare = SpawnWearing<AAREnemyCharacter>(WorldWrapper.GetTestWorld(), {});
	const AAREnemyCharacter* Dressed = SpawnWearing<AAREnemyCharacter>(WorldWrapper.GetTestWorld(), { Cloth, nullptr, Cloth });
	if (!TestNotNull(TEXT("bare enemy spawned"), Bare) || !TestNotNull(TEXT("dressed enemy spawned"), Dressed))
	{
		return false;
	}

	TestEqual(TEXT("an enemy without follower meshes has only its body"), FollowersOf(Bare).Num(), 0);

	const TArray<USkeletalMeshComponent*> Followers = FollowersOf(Dressed);
	TestEqual(TEXT("one component per mesh, empty entries skipped"), Followers.Num(), 2);
	for (const USkeletalMeshComponent* Follower : Followers)
	{
		TestTrue(TEXT("follower is registered"), Follower->IsRegistered());
		TestTrue(TEXT("follower shows the given mesh"), Follower->GetSkeletalMeshAsset() == Cloth);
		TestTrue(TEXT("follower takes the body's pose"), Follower->LeaderPoseComponent.Get() == Dressed->GetMesh());
		TestTrue(TEXT("follower is attached to the body"), Follower->GetAttachParent() == Dressed->GetMesh());
		TestEqual(TEXT("follower has no collision"), Follower->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
	}

	// The player's camera hides a close enemy through its body mesh; the clothes must go with it.
	Dressed->GetMesh()->SetVisibility(false, true);
	for (const USkeletalMeshComponent* Follower : Followers)
	{
		TestFalse(TEXT("follower hides with the body"), Follower->IsVisible());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPlayerFollowerMeshesTest, "ActionRoguelike.Player.Appearance.FollowerMeshesFollowBody", AR_TEST_FLAGS)
bool FARPlayerFollowerMeshesTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	USkeletalMesh* Cloth = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	const AARPlayerCharacter* Bare = SpawnWearing<AARPlayerCharacter>(WorldWrapper.GetTestWorld(), {});
	const AARPlayerCharacter* Dressed = SpawnWearing<AARPlayerCharacter>(WorldWrapper.GetTestWorld(), { Cloth });
	if (!TestNotNull(TEXT("engine skeletal mesh loaded"), Cloth) || !TestNotNull(TEXT("bare player spawned"), Bare) || !TestNotNull(TEXT("dressed player spawned"), Dressed))
	{
		return false;
	}

	TestEqual(TEXT("a player without follower meshes has only its body"), FollowersOf(Bare).Num(), 0);
	const TArray<USkeletalMeshComponent*> Followers = FollowersOf(Dressed);
	if (TestEqual(TEXT("one component per mesh"), Followers.Num(), 1))
	{
		TestTrue(TEXT("follower takes the body's pose"), Followers[0]->LeaderPoseComponent.Get() == Dressed->GetMesh());
	}
	return true;
}

#endif
