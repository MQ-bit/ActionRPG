// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Core/ARWallKick.h"
#include "CoreMinimal.h"
#include "RootMotionModifier_SkewWarp.h"
#include "ARCatchWarp.generated.h"

class UMotionWarpingComponent;

/** Skew warp for a body that flies: the way to the target starts at the body's own speed and ends at the clip's (ADR-78). */
UCLASS()
class ACTIONROGUELIKE_API UARCatchWarp : public URootMotionModifier_SkewWarp
{
	GENERATED_BODY()

public:
	/** Warps Animation from StartTime to EndTime (clip time), which plays in Seconds. A window that a clip has itself is taken over. */
	static UARCatchWarp* Add(UMotionWarpingComponent& Warping, const UAnimSequenceBase& Animation, float StartTime, float EndTime, FName TargetName,
		const FVector& Velocity, float Seconds);

	virtual FTransform ProcessRootMotion(const FTransform& InRootMotion, float DeltaSeconds) override;

protected:
	void Warp(UMotionWarpingComponent& Warping, const UAnimSequenceBase& InAnimation, float InStartTime, float InEndTime, FName TargetName);
	/** Where the body is at Share (0 to 1) of the way. */
	virtual FVector GetPosition(const FVector& From, const FVector& To, const FVector& EndVelocity, double Share) const;

private:
	FVector Velocity = FVector::ZeroVector;
	float Seconds = 0.f;
};

/** The way over a kick at the wall (ARWallKick). */
UCLASS()
class ACTIONROGUELIKE_API UARWallKickWarp : public UARCatchWarp
{
	GENERATED_BODY()

public:
	/** Warps Animation from StartTime to EndTime (clip time), which plays in Path.Seconds. */
	static void Add(UMotionWarpingComponent& Warping, const UAnimSequenceBase& Animation, float StartTime, float EndTime, FName TargetName, const ARWallKick::FPath& Path);

protected:
	virtual FVector GetPosition(const FVector& From, const FVector& To, const FVector& EndVelocity, double Share) const override;

private:
	ARWallKick::FPath Path;
};
