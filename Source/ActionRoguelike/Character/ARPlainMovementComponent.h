// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/GASPCharacterMovementComponent.h"
#include "ARPlainMovementComponent.generated.h"

/**
 * The GASP movement component with its gait rules and retuned defaults switched off: MaxWalkSpeed, RotationRate, the rotation flags
 * and the engine's default tuning stay as on a plain UCharacterMovementComponent. AGASPCharacter requires a UGASPCharacterMovementComponent, so characters
 * that do not use GASP locomotion (enemies) take this one.
 */
UCLASS()
class ACTIONROGUELIKE_API UARPlainMovementComponent : public UGASPCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UARPlainMovementComponent();

protected:
	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;
	virtual void PhysWalking(float DeltaTime, int32 Iterations) override;
	virtual void PhysNavWalking(float DeltaTime, int32 Iterations) override;
	virtual void UpdateRotationMode() override {}
};
