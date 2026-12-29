// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpringArmComponent.h"
#include "ARCameraBoomComponent.generated.h"

/**
 * Spring arm that eases the camera in front of a wall and back out; the engine's own does both in one frame. A turning view looks
 * ahead and starts early, so the camera still never enters the wall. A wall that comes up without a turn stops it at once.
 */
UCLASS()
class UARCameraBoomComponent : public USpringArmComponent
{
	GENERATED_BODY()

protected:
	virtual void UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime) override;
	virtual FVector BlendLocations(const FVector& DesiredArmLocation, const FVector& TraceHitLocation, bool bHitSomething, float DeltaTime) override;

	/** How far ahead (s) a turning view looks for walls. The camera takes this long to move in front of one; 0 moves it at once. */
	UPROPERTY(EditDefaultsOnly, Category = "CameraCollision", meta = (ClampMin = "0"))
	float WallLookAheadSeconds = 0.25f;

	/** Smoothing time (s) of the way back out when the wall is gone; 0 moves the camera at once. */
	UPROPERTY(EditDefaultsOnly, Category = "CameraCollision", meta = (ClampMin = "0"))
	float WallEaseOutSeconds = 0.12f;

private:
	/** How long (cm) the arm may be to be short enough in time for the walls the view is turning to. */
	double GetLengthForWallsAhead(const FVector& Arm, float DeltaTime) const;

	/** Pivot to camera without walls, in the last frame; zero after a frame without a collision test. */
	FVector LastArm = FVector::ZeroVector;
	FQuat LastView = FQuat::Identity;
	double Length = 0.0;
	double LengthRate = 0.0;
};
