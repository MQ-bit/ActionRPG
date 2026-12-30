// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "AI/ARAIAssetLibrary.h"
#include "AI/AREnemyAIController.h"
#include "AI/BTService_ARUpdateTargetDistance.h"
#include "AI/BTTask_ARActivateAbilityByTag.h"
#include "AI/BTTask_ARClearBlackboardKey.h"
#include "AI/BTTask_ARNextPatrolPoint.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Vector.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/Composites/BTComposite_Selector.h"
#include "BehaviorTree/Composites/BTComposite_Sequence.h"
#include "BehaviorTree/Decorators/BTDecorator_Blackboard.h"
#include "BehaviorTree/Decorators/BTDecorator_Loop.h"
#include "BehaviorTree/Tasks/BTTask_MoveTo.h"
#include "GameFramework/Actor.h"
#include "GAS/ARGameplayTags.h"
#include "UObject/Package.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAIBlackboardTest, "ActionRoguelike.AI.EnemyBlackboardKeys", AR_TEST_FLAGS)
bool FARAIBlackboardTest::RunTest(const FString& Parameters)
{
	UBlackboardData* Blackboard = NewObject<UBlackboardData>(GetTransientPackage());
	TestTrue(TEXT("setup succeeds"), UARAIAssetLibrary::SetupEnemyBlackboard(Blackboard));
	TestTrue(TEXT("setup is repeatable"), UARAIAssetLibrary::SetupEnemyBlackboard(Blackboard));

	TestTrue(TEXT("TargetActor key exists"), Blackboard->GetKeyID(ARBlackboard::TargetActor) != FBlackboard::InvalidKey);
	TestTrue(TEXT("DistanceToTarget key exists"), Blackboard->GetKeyID(TEXT("DistanceToTarget")) != FBlackboard::InvalidKey);
	TestTrue(TEXT("bInAttackRange key exists"), Blackboard->GetKeyID(TEXT("bInAttackRange")) != FBlackboard::InvalidKey);
	const FBlackboardEntry* Noise = Blackboard->GetKey(Blackboard->GetKeyID(ARBlackboard::InvestigateLocation));
	TestTrue(TEXT("InvestigateLocation is a Vector key"), Noise && Cast<UBlackboardKeyType_Vector>(Noise->KeyType) != nullptr);
	for (const FName Key : { ARBlackboard::LastKnownLocation, ARBlackboard::SearchPoint })
	{
		const FBlackboardEntry* Entry = Blackboard->GetKey(Blackboard->GetKeyID(Key));
		TestTrue(FString::Printf(TEXT("%s is a Vector key"), *Key.ToString()), Entry && Cast<UBlackboardKeyType_Vector>(Entry->KeyType) != nullptr);
	}

	// An asset built before S2 has NoiseLocation: setup drops it.
	FBlackboardEntry Old;
	Old.EntryName = TEXT("NoiseLocation");
	Old.KeyType = NewObject<UBlackboardKeyType_Vector>(Blackboard);
	Blackboard->Keys.Add(Old);
	UARAIAssetLibrary::SetupEnemyBlackboard(Blackboard);
	TestTrue(TEXT("the old NoiseLocation key is removed"), Blackboard->GetKeyID(TEXT("NoiseLocation")) == FBlackboard::InvalidKey);

	const FBlackboardEntry* Target = Blackboard->GetKey(Blackboard->GetKeyID(ARBlackboard::TargetActor));
	const UBlackboardKeyType_Object* TargetType = Target ? Cast<UBlackboardKeyType_Object>(Target->KeyType) : nullptr;
	TestTrue(TEXT("TargetActor is an Object key"), TargetType != nullptr);
	TestTrue(TEXT("TargetActor accepts Actors (needed by MoveTo and RotateToFace)"), TargetType && TargetType->BaseClass == AActor::StaticClass());

	int32 TargetKeys = 0;
	for (const FBlackboardEntry& Entry : Blackboard->Keys)
	{
		TargetKeys += Entry.EntryName == ARBlackboard::TargetActor ? 1 : 0;
	}
	TestEqual(TEXT("running setup twice does not duplicate keys"), TargetKeys, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAITreeTest, "ActionRoguelike.AI.EnemyBehaviorTreeStructure", AR_TEST_FLAGS)
bool FARAITreeTest::RunTest(const FString& Parameters)
{
	UBlackboardData* Blackboard = NewObject<UBlackboardData>(GetTransientPackage());
	UARAIAssetLibrary::SetupEnemyBlackboard(Blackboard);
	UBehaviorTree* Tree = NewObject<UBehaviorTree>(GetTransientPackage());

	TestTrue(TEXT("every node property name resolves"), UARAIAssetLibrary::BuildEnemyBehaviorTree(Tree, Blackboard));
	TestTrue(TEXT("tree uses the blackboard"), Tree->BlackboardAsset == Blackboard);

	UBTCompositeNode* Root = Tree->RootNode;
	if (!TestNotNull(TEXT("root exists"), Root) || !TestTrue(TEXT("root is a selector"), Root->IsA<UBTComposite_Selector>()))
	{
		return false;
	}

	TestEqual(TEXT("root has six branches"), Root->Children.Num(), 6);
	TestEqual(TEXT("root has the distance service"), Root->Services.Num(), 1);
	TestTrue(TEXT("service is the project service"), Root->Services.Num() > 0 && Root->Services[0]->IsA<UBTService_ARUpdateTargetDistance>());

	if (Root->Children.Num() != 6) { return false; }

	const FBTCompositeChild& Attack = Root->Children[0];
	TestTrue(TEXT("branch 1 is a sequence"), Attack.ChildComposite && Attack.ChildComposite->IsA<UBTComposite_Sequence>());
	TestEqual(TEXT("branch 1 has one decorator"), Attack.Decorators.Num(), 1);
	TestEqual(TEXT("branch 1 decorator ops: And + Test"), Attack.DecoratorOps.Num(), 2);
	if (Attack.ChildComposite)
	{
		const TArray<FBTCompositeChild>& Steps = Attack.ChildComposite->Children;
		TestEqual(TEXT("attack branch has face, ability, wait"), Steps.Num(), 3);
		TestTrue(TEXT("second step activates the ability"), Steps.Num() > 1 && Steps[1].ChildTask && Steps[1].ChildTask->IsA<UBTTask_ARActivateAbilityByTag>());
		const FStructProperty* TagProperty = FindFProperty<FStructProperty>(UBTTask_ARActivateAbilityByTag::StaticClass(), TEXT("AbilityTag"));
		if (Steps.Num() > 1 && Steps[1].ChildTask && TestNotNull(TEXT("the task has an ability tag"), TagProperty))
		{
			const FGameplayTag* Tag = TagProperty->ContainerPtrToValuePtr<FGameplayTag>(Steps[1].ChildTask.Get());
			TestTrue(TEXT("second step activates the attack"), *Tag == TAG_Ability_Attack.GetTag());
		}
	}

	const FBTCompositeChild& Chase = Root->Children[1];
	TestTrue(TEXT("branch 2 is a sequence"), Chase.ChildComposite && Chase.ChildComposite->IsA<UBTComposite_Sequence>());
	TestTrue(TEXT("branch 2 moves to the target"), Chase.ChildComposite && Chase.ChildComposite->Children.Num() == 1
		&& Chase.ChildComposite->Children[0].ChildTask && Chase.ChildComposite->Children[0].ChildTask->IsA<UBTTask_MoveTo>());

	const UBTDecorator_Blackboard* HasTarget = Chase.Decorators.Num() == 1 ? Cast<UBTDecorator_Blackboard>(Chase.Decorators[0]) : nullptr;
	TestTrue(TEXT("a seen target interrupts lower branches (investigate, idle)"), HasTarget && HasTarget->GetFlowAbortMode() == EBTFlowAbortMode::Both);

	// Search: (move to the last known location + 3 search spots, or give up), clear the key; restarts when the key changes.
	const FBTCompositeChild& Search = Root->Children[2];
	TestTrue(TEXT("branch 3 is a sequence"), Search.ChildComposite && Search.ChildComposite->IsA<UBTComposite_Sequence>());
	const UBTDecorator_Blackboard* LostTarget = Search.Decorators.Num() == 1 ? Cast<UBTDecorator_Blackboard>(Search.Decorators[0]) : nullptr;
	TestTrue(TEXT("branch 3 runs on the last known location, restarts when it moves and cuts the patrol short"), LostTarget && LostTarget->GetSelectedBlackboardKey() == ARBlackboard::LastKnownLocation
		&& LostTarget->GetFlowAbortMode() == EBTFlowAbortMode::Both);
	if (Search.ChildComposite && Search.ChildComposite->Children.Num() == 2)
	{
		const UBTCompositeNode* OrGiveUp = Search.ChildComposite->Children[0].ChildComposite;
		const UBTCompositeNode* Steps = OrGiveUp && OrGiveUp->Children.Num() == 2 ? OrGiveUp->Children[0].ChildComposite : nullptr;
		TestTrue(TEXT("search steps: move to the last known location, then a looped look"), Steps && Steps->Children.Num() == 2
			&& Steps->Children[0].ChildTask && Steps->Children[0].ChildTask->IsA<UBTTask_MoveTo>()
			&& Steps->Children[1].Decorators.Num() == 1 && Steps->Children[1].Decorators[0]->IsA<UBTDecorator_Loop>());
		TestTrue(TEXT("search ends by clearing the last known location"), Search.ChildComposite->Children[1].ChildTask
			&& Search.ChildComposite->Children[1].ChildTask->IsA<UBTTask_ARClearBlackboardKey>());
	}
	else
	{
		AddError(TEXT("search branch must have two steps"));
	}

	// Investigate: (move to the spot, or give up), look around, clear the key.
	const FBTCompositeChild& Investigate = Root->Children[3];
	TestTrue(TEXT("branch 4 is a sequence"), Investigate.ChildComposite && Investigate.ChildComposite->IsA<UBTComposite_Sequence>());
	const UBTDecorator_Blackboard* HeardNoise = Investigate.Decorators.Num() == 1 ? Cast<UBTDecorator_Blackboard>(Investigate.Decorators[0]) : nullptr;
	TestTrue(TEXT("branch 4 restarts itself when a new spot replaces the key and cuts the patrol short"), HeardNoise && HeardNoise->GetFlowAbortMode() == EBTFlowAbortMode::Both
		&& [HeardNoise]() { const FProperty* P = UBTDecorator_Blackboard::StaticClass()->FindPropertyByName(TEXT("NotifyObserver"));
			return P && *P->ContainerPtrToValuePtr<uint8>(HeardNoise) == EBTBlackboardRestart::ValueChange; }());
	if (Investigate.ChildComposite && Investigate.ChildComposite->Children.Num() == 3)
	{
		const TArray<FBTCompositeChild>& Steps = Investigate.ChildComposite->Children;
		const UBTCompositeNode* GoLook = Steps[0].ChildComposite;
		TestTrue(TEXT("first step: a selector that moves to the noise or gives up"), GoLook && GoLook->IsA<UBTComposite_Selector>() && GoLook->Children.Num() == 2
			&& GoLook->Children[0].ChildTask && GoLook->Children[0].ChildTask->IsA<UBTTask_MoveTo>());
		TestTrue(TEXT("last step clears the noise key"), Steps[2].ChildTask && Steps[2].ChildTask->IsA<UBTTask_ARClearBlackboardKey>());
	}
	else
	{
		AddError(TEXT("investigate branch must have three steps"));
	}

	// Patrol: next point, move, face along the route, pause. No decorator: every higher branch takes over when it has work.
	const FBTCompositeChild& Patrol = Root->Children[4];
	TestTrue(TEXT("branch 5 is the patrol: next point, move, face, pause"), Patrol.ChildComposite && Patrol.ChildComposite->IsA<UBTComposite_Sequence>()
		&& Patrol.Decorators.Num() == 0 && Patrol.ChildComposite->Children.Num() == 4
		&& Patrol.ChildComposite->Children[0].ChildTask && Patrol.ChildComposite->Children[0].ChildTask->IsA<UBTTask_ARNextPatrolPoint>()
		&& Patrol.ChildComposite->Children[1].ChildTask && Patrol.ChildComposite->Children[1].ChildTask->IsA<UBTTask_MoveTo>());
	TestTrue(TEXT("branch 6 is the idle task (enemies without patrol points)"), Root->Children[5].ChildTask != nullptr);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
