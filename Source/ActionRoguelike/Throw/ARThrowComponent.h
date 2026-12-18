// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ARThrowComponent.generated.h"

class AARThrowable;
class UInstancedStaticMeshComponent;
class UStaticMesh;

/**
 * Pulls a nearby AARThrowable to the owner's hand, aims it and launches it. While aiming it draws the arc to the point under the camera
 * as a row of small spheres. It ticks only while it holds a prop or aims. The launch uses ARThrow::LaunchToward from GetReleaseLocation,
 * so the preview and the launched prop share one path. The launch itself runs in UARGA_Throw, which reads the target from GetPendingTarget.
 */
UCLASS(ClassGroup = (AR), meta = (BlueprintSpawnableComponent))
class ACTIONROGUELIKE_API UARThrowComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UARThrowComponent();

	/** Takes the nearest resting throwable within PullRange that the owner can see; it then flies to the hand. False when there is none. */
	bool GrabNearest();

	/** A held throwable goes back to where it lay. */
	void DropHeld();

	AARThrowable* GetHeld() const { return Held; }

	void StartAim();
	void StopAim();
	bool IsAiming() const { return bAiming; }

	/** Point under the camera's center (a trace of AimTraceDistance), or the trace end when it hits nothing. */
	FVector GetAimTarget() const;

	/** Where a held prop hovers and leaves the owner: ReleaseOffset in the owner's frame (the hand at the throw clip's release). */
	FVector GetReleaseLocation() const;
	FVector GetLaunchVelocity(const FVector& Target) const;

	void SetPendingTarget(const FVector& Target) { PendingTarget = Target; }
	const FVector& GetPendingTarget() const { return PendingTarget; }

	/** Launches the held throwable at Target from GetReleaseLocation. Null when nothing is held. */
	AARThrowable* Throw(const FVector& Target);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

	void UpdatePreview();
	void UpdateTickEnabled();

	/** How far (cm) from the owner a throwable can be pulled. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float PullRange = 1200.f;

	/** How fast a pulled throwable closes on the hand (FMath::VInterpTo speed). */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.1"))
	float PullInterpSpeed = 12.f;

	/** Launch speed (cm/s). The arc to a target is the lower one at this speed; farther targets get a 45-degree throw. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "1"))
	float ThrowSpeed = 1500.f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float AimTraceDistance = 5000.f;

	/** Release point in the owner's frame (cm: forward, right, up from its center); just ahead of the left palm at UARGA_Throw's release time (PIE: wrist 5-6 cm behind). */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	FVector ReleaseOffset = FVector(69.f, -3.f, 58.f);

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

	UPROPERTY(Transient)
	TObjectPtr<AARThrowable> Held;

	bool bAiming = false;
	FVector PendingTarget = FVector::ZeroVector;
};
