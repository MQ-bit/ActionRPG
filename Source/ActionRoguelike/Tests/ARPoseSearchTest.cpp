// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Misc/AutomationTest.h"

#include "Animation/ARAnimAssetLibrary.h"
#include "Animation/AnimSequence.h"
#include "PoseSearch/PoseSearchDatabase.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPoseSearchRemapTest, "ActionRoguelike.Animation.PoseSearchRemap", AR_TEST_FLAGS)
bool FARPoseSearchRemapTest::RunTest(const FString& Parameters)
{
	UPoseSearchDatabase* Source = NewObject<UPoseSearchDatabase>();
	UPoseSearchDatabase* Target = NewObject<UPoseSearchDatabase>();
	FPoseSearchDatabaseAnimationAsset First;
	First.AnimAsset = NewObject<UAnimSequence>(Source, TEXT("Walk"));
	First.bEnabled = false;
	First.bDisableReselection = true;
	First.MirrorOption = EPoseSearchMirrorOption::UnmirroredAndMirrored;
	First.SamplingRange = FFloatInterval(0.25f, 0.75f);
	First.BranchInId = 17;
	FPoseSearchDatabaseAnimationAsset Second;
	Second.AnimAsset = NewObject<UAnimSequence>(Source, TEXT("Run"));
	Source->AddAnimationAsset(First);
	Source->AddAnimationAsset(Second);
	FPoseSearchDatabaseAnimationAsset Before = First;
	Before.bEnabled = true;
	Before.SamplingRange = FFloatInterval(0.f, 0.f);
	Target->AddAnimationAsset(Before);
	Target->AddAnimationAsset(Second);

	UAnimSequence* Walk = NewObject<UAnimSequence>(Target, TEXT("Walk"));
	UAnimSequence* Run = NewObject<UAnimSequence>(Target, TEXT("Run"));
	AddExpectedErrorPlain(TEXT("invalid Pose Search row counts"));
	TestFalse(TEXT("reject a short list"), UARAnimAssetLibrary::ReplacePoseSearchAnimationAssets(Target, Source, { Walk }));
	AddExpectedErrorPlain(TEXT("incompatible asset type at row 1"));
	TestFalse(TEXT("reject a wrong type"), UARAnimAssetLibrary::ReplacePoseSearchAnimationAssets(Target, Source, { Walk, Target }));
	AddExpectedErrorPlain(TEXT("Pose Search order mismatch at row 1"));
	TestFalse(TEXT("reject a repeated clip"), UARAnimAssetLibrary::ReplacePoseSearchAnimationAssets(Target, Source, { Walk, Walk }));
	TestTrue(TEXT("late rejection leaves row zero intact"), *Target->GetDatabaseAnimationAsset(0) == Before);

	TestTrue(TEXT("replace both assets"), UARAnimAssetLibrary::ReplacePoseSearchAnimationAssets(Target, Source, { Walk, Run }));
	TestTrue(TEXT("source stays intact"), *Source->GetDatabaseAnimationAsset(0) == First && *Source->GetDatabaseAnimationAsset(1) == Second);
	First.AnimAsset = Walk;
	Second.AnimAsset = Run;
	TestTrue(TEXT("preserve disabled row settings and branch"), *Target->GetDatabaseAnimationAsset(0) == First);
	TestTrue(TEXT("preserve second row"), *Target->GetDatabaseAnimationAsset(1) == Second);
	TestTrue(TEXT("can repeat remap"), UARAnimAssetLibrary::ReplacePoseSearchAnimationAssets(Target, Source, { Walk, Run }));
	TestFalse(TEXT("cannot build without schema"), UARAnimAssetLibrary::BuildPoseSearchIndex(Target));
	TestFalse(TEXT("no index without schema"), UARAnimAssetLibrary::IsPoseSearchIndexReady(Target));
	return true;
}

#undef AR_TEST_FLAGS

#endif
