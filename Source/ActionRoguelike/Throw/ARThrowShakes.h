// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "ARThrowShakes.generated.h"

/** The camera kicks up once as a throw lets go. */
UCLASS()
class ACTIONROGUELIKE_API UARThrowReleaseShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UARThrowReleaseShake(const FObjectInitializer& ObjectInitializer);
};

/** A thrown prop hits an enemy: a short, heavy shake. */
UCLASS()
class ACTIONROGUELIKE_API UARThrowEnemyHitShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UARThrowEnemyHitShake(const FObjectInitializer& ObjectInitializer);
};

/** A thrown prop breaks on a wall or the floor: a weak shake. */
UCLASS()
class ACTIONROGUELIKE_API UARThrowSurfaceHitShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UARThrowSurfaceHitShake(const FObjectInitializer& ObjectInitializer);
};
