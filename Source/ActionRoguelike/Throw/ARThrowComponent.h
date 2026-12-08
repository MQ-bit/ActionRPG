// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ARThrowComponent.generated.h"

class AARThrownBottle;
class UInstancedStaticMeshComponent;
class UStaticMesh;

/**
 * Carries the decoy bottles and aims them. While aiming it draws the arc to the point under the camera as a row of small spheres
 * (ticks only then). The launch uses ARThrow::LaunchToward from GetReleaseLocation, so the preview and the thrown bottle share one path.
 * The throw itself runs in UARGA_Throw, which reads the target from GetPendingTarget.
 */
UCLASS(ClassGroup = (AR), meta = (BlueprintSpawnableComponent))
class ACTIONROGUELIKE_API UARThrowComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UARThrowComponent();

	/** One more bottle; false (nothing changes) when already carrying MaxCount. */
	bool AddThrowable();
	int32 GetCount() const { return Count; }
	int32 GetMaxCount() const { return MaxCount; }

	void StartAim();
	void StopAim();
	bool IsAiming() const { return bAiming; }

	/** Point under the camera's center (a trace of AimTraceDistance), or the trace end when it hits nothing. */
	FVector GetAimTarget() const;

	/** Where the bottle leaves the owner: ReleaseOffset in the owner's frame (the hand at the throw clip's release). */
	FVector GetReleaseLocation() const;
	FVector GetLaunchVelocity(const FVector& Target) const;

	void SetPendingTarget(const FVector& Target) { PendingTarget = Target; }
	const FVector& GetPendingTarget() const { return PendingTarget; }

	/** Spawns a bottle flying at Target and uses one up. Null when none is left. */
	AARThrownBottle* Throw(const FVector& Target);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

	void UpdatePreview();

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "1"))
	int32 MaxCount = 3;

	/** Launch speed (cm/s). The arc to a target is the lower one at this speed; farther targets get a 45-degree throw. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "1"))
	float ThrowSpeed = 1500.f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float AimTraceDistance = 5000.f;

	/** Release point in the owner's frame (cm: forward, right, up from its center); the right hand at UARGA_Throw's release time, measured in PIE. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	FVector ReleaseOffset = FVector(40.f, 30.f, 65.f);

	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	TSubclassOf<AARThrownBottle> BottleClass;

	/** Mesh of the arc dots and the landing marker (engine sphere by default). */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Preview")
	TObjectPtr<UStaticMesh> PreviewMesh;

	/** How far ahead the preview looks (s) and its step between dots (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Preview", meta = (ClampMin = "0.1"))
	float PreviewSeconds = 2.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw|Preview", meta = (ClampMin = "0.01"))
	float PreviewStepSeconds = 0.05f;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Preview;

	int32 Count = 0;
	bool bAiming = false;
	FVector PendingTarget = FVector::ZeroVector;
};
