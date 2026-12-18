// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ARThrowStyle.generated.h"

class UAnimMontage;

/**
 * One way to launch a pulled prop (a one-hand push, a two-hand shove): its animation and where and when the prop leaves the body.
 * UARThrowComponent holds the equipped one; UARGA_Throw plays it. The class defaults (the one-hand push's timing, no animation) stand in
 * while none is equipped.
 */
UCLASS(BlueprintType)
class ACTIONROGUELIKE_API UARThrowStyle : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Upper-body throw (UpperBody slot); the legs keep the locomotion. Without it the prop leaves with no animation. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	TObjectPtr<UAnimMontage> UpperBodyMontage;

	/** Same clip on a full-body slot for a thrower standing still (see UARGA_Throw). Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	TObjectPtr<UAnimMontage> StandingMontage;

	/** Seconds from the start of the throw to the prop leaving: the clip's release frame. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float ReleaseDelaySeconds = 0.2f;

	/** Where the held prop hovers and leaves, in the owner's frame (cm: forward, right, up from its center); the hands at the release. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	FVector ReleaseOffset = FVector(69.f, -3.f, 58.f);
};
