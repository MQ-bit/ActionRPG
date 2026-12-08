// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/BTTask_ARNextPatrolPoint.h"

#include "AIController.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Character/AREnemyCharacter.h"

UBTTask_ARNextPatrolPoint::UBTTask_ARNextPatrolPoint()
{
	NodeName = TEXT("AR Next Patrol Point");
}

void UBTTask_ARNextPatrolPoint::InitializeFromAsset(UBehaviorTree& Asset)
{
	Super::InitializeFromAsset(Asset);
	if (const UBlackboardData* Data = GetBlackboardAsset())
	{
		LookAt.ResolveSelectedKey(*Data);
	}
}

EBTNodeResult::Type UBTTask_ARNextPatrolPoint::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	UBlackboardComponent* BlackboardComp = OwnerComp.GetBlackboardComponent();
	const AAIController* Controller = OwnerComp.GetAIOwner();
	AAREnemyCharacter* Enemy = Controller ? Cast<AAREnemyCharacter>(Controller->GetPawn()) : nullptr;
	FVector Point;
	FVector Face;
	if (!BlackboardComp || !Enemy || !Enemy->AdvancePatrol(Point, Face))
	{
		return EBTNodeResult::Failed;
	}
	BlackboardComp->SetValueAsVector(GetSelectedBlackboardKey(), Point);
	BlackboardComp->SetValueAsVector(LookAt.SelectedKeyName, Face);
	return EBTNodeResult::Succeeded;
}
