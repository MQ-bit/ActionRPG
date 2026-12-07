// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/Tasks/BTTask_BlackboardBase.h"
#include "BTTask_ARFindSearchPoint.generated.h"

/**
 * Writes a random reachable point within Radius of the Origin key into the selected key (a search step around the last known
 * location). Fails when the origin is unset or there is no nav mesh around it.
 */
UCLASS(meta = (DisplayName = "AR Find Search Point"))
class ACTIONROGUELIKE_API UBTTask_ARFindSearchPoint : public UBTTask_BlackboardBase
{
	GENERATED_BODY()

public:
	UBTTask_ARFindSearchPoint();

	virtual void InitializeFromAsset(UBehaviorTree& Asset) override;

protected:
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;

	/** The center of the search (Vector). */
	UPROPERTY(EditAnywhere, Category = "Search")
	FBlackboardKeySelector Origin;

	UPROPERTY(EditAnywhere, Category = "Search", meta = (ClampMin = "0"))
	float Radius = 600.f;
};
