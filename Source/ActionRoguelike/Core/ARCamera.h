// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Camera rules, kept free of engine objects so tests can check them. */
namespace ARCamera
{
	/** A body this close to the camera (cm) is hidden: the near plane would cut through it. */
	constexpr float HideBodyBelowCm = 60.f;

	/** It shows again only past this distance, so a camera resting near the limit does not flicker the body. */
	constexpr float ShowBodyAboveCm = 75.f;

	inline bool ShouldHideBody(float CameraDistance, bool bHiddenNow)
	{
		return bHiddenNow ? CameraDistance < ShowBodyAboveCm : CameraDistance < HideBodyBelowCm;
	}
}
