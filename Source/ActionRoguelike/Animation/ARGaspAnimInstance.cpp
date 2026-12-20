// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARGaspAnimInstance.h"

#include "Animation/AnimClassInterface.h"
#include "BoneControllers/AnimNode_StrideWarping.h"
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

void UARGaspAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	const IAnimClassInterface* AnimClass = IAnimClassInterface::GetFromClass(GetClass());
	if (!AnimClass)
	{
		return;
	}
	// Set on the nodes of this instance, so the plugin's graph asset stays as it is.
	for (const FStructProperty* NodeProperty : AnimClass->GetAnimNodeProperties())
	{
		if (NodeProperty->Struct->IsChildOf(FAnimNode_StrideWarping::StaticStruct()))
		{
			FInputClampConstants& Scale = NodeProperty->ContainerPtrToValuePtr<FAnimNode_StrideWarping>(this)->StrideScaleModifier;
			Scale.bClampResult = true;
			Scale.ClampMin = 0.f;
			Scale.ClampMax = MaxStrideScale;
		}
	}
}

void UARGaspAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);
	// The plugin never writes this field, so the struct default is its value outside the aim.
	CharacterInfo.MaxTurnInPlaceAngle = RotationMode == RotationTags::Aim ? AimTurnInPlaceAngle : FCharacterInfo().MaxTurnInPlaceAngle;

	// A takeoff clip still plants its push-off foot after the capsule has left the ground; a locked foot would be pinned in mid-air.
	const UARGaspAnimInstance* Authored = GetDefault<UARGaspAnimInstance>(GetClass());
	const bool bInAir = MovementMode == MovementModeTags::InAir;
	PlantSettings_Default.LockType = bInAir ? EFootPlacementLockType::Unlocked : Authored->PlantSettings_Default.LockType;
	PlantSettings_Stops.LockType = bInAir ? EFootPlacementLockType::Unlocked : Authored->PlantSettings_Stops.LockType;

	const bool bPivotClip = BlendStack.DatabaseTags.Contains(AnimNames.PivotsTag);
	PlantSettings_Default.UnplantRadius = bPivotClip ? PivotUnplantRadius : Authored->PlantSettings_Default.UnplantRadius;
}
