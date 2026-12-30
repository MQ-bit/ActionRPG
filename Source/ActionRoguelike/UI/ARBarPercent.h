// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace ARBar
{
	/** Fill of a bar, 0..1. A missing or zero Max reads as empty. */
	inline float Percent(float Value, float Max)
	{
		return Max > 0.f ? FMath::Clamp(Value / Max, 0.f, 1.f) : 0.f;
	}
}
