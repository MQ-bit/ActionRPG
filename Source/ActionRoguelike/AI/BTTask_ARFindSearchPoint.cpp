// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/BTTask_ARFindSearchPoint.h"

#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "NavigationSystem.h"

UBTTask_ARFindSearchPoint::UBTTask_ARFindSearchPoint()
{
	NodeName = TEXT("AR Find Search Point");
}

void UBTTask_ARFindSearchPoint::InitializeFromAsset(UBehaviorTree& Asset)
{
	Super::InitializeFromAsset(Asset);
	if (const UBlackboardData* Data = GetBlackboardAsset())
	{
		Origin.ResolveSelectedKey(*Data);
	}
}

EBTNodeResult::Type UBTTask_ARFindSearchPoint::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	UBlackboardComponent* BlackboardComp = OwnerComp.GetBlackboardComponent();
	if (!BlackboardComp || !BlackboardComp->IsVectorValueSet(Origin.GetSelectedKeyID()))
	{
		return EBTNodeResult::Failed;
	}

	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(OwnerComp.GetWorld());
	FNavLocation Point;
	if (!Nav || !Nav->GetRandomReachablePointInRadius(BlackboardComp->GetValueAsVector(Origin.SelectedKeyName), Radius, Point))
	{
		return EBTNodeResult::Failed;
	}
	BlackboardComp->SetValueAsVector(GetSelectedBlackboardKey(), Point.Location);
	return EBTNodeResult::Succeeded;
}
