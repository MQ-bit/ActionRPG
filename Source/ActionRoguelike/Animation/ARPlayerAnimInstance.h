// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimExecutionContext.h"
#include "Animation/AnimNodeReference.h"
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

	/** Where the walk/run blend space starts (0-1) when its state is entered next; back to 0 a moment later. */
	UPROPERTY(BlueprintReadOnly, Category = "Movement")
	float LocomotionStartPosition = 0.f;

	/** A move handing the character back mid-stride: the run cycle starts at Phase instead of 0, so the feet go on in step. */
	void SetLocomotionStartPosition(float Phase);

	/** The walk/run blend space node's Become Relevant function: moves its play time to LocomotionStartPosition. */
	UFUNCTION(BlueprintCallable, Category = "Movement", meta = (BlueprintThreadSafe))
	void OnWalkRunBecomeRelevant(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

private:
	double LocomotionStartSetTime = 0.0;
};
