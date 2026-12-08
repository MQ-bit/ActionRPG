// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/Tasks/BTTask_BlackboardBase.h"
#include "BTTask_ARNextPatrolPoint.generated.h"

/** Writes the enemy's next patrol point into the selected key and where to face there into LookAt. Fails for an enemy without points. */
UCLASS(meta = (DisplayName = "AR Next Patrol Point"))
class ACTIONROGUELIKE_API UBTTask_ARNextPatrolPoint : public UBTTask_BlackboardBase
{
	GENERATED_BODY()

public:
	UBTTask_ARNextPatrolPoint();

	virtual void InitializeFromAsset(UBehaviorTree& Asset) override;

protected:
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;

	/** Where to face on arrival (Vector). */
	UPROPERTY(EditAnywhere, Category = "Patrol")
	FBlackboardKeySelector LookAt;
};
