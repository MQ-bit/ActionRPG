// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "ARGE_StunGunCooldown.generated.h"

/** The stun gun recharges: grants Cooldown.StunGun for the SetByCaller seconds Data.Cooldown. */
UCLASS()
class ACTIONROGUELIKE_API UARGE_StunGunCooldown : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UARGE_StunGunCooldown();
};
