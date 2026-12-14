// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Ground speed rules as plain numbers (cm/s), so they can be unit tested without a world. */
namespace ARMovement
{
	/** Sprint while it is held and allowed, else walk while that is held, else jog. Sprint wins when both are held. */
	inline float GroundSpeed(bool bWalkHeld, bool bSprintHeld, bool bSprintAllowed, float WalkSpeed, float JogSpeed, float SprintSpeed)
	{
		if (bSprintHeld && bSprintAllowed)
		{
			return SprintSpeed;
		}
		return bWalkHeld ? WalkSpeed : JogSpeed;
	}

	/** The crouch press slides from a sprint on the ground at MinSpeed (cm/s) or faster: the slide clip starts from a run. */
	inline bool CanStartSlide(bool bSprinting, bool bOnGround, float GroundSpeed, float MinSpeed)
	{
		return bSprinting && bOnGround && GroundSpeed >= MinSpeed;
	}

	/** Below this ground speed (cm/s) the character counts as standing still for the crouch animations. */
	constexpr float CrouchStillMaxSpeed = 10.f;

	/** The sit-down and stand-up clips are made in place: a moving character only blends between the poses. */
	inline bool ShouldPlayCrouchTransition(float GroundSpeed, bool bBusy)
	{
		return !bBusy && GroundSpeed < CrouchStillMaxSpeed;
	}

	/** Index of the idle break to play: any of Count, never Last again when there is a choice. Roll is any non-negative random number. -1 with none. */
	inline int32 PickIdleBreak(int32 Count, int32 Last, int32 Roll)
	{
		if (Count <= 0)
		{
			return INDEX_NONE;
		}
		if (Count == 1 || Last < 0 || Last >= Count)
		{
			return Roll % Count;
		}
		const int32 Index = Roll % (Count - 1);
		return Index >= Last ? Index + 1 : Index;
	}

	/** Seconds of crouched stillness before the next idle break; Alpha in 0..1 picks the point in MinSeconds..MaxSeconds. */
	inline float IdleBreakDelay(float MinSeconds, float MaxSeconds, float Alpha)
	{
		return FMath::Lerp(MinSeconds, FMath::Max(MinSeconds, MaxSeconds), FMath::Clamp(Alpha, 0.f, 1.f));
	}
}
