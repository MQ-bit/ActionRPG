// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "ARGE_Energy.generated.h"

/** Instant Energy change. Magnitude comes from the SetByCaller tag Data.Energy (negative = spend). */
UCLASS()
class ACTIONROGUELIKE_API UARGE_EnergyChange : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UARGE_EnergyChange();
};

/** Adds the SetByCaller amount Data.Energy to Energy every PeriodSeconds until it is removed. */
UCLASS()
class ACTIONROGUELIKE_API UARGE_EnergyRegen : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UARGE_EnergyRegen();

	static constexpr float PeriodSeconds = 0.1f;
};
