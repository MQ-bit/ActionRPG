// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARPlayerAnimInstance.h"

#include "BlendSpacePlayerLibrary.h"
#include "GameFramework/Character.h"

void UARPlayerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const ACharacter* Character = Cast<ACharacter>(TryGetPawnOwner());
	// A vault from a crouch stands the capsule up at once: the crouch pose stays under the montage until it has fully blended in, so the
	// body rises with the clip instead of snapping to a standing pose first.
	const FAnimMontageInstance* Montage = GetActiveMontageInstance();
	bIsCrouching = (Character && Character->bIsCrouched) || (bIsCrouching && Montage && Montage->IsActive() && Montage->GetWeight() < 1.f);

	// The state is entered within a few frames of the hand-back; a later start from idle must begin the cycle at 0 again.
	if (LocomotionStartPosition > 0.f && GetWorld() && GetWorld()->GetTimeSeconds() - LocomotionStartSetTime > 0.3)
	{
		LocomotionStartPosition = 0.f;
	}
}

void UARPlayerAnimInstance::SetLocomotionStartPosition(float Phase)
{
	LocomotionStartPosition = Phase;
	LocomotionStartSetTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
}

void UARPlayerAnimInstance::OnWalkRunBecomeRelevant(const FAnimUpdateContext& Context, const FAnimNodeReference& Node)
{
	// Become Relevant runs after the node has reset its play time to Start Position, so this wins.
	if (LocomotionStartPosition > 0.f)
	{
		EAnimNodeReferenceConversionResult Result;
		const FBlendSpacePlayerReference Player = UBlendSpacePlayerLibrary::ConvertToBlendSpacePlayer(Node, Result);
		if (Result == EAnimNodeReferenceConversionResult::Succeeded)
		{
			UBlendSpacePlayerLibrary::SetAccumulatedTime(Player, LocomotionStartPosition);
		}
	}
}
