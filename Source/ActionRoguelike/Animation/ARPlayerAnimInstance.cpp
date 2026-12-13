// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARPlayerAnimInstance.h"

#include "GameFramework/Character.h"

void UARPlayerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const ACharacter* Character = Cast<ACharacter>(TryGetPawnOwner());
	// A vault from a crouch stands the capsule up at once: the crouch pose stays under the montage until it has fully blended in, so the
	// body rises with the clip instead of snapping to a standing pose first.
	const FAnimMontageInstance* Montage = GetActiveMontageInstance();
	bIsCrouching = (Character && Character->bIsCrouched) || (bIsCrouching && Montage && Montage->IsActive() && Montage->GetWeight() < 1.f);
}
