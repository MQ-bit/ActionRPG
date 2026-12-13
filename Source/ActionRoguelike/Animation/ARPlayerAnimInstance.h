// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "ARPlayerAnimInstance.generated.h"

/**
 * Parent of the locomotion anim blueprint (ABP_Unarmed). It computes the state the graph switches on, so the graph holds only
 * blend nodes that read these values.
 */
UCLASS()
class ACTIONROGUELIKE_API UARPlayerAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** The owning character is crouched (ACharacter::bIsCrouched), or was until a montage that is still blending in started: the graph blends to the crouch blend space. */
	UPROPERTY(BlueprintReadOnly, Category = "Movement")
	bool bIsCrouching = false;

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
};
