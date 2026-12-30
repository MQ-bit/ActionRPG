// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/ARAIAssetLibrary.h"

#include "ActionRoguelike.h"
#include "AI/AREnemyAIController.h"
#include "AI/BTService_ARUpdateTargetDistance.h"
#include "AI/BTTask_ARActivateAbilityByTag.h"
#include "AI/BTTask_ARClearBlackboardKey.h"
#include "AI/BTTask_ARFindSearchPoint.h"
#include "AI/BTTask_ARNextPatrolPoint.h"
#include "BehaviorTree/Decorators/BTDecorator_Loop.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Bool.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Float.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Vector.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/Composites/BTComposite_Selector.h"
#include "BehaviorTree/Composites/BTComposite_Sequence.h"
#include "BehaviorTree/Decorators/BTDecorator_Blackboard.h"
#include "BehaviorTree/Tasks/BTTask_MoveTo.h"
#include "BehaviorTree/Tasks/BTTask_RotateToFaceBBEntry.h"
#include "BehaviorTree/Tasks/BTTask_Wait.h"
#include "GameFramework/Actor.h"
#include "GAS/ARGameplayTags.h"

namespace
{
	const FName DistanceKeyName(TEXT("DistanceToTarget"));
	const FName InAttackRangeKeyName(TEXT("bInAttackRange"));

	/** Sets a property by C++ name from its text form, which also reaches protected properties. */
	bool SetProp(UObject* Object, const TCHAR* PropertyName, const FString& Text)
	{
		FProperty* Property = Object->GetClass()->FindPropertyByName(PropertyName);
		if (!Property)
		{
			UE_LOG(LogAR, Error, TEXT("%s has no property %s"), *Object->GetClass()->GetName(), PropertyName);
			return false;
		}
		if (!Property->ImportText_Direct(*Text, Property->ContainerPtrToValuePtr<void>(Object), Object, PPF_None))
		{
			UE_LOG(LogAR, Error, TEXT("%s.%s: could not parse \"%s\""), *Object->GetClass()->GetName(), PropertyName, *Text);
			return false;
		}
		return true;
	}

	FString KeyText(const FName KeyName)
	{
		return FString::Printf(TEXT("(SelectedKeyName=\"%s\")"), *KeyName.ToString());
	}

	/** Engine 5.8 BT nodes take FValueOrBBKey_Float for times and radii: a literal value uses DefaultValue. */
	FString FloatOrKeyText(const float Value)
	{
		return FString::Printf(TEXT("(DefaultValue=%f)"), Value);
	}

	void EnsureKey(UBlackboardData* Blackboard, const FName Name, UBlackboardKeyType* Type)
	{
		for (FBlackboardEntry& Entry : Blackboard->Keys)
		{
			if (Entry.EntryName == Name)
			{
				Entry.KeyType = Type;
				return;
			}
		}
		FBlackboardEntry Entry;
		Entry.EntryName = Name;
		Entry.KeyType = Type;
		Blackboard->Keys.Add(Entry);
	}

	UBTTaskNode* AddTask(UBTCompositeNode* Parent, UBTTaskNode* Task)
	{
		FBTCompositeChild Child;
		Child.ChildTask = Task;
		Parent->Children.Add(Child);
		return Task;
	}

	UBTDecorator_Blackboard* MakeKeyDecorator(UObject* Outer, const FName KeyName, const TCHAR* FlowAbortMode, const TCHAR* Label, bool& bOk)
	{
		UBTDecorator_Blackboard* Decorator = NewObject<UBTDecorator_Blackboard>(Outer);
		Decorator->NodeName = Label;
		bOk &= SetProp(Decorator, TEXT("BlackboardKey"), KeyText(KeyName));
		bOk &= SetProp(Decorator, TEXT("BasicOperation"), TEXT("Set"));
		bOk &= SetProp(Decorator, TEXT("FlowAbortMode"), FlowAbortMode);
		return Decorator;
	}

	void AddCompositeChild(UBTCompositeNode* Parent, UBTCompositeNode* Child, UBTDecorator* Decorator)
	{
		FBTCompositeChild Entry;
		Entry.ChildComposite = Child;
		Entry.Decorators.Add(Decorator);
		// One decorator: And over 1 operand, then Test of operand 0 (the same pattern the editor writes).
		Entry.DecoratorOps.Add(FBTDecoratorLogic(EBTDecoratorLogic::And, 1));
		Entry.DecoratorOps.Add(FBTDecoratorLogic(EBTDecoratorLogic::Test, 0));
		Parent->Children.Add(Entry);
	}
}

bool UARAIAssetLibrary::SetupEnemyBlackboard(UBlackboardData* Blackboard)
{
	if (!Blackboard)
	{
		return false;
	}

	UBlackboardKeyType_Object* TargetType = NewObject<UBlackboardKeyType_Object>(Blackboard);
	TargetType->BaseClass = AActor::StaticClass();

	Blackboard->Modify();
	EnsureKey(Blackboard, ARBlackboard::TargetActor, TargetType);
	EnsureKey(Blackboard, DistanceKeyName, NewObject<UBlackboardKeyType_Float>(Blackboard));
	EnsureKey(Blackboard, InAttackRangeKeyName, NewObject<UBlackboardKeyType_Bool>(Blackboard));
	EnsureKey(Blackboard, ARBlackboard::InvestigateLocation, NewObject<UBlackboardKeyType_Vector>(Blackboard));
	EnsureKey(Blackboard, ARBlackboard::LastKnownLocation, NewObject<UBlackboardKeyType_Vector>(Blackboard));
	EnsureKey(Blackboard, ARBlackboard::SearchPoint, NewObject<UBlackboardKeyType_Vector>(Blackboard));
	EnsureKey(Blackboard, ARBlackboard::PatrolLocation, NewObject<UBlackboardKeyType_Vector>(Blackboard));
	EnsureKey(Blackboard, ARBlackboard::PatrolLookAt, NewObject<UBlackboardKeyType_Vector>(Blackboard));
	// Renamed to InvestigateLocation in S2; drop the old key from assets built before.
	Blackboard->Keys.RemoveAll([](const FBlackboardEntry& Entry) { return Entry.EntryName == TEXT("NoiseLocation"); });
	Blackboard->UpdateKeyIDs();
	Blackboard->MarkPackageDirty();
	return true;
}

bool UARAIAssetLibrary::BuildEnemyBehaviorTree(UBehaviorTree* Tree, UBlackboardData* Blackboard)
{
	if (!Tree || !Blackboard)
	{
		return false;
	}

	bool bOk = true;

	// Root selector with the service that keeps distance and range up to date.
	UBTComposite_Selector* Root = NewObject<UBTComposite_Selector>(Tree);
	Root->NodeName = TEXT("Enemy");

	UBTService_ARUpdateTargetDistance* Service = NewObject<UBTService_ARUpdateTargetDistance>(Root);
	bOk &= SetProp(Service, TEXT("TargetKey"), KeyText(ARBlackboard::TargetActor));
	bOk &= SetProp(Service, TEXT("DistanceKey"), KeyText(DistanceKeyName));
	bOk &= SetProp(Service, TEXT("InAttackRangeKey"), KeyText(InAttackRangeKeyName));
	bOk &= SetProp(Service, TEXT("AttackRange"), TEXT("200.0"));
	Root->Services.Add(Service);

	// 1) In attack range: face the target, swing, wait. Only interrupts lower priority branches (the chase).
	UBTComposite_Sequence* Attack = NewObject<UBTComposite_Sequence>(Tree);
	Attack->NodeName = TEXT("Attack");

	UBTTask_RotateToFaceBBEntry* Face = NewObject<UBTTask_RotateToFaceBBEntry>(Tree);
	bOk &= SetProp(Face, TEXT("BlackboardKey"), KeyText(ARBlackboard::TargetActor));
	AddTask(Attack, Face);

	UBTTask_ARActivateAbilityByTag* Swing = NewObject<UBTTask_ARActivateAbilityByTag>(Tree);
	bOk &= SetProp(Swing, TEXT("AbilityTag"), FString::Printf(TEXT("(TagName=\"%s\")"), *TAG_Ability_Attack.GetTag().ToString()));
	AddTask(Attack, Swing);

	UBTTask_Wait* Cooldown = NewObject<UBTTask_Wait>(Tree);
	Cooldown->NodeName = TEXT("Attack Cooldown");
	bOk &= SetProp(Cooldown, TEXT("WaitTime"), FloatOrKeyText(1.f));
	AddTask(Attack, Cooldown);

	AddCompositeChild(Root, Attack, MakeKeyDecorator(Root, InAttackRangeKeyName, TEXT("LowerPriority"), TEXT("In Attack Range"), bOk));

	// 2) Has a target: walk to it. Stops if the target is lost, and cuts the investigation or the idle short when a target is seen.
	UBTComposite_Sequence* Chase = NewObject<UBTComposite_Sequence>(Tree);
	Chase->NodeName = TEXT("Chase");

	UBTTask_MoveTo* Move = NewObject<UBTTask_MoveTo>(Tree);
	bOk &= SetProp(Move, TEXT("BlackboardKey"), KeyText(ARBlackboard::TargetActor));
	bOk &= SetProp(Move, TEXT("AcceptableRadius"), FloatOrKeyText(150.f));
	AddTask(Chase, Move);

	AddCompositeChild(Root, Chase, MakeKeyDecorator(Root, ARBlackboard::TargetActor, TEXT("Both"), TEXT("Has Target"), bOk));

	// 3) Lost the hunted player: go where it was last seen, look at a few spots around it, then forget it. A failed step ends the
	// search instead of retrying forever. Restarts when the spot moves (a noise or a glimpse during the search).
	UBTComposite_Sequence* Search = NewObject<UBTComposite_Sequence>(Tree);
	Search->NodeName = TEXT("Search");

	UBTComposite_Selector* SearchOrGiveUp = NewObject<UBTComposite_Selector>(Tree);
	SearchOrGiveUp->NodeName = TEXT("Search (or give up)");
	UBTComposite_Sequence* SearchSteps = NewObject<UBTComposite_Sequence>(Tree);
	SearchSteps->NodeName = TEXT("Search Steps");

	UBTTask_MoveTo* MoveToLastKnown = NewObject<UBTTask_MoveTo>(Tree);
	bOk &= SetProp(MoveToLastKnown, TEXT("BlackboardKey"), KeyText(ARBlackboard::LastKnownLocation));
	bOk &= SetProp(MoveToLastKnown, TEXT("AcceptableRadius"), FloatOrKeyText(100.f));
	AddTask(SearchSteps, MoveToLastKnown);

	UBTComposite_Sequence* LookAt = NewObject<UBTComposite_Sequence>(Tree);
	LookAt->NodeName = TEXT("Look At Search Point");
	UBTTask_ARFindSearchPoint* Find = NewObject<UBTTask_ARFindSearchPoint>(Tree);
	bOk &= SetProp(Find, TEXT("BlackboardKey"), KeyText(ARBlackboard::SearchPoint));
	bOk &= SetProp(Find, TEXT("Origin"), KeyText(ARBlackboard::LastKnownLocation));
	AddTask(LookAt, Find);
	UBTTask_MoveTo* MoveToPoint = NewObject<UBTTask_MoveTo>(Tree);
	bOk &= SetProp(MoveToPoint, TEXT("BlackboardKey"), KeyText(ARBlackboard::SearchPoint));
	bOk &= SetProp(MoveToPoint, TEXT("AcceptableRadius"), FloatOrKeyText(80.f));
	AddTask(LookAt, MoveToPoint);
	UBTTask_Wait* Pause = NewObject<UBTTask_Wait>(Tree);
	Pause->NodeName = TEXT("Look");
	bOk &= SetProp(Pause, TEXT("WaitTime"), FloatOrKeyText(1.5f));
	AddTask(LookAt, Pause);

	UBTDecorator_Loop* ThreeTimes = NewObject<UBTDecorator_Loop>(SearchSteps);
	ThreeTimes->NodeName = TEXT("3 Spots");
	bOk &= SetProp(ThreeTimes, TEXT("NumLoops"), TEXT("(DefaultValue=3)"));
	AddCompositeChild(SearchSteps, LookAt, ThreeTimes);

	FBTCompositeChild SearchStepsChild;
	SearchStepsChild.ChildComposite = SearchSteps;
	SearchOrGiveUp->Children.Add(SearchStepsChild);
	UBTTask_Wait* GiveUpSearch = NewObject<UBTTask_Wait>(Tree);
	GiveUpSearch->NodeName = TEXT("Lost");
	bOk &= SetProp(GiveUpSearch, TEXT("WaitTime"), FloatOrKeyText(0.f));
	AddTask(SearchOrGiveUp, GiveUpSearch);
	FBTCompositeChild SearchOrGiveUpChild;
	SearchOrGiveUpChild.ChildComposite = SearchOrGiveUp;
	Search->Children.Add(SearchOrGiveUpChild);

	UBTTask_ARClearBlackboardKey* ForgetSearch = NewObject<UBTTask_ARClearBlackboardKey>(Tree);
	bOk &= SetProp(ForgetSearch, TEXT("BlackboardKey"), KeyText(ARBlackboard::LastKnownLocation));
	AddTask(Search, ForgetSearch);

	UBTDecorator_Blackboard* HasLastKnown = MakeKeyDecorator(Root, ARBlackboard::LastKnownLocation, TEXT("Both"), TEXT("Lost Target"), bOk);
	bOk &= SetProp(HasLastKnown, TEXT("NotifyObserver"), TEXT("ValueChange"));
	AddCompositeChild(Root, Search, HasLastKnown);

	// 4) Heard a noise or glimpsed the player: go to the spot, look around, then forget it. Unreachable spots are forgotten too, so the enemy does not retry forever.
	UBTComposite_Sequence* Investigate = NewObject<UBTComposite_Sequence>(Tree);
	Investigate->NodeName = TEXT("Investigate");

	UBTComposite_Selector* GoLook = NewObject<UBTComposite_Selector>(Tree);
	GoLook->NodeName = TEXT("Go To Noise (or give up)");
	UBTTask_MoveTo* MoveToNoise = NewObject<UBTTask_MoveTo>(Tree);
	bOk &= SetProp(MoveToNoise, TEXT("BlackboardKey"), KeyText(ARBlackboard::InvestigateLocation));
	bOk &= SetProp(MoveToNoise, TEXT("AcceptableRadius"), FloatOrKeyText(100.f));
	AddTask(GoLook, MoveToNoise);
	UBTTask_Wait* GiveUp = NewObject<UBTTask_Wait>(Tree);
	GiveUp->NodeName = TEXT("Unreachable");
	bOk &= SetProp(GiveUp, TEXT("WaitTime"), FloatOrKeyText(0.f));
	AddTask(GoLook, GiveUp);
	FBTCompositeChild GoLookChild;
	GoLookChild.ChildComposite = GoLook;
	Investigate->Children.Add(GoLookChild);

	UBTTask_Wait* LookAround = NewObject<UBTTask_Wait>(Tree);
	LookAround->NodeName = TEXT("Look Around");
	bOk &= SetProp(LookAround, TEXT("WaitTime"), FloatOrKeyText(2.f));
	AddTask(Investigate, LookAround);

	UBTTask_ARClearBlackboardKey* Forget = NewObject<UBTTask_ARClearBlackboardKey>(Tree);
	bOk &= SetProp(Forget, TEXT("BlackboardKey"), KeyText(ARBlackboard::InvestigateLocation));
	AddTask(Investigate, Forget);

	// Restarts on every change of the key: a stronger noise heard while moving or looking around is investigated from the start
	// (MoveTo does not watch its key by default). The clear at the end also aborts it, which is harmless as it is the last step.
	UBTDecorator_Blackboard* HeardNoise = MakeKeyDecorator(Root, ARBlackboard::InvestigateLocation, TEXT("Both"), TEXT("Something To Check"), bOk);
	bOk &= SetProp(HeardNoise, TEXT("NotifyObserver"), TEXT("ValueChange"));
	AddCompositeChild(Root, Investigate, HeardNoise);

	// 5) Nothing to check: walk the patrol (the search and investigate branches abort it: their decorators are Both), face along it, pause. Fails at once for an enemy without points (it idles instead).
	UBTComposite_Sequence* Patrol = NewObject<UBTComposite_Sequence>(Tree);
	Patrol->NodeName = TEXT("Patrol");
	UBTTask_ARNextPatrolPoint* NextPoint = NewObject<UBTTask_ARNextPatrolPoint>(Tree);
	bOk &= SetProp(NextPoint, TEXT("BlackboardKey"), KeyText(ARBlackboard::PatrolLocation));
	bOk &= SetProp(NextPoint, TEXT("LookAt"), KeyText(ARBlackboard::PatrolLookAt));
	AddTask(Patrol, NextPoint);
	UBTTask_MoveTo* MoveToPatrol = NewObject<UBTTask_MoveTo>(Tree);
	bOk &= SetProp(MoveToPatrol, TEXT("BlackboardKey"), KeyText(ARBlackboard::PatrolLocation));
	bOk &= SetProp(MoveToPatrol, TEXT("AcceptableRadius"), FloatOrKeyText(50.f));
	AddTask(Patrol, MoveToPatrol);
	UBTTask_RotateToFaceBBEntry* FacePatrol = NewObject<UBTTask_RotateToFaceBBEntry>(Tree);
	bOk &= SetProp(FacePatrol, TEXT("BlackboardKey"), KeyText(ARBlackboard::PatrolLookAt));
	AddTask(Patrol, FacePatrol);
	UBTTask_Wait* PatrolPause = NewObject<UBTTask_Wait>(Tree);
	PatrolPause->NodeName = TEXT("Patrol Pause");
	bOk &= SetProp(PatrolPause, TEXT("WaitTime"), FloatOrKeyText(2.f));
	AddTask(Patrol, PatrolPause);
	FBTCompositeChild PatrolChild;
	PatrolChild.ChildComposite = Patrol;
	Root->Children.Add(PatrolChild);

	// 6) Nothing to do: idle.
	UBTTask_Wait* Idle = NewObject<UBTTask_Wait>(Tree);
	Idle->NodeName = TEXT("Idle");
	bOk &= SetProp(Idle, TEXT("WaitTime"), FloatOrKeyText(1.f));
	AddTask(Root, Idle);

	Tree->Modify();
	Tree->BlackboardAsset = Blackboard;
	Tree->RootNode = Root;
	Tree->MarkPackageDirty();
	return bOk;
}
