// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/BTTask_ARClearBlackboardKey.h"

#include "BehaviorTree/BlackboardComponent.h"

UBTTask_ARClearBlackboardKey::UBTTask_ARClearBlackboardKey()
{
	NodeName = TEXT("AR Clear Blackboard Key");
}

EBTNodeResult::Type UBTTask_ARClearBlackboardKey::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	UBlackboardComponent* BlackboardComp = OwnerComp.GetBlackboardComponent();
	if (!BlackboardComp)
	{
		return EBTNodeResult::Failed;
	}
	BlackboardComp->ClearValue(GetSelectedBlackboardKey());
	return EBTNodeResult::Succeeded;
}
