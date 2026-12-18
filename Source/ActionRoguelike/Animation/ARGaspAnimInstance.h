// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/GASPAnimInstance.h"
#include "ARGaspAnimInstance.generated.h"

/**
 * Parent of the GASP locomotion anim blueprint (ABP_GASP_Character in /Game/GASP_Manny). Adds only what the plugin's anim
 * instance does not let us tune; the plugin itself stays untouched.
 */
UCLASS()
class ACTIONROGUELIKE_API UARGaspAnimInstance : public UGASPAnimInstance
{
	GENERATED_BODY()

public:
	/** The motion matching blend time: the plugin's GetMatchingBlendTime, except LandingBlendTime on the frame the character lands. */
	UFUNCTION(BlueprintPure, Category = "BlendStack", meta = (BlueprintThreadSafe))
	float GetMatchingBlendTimeWithLanding() const;

	/** The plugin's GetOffsetRootRotationMode, but a standing aim locks the legs' lag at AimRootLockAngle instead of 90 degrees. */
	UFUNCTION(BlueprintPure, Category = "RootOffset", meta = (BlueprintThreadSafe))
	EOffsetRootBoneMode GetOffsetRootRotationModeWithAimLock() const;

protected:
	/**
	 * How far the legs may lag the aim while standing before they are dragged along. The upper body covers the rest, so a fast camera
	 * turn twisted the waist past 100 degrees at 90. Keep it above FCharacterInfo::MaxTurnInPlaceAngle, or the legs never turn in place.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "RootOffset", meta = (ClampMin = 0, ClampMax = 90, Units = "deg"))
	float AimRootLockAngle = 60.f;

	/** Blend into the landing pick. The plugin's 0.2 s lets the legs scissor when the land clip leads with the other foot. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BlendStack", meta = (ClampMin = 0, Units = "s"))
	float LandingBlendTime = 0.35f;
};
