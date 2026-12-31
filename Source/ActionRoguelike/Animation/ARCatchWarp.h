// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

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

private:
	FVector Velocity = FVector::ZeroVector;
	float Seconds = 0.f;
};
