// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpringArmComponent.h"
#include "ARCameraBoomComponent.generated.h"

/**
 * Spring arm that eases the camera in front of a wall and back out; the engine's own does both in one frame. It looks ahead along
 * the view's turn and the body's movement and starts early, so the camera still never enters the wall. Something as thin as a
 * pillar may hide the body for a moment and does not move the camera.
 */
UCLASS()
class UARCameraBoomComponent : public USpringArmComponent
{
	GENERATED_BODY()

protected:
	virtual void UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime) override;
	virtual FVector BlendLocations(const FVector& DesiredArmLocation, const FVector& TraceHitLocation, bool bHitSomething, float DeltaTime) override;

	/** How far ahead (s) the view's turn and the body's movement are checked for walls. The camera takes this long to move in front of one; 0 moves it at once. */
	UPROPERTY(EditDefaultsOnly, Category = "CameraCollision", meta = (ClampMin = "0"))
	float WallLookAheadSeconds = 0.25f;

	/** Smoothing time (s) of the way back out when the wall is gone; 0 moves the camera at once. */
	UPROPERTY(EditDefaultsOnly, Category = "CameraCollision", meta = (ClampMin = "0"))
	float WallEaseOutSeconds = 0.12f;

	/** Obstacles up to this wide (cm) may stand between camera and body for ThinObstacleSeconds; 0 treats them like walls. */
	UPROPERTY(EditDefaultsOnly, Category = "CameraCollision", meta = (ClampMin = "0"))
	float ThinObstacleWidth = 60.f;

	/** Longer than a crouched walk needs to pass a pillar. After that the camera comes in front of it. */
	UPROPERTY(EditDefaultsOnly, Category = "CameraCollision", meta = (ClampMin = "0"))
	float ThinObstacleSeconds = 0.6f;

private:
	/** How long (cm) the arm may be to be short enough in time for the walls that view and body are heading for. */
	double GetLengthForWallsAhead(const FVector& Arm, float DeltaTime) const;

	/** Which part of the way the owner's body can go before something stops it. */
	double GetFreeShare(const FVector& Way) const;

	/** What blocks the arm is narrow and not right in front of the camera. */
	bool IsThinObstacle(const FVector& Origin, const FVector& Arm) const;

	bool SweepProbe(const FVector& Start, const FVector& End, FHitResult& Hit) const;

	/** Pivot to camera without walls, in the last frame; zero after a frame without a collision test. */
	FVector LastArm = FVector::ZeroVector;
	FQuat LastView = FQuat::Identity;
	double Length = 0.0;
	double LengthRate = 0.0;
	float BlockedSeconds = 0.f;
	/** The camera is on the far side of a thin obstacle, or on its way through it. */
	bool bBehindThinObstacle = false;
};
