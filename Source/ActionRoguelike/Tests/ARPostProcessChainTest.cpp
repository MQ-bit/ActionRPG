// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARParkourIKAnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPostProcessChainTest, "ActionRoguelike.Animation.MeshPostProcessRunsAfterHandIK", AR_TEST_FLAGS)
bool FARPostProcessChainTest::RunTest(const FString& Parameters)
{
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	UClass* HandIK = LoadClass<UARParkourIKAnimInstance>(nullptr, TEXT("/Game/Blueprints/Animation/ABP_ParkourIK.ABP_ParkourIK_C"));
	UClass* PassThrough = LoadClass<UAnimInstance>(nullptr, TEXT("/Game/Blueprints/Animation/ABP_PassThrough.ABP_PassThrough_C"));
	FTestWorldWrapper WorldWrapper;
	if (!TestNotNull(TEXT("mesh"), Mesh) || !TestNotNull(TEXT("hand IK blueprint"), HandIK) || !TestNotNull(TEXT("pass-through blueprint"), PassThrough)
		|| !TestTrue(TEXT("test world"), WorldWrapper.CreateTestWorld(EWorldType::Game) && WorldWrapper.BeginPlayInTestWorld()))
	{
		return false;
	}
	const TSubclassOf<UAnimInstance> MeshOwn = Mesh->GetPostProcessAnimBlueprint();
	ON_SCOPE_EXIT { Mesh->SetPostProcessAnimBlueprint(MeshOwn); };

	AActor* Actor = WorldWrapper.GetTestWorld()->SpawnActor<AActor>();
	USkeletalMeshComponent* Body = NewObject<USkeletalMeshComponent>(Actor);
	Body->SetSkeletalMeshAsset(Mesh);
	Body->RegisterComponent();
	Body->SetOverridePostProcessAnimBP(HandIK);

	const auto LinkedClass = [Body, Mesh](UClass* Own) -> UClass*
	{
		Mesh->SetPostProcessAnimBlueprint(Own);
		Body->InitAnim(true);
		const UAnimInstance* Linked = Body->GetPostProcessInstance()->GetLinkedAnimGraphInstanceByTag(UARParkourIKAnimInstance::MeshPostProcessTag);
		return Linked ? Linked->GetClass() : nullptr;
	};
	TestTrue(TEXT("a mesh with its own post process: linked"), LinkedClass(PassThrough) == PassThrough);
	TestNull(TEXT("a mesh without one: nothing linked, the pose goes through"), LinkedClass(nullptr));
	TestNull(TEXT("the mesh's own is the hand IK itself: not linked again"), LinkedClass(HandIK));
	return true;
}

#endif
