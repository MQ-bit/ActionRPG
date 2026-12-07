// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/Tasks/BTTask_BlackboardBase.h"
#include "BTTask_ARClearBlackboardKey.generated.h"

/** Clears the selected blackboard key and succeeds (e.g. InvestigateLocation once the enemy has looked at the spot). */
UCLASS(meta = (DisplayName = "AR Clear Blackboard Key"))
class ACTIONROGUELIKE_API UBTTask_ARClearBlackboardKey : public UBTTask_BlackboardBase
{
	GENERATED_BODY()

public:
	UBTTask_ARClearBlackboardKey();

protected:
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};
