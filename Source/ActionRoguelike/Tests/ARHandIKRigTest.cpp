// Copyright Epic Games, Inc. All Rights Reserved.

#include "ControlRig.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Rigs/RigHierarchy.h"
#include "Units/Execution/RigUnit_BeginExecution.h"

#if WITH_DEV_AUTOMATION_TESTS

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARHandIKElbowTest, "ActionRoguelike.Parkour.HandIK.ElbowFollowsClip", AR_TEST_FLAGS)
bool FARHandIKElbowTest::RunTest(const FString& Parameters)
{
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	UClass* RigClass = LoadClass<UControlRig>(nullptr, TEXT("/Game/Characters/Mannequins/Rigs/CR_Parkour_HandIK.CR_Parkour_HandIK_C"));
	if (!TestNotNull(TEXT("mesh"), Mesh) || !TestNotNull(TEXT("hand IK rig"), RigClass))
	{
		return false;
	}
	UControlRig* Rig = NewObject<UControlRig>(GetTransientPackage(), RigClass);
	Rig->Initialize(true);
	Rig->SetBoneInitialTransformsFromSkeletalMesh(Mesh);
	URigHierarchy* Hierarchy = Rig->GetHierarchy();

	for (const TCHAR* Side : {TEXT("l"), TEXT("r")})
	{
		const FRigElementKey Shoulder(*FString::Printf(TEXT("upperarm_%s"), Side), ERigElementType::Bone);
		const FRigElementKey Elbow(*FString::Printf(TEXT("lowerarm_%s"), Side), ERigElementType::Bone);
		const FRigElementKey Hand(*FString::Printf(TEXT("hand_%s"), Side), ERigElementType::Bone);
		const FName Weight(*(TEXT("Weight") + FString(Side).ToUpper()));
		const FName Target(*(TEXT("Target") + FString(Side).ToUpper()));
		Rig->SetPublicVariableValue<float>(Weight, 1.f);
		TestEqual(TEXT("the hand IK is on"), Rig->GetPublicVariableValue<float>(Weight), 1.f);
		for (int32 Turn = 0; Turn < 360; Turn += 45)
		{
			Hierarchy->ResetPoseToInitial();
			FTransform Arm = Hierarchy->GetGlobalTransform(Shoulder);
			const FVector Axis = (Hierarchy->GetGlobalTransform(Hand).GetLocation() - Arm.GetLocation()).GetSafeNormal();
			Arm.SetRotation(FQuat(Axis, FMath::DegreesToRadians(static_cast<double>(Turn))) * Arm.GetRotation());
			Hierarchy->SetGlobalTransform(Shoulder, Arm);
			const FVector ClipElbow = Hierarchy->GetGlobalTransform(Elbow).GetLocation();
			Rig->SetPublicVariableValue<FTransform>(Target, FTransform(Hierarchy->GetGlobalTransform(Hand).GetLocation()));

			Rig->Execute(FRigUnit_BeginExecution::EventName);
			const FString What = FString::Printf(TEXT("side %s, arm turned %d"), Side, Turn);
			TestTrue(What + TEXT(": the elbow stays where the clip has it"), FVector::Dist(ClipElbow, Hierarchy->GetGlobalTransform(Elbow).GetLocation()) < 1.0);
			TestTrue(What + TEXT(": the upper arm keeps its roll"), FMath::RadiansToDegrees(Arm.GetRotation().AngularDistance(Hierarchy->GetGlobalTransform(Shoulder).GetRotation())) < 15.0);
		}
		Rig->SetPublicVariableValue<float>(Weight, 0.f);
	}
	return true;
}

#endif
