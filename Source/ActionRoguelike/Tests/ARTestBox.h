// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace ARTest
{
	/** A box that blocks everything. */
	inline AActor* AddBox(UWorld* World, const FVector& Center, const FVector& Extent)
	{
		AActor* Box = World->SpawnActor<AActor>(Center, FRotator::ZeroRotator);
		UBoxComponent* Component = NewObject<UBoxComponent>(Box);
		Component->SetBoxExtent(Extent);
		Component->SetCollisionProfileName(TEXT("BlockAll"));
		Box->SetRootComponent(Component);
		Component->RegisterComponent();
		Box->SetActorLocation(Center);
		return Box;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
