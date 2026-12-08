// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ARThrowable.generated.h"

class USphereComponent;
class UStaticMeshComponent;

/** A bottle lying in the level. Walking into it picks it up (UARThrowComponent::AddThrowable); a full carrier leaves it where it is. */
UCLASS()
class ACTIONROGUELIKE_API AARThrowable : public AActor
{
	GENERATED_BODY()

public:
	AARThrowable();

	/** Gives the bottle to Picker if it carries a throw component with room; true when it was taken (and this actor destroyed). */
	bool TryPickUp(AActor* Picker);

protected:
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;

	UPROPERTY(VisibleAnywhere, Category = "Throw")
	TObjectPtr<USphereComponent> Trigger;

	UPROPERTY(VisibleAnywhere, Category = "Throw")
	TObjectPtr<UStaticMeshComponent> Mesh;
};
