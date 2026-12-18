// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARGaspAnimInstance.h"

#include "Types/TagTypes.h"

float UARGaspAnimInstance::GetMatchingBlendTimeWithLanding() const
{
	// The plugin forces a new search on this frame (mode changed), so it is the one that picks the land clip.
	const bool bJustLanded = MovementMode == MovementModeTags::Grounded && PreviousMovementMode == MovementModeTags::InAir;
	return bJustLanded ? LandingBlendTime : GetMatchingBlendTime();
}

EOffsetRootBoneMode UARGaspAnimInstance::GetOffsetRootRotationModeWithAimLock() const
{
	if (IsSlotActive(AnimNames.AnimationSlotName))
	{
		return EOffsetRootBoneMode::Release;
	}
	const float YawDifference = FRotator::NormalizeAxis(CharacterInfo.ActorTransform.Rotator().Yaw - CharacterInfo.RootTransform.Rotator().Yaw);
	return !IsMoving() && RotationMode == RotationTags::Aim && FMath::Abs(YawDifference) >= AimMaxLegLag
		? EOffsetRootBoneMode::LockOffsetAndConsumeAnimation
		: EOffsetRootBoneMode::Accumulate;
}

float UARGaspAnimInstance::GetOffsetRootMaxRotationError() const
{
	return RotationMode == RotationTags::Aim ? AimMaxLegLag : -1.f;
}

void UARGaspAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);
	// The plugin never writes this field, so the struct default is its value outside the aim.
	CharacterInfo.MaxTurnInPlaceAngle = RotationMode == RotationTags::Aim ? AimTurnInPlaceAngle : FCharacterInfo().MaxTurnInPlaceAngle;
}
