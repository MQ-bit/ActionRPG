// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARPlayerAnimInstance.h"

#include "GameFramework/Character.h"

void UARPlayerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const ACharacter* Character = Cast<ACharacter>(TryGetPawnOwner());
	bIsCrouching = Character && Character->bIsCrouched;
}
