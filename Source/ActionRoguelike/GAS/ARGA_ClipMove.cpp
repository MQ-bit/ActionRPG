// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_ClipMove.h"

#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GAS/ARAbilityTask_ParkourMove.h"
#include "MotionWarpingComponent.h"
#include "RootMotionModifier_SkewWarp.h"
#include "TimerManager.h"

namespace
{
	constexpr float MoveWithoutClipSeconds = 0.6f;
	/** A free hand comes up from below the hips: a shorter blend throws it. */
	constexpr float HandBackSeconds = 0.5f;
}

ACharacter* UARGA_ClipMove::GetCharacter() const
{
	return Cast<ACharacter>(GetAvatarActorFromActorInfo());
}

UAnimMontage* UARGA_ClipMove::PlayClip(UAnimSequenceBase* Clip, float StartTime, float BlendIn, float BlendOutTrigger, float Rate, EMontageBlendMode BlendInMode)
{
	UAnimInstance* Anim = CurrentActorInfo->GetAnimInstance();
	BlendIn = FMath::Max(BlendIn, static_cast<float>(HandBackTime - GetWorld()->GetTimeSeconds()));
	UAnimMontage* Montage = Clip && Anim
		? UAnimMontage::CreateSlotAnimationAsDynamicMontage(Clip, TEXT("DefaultSlot"), BlendIn, BlendSeconds, 1.f, 1, BlendOutTrigger) : nullptr;
	if (!Montage)
	{
		return nullptr;
	}
	Montage->BlendModeIn = BlendInMode;
	if (ClipTask)
	{
		// Ended first: it would take the next clip for an interruption.
		ClipTask->EndTask();
	}
	ClipTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, Rate, NAME_None, true, 1.f, StartTime);
	ClipTask->ReadyForActivation();
	if (!Anim->Montage_IsPlaying(Montage))
	{
		ClipTask->EndTask();
		ClipTask = nullptr;
		return nullptr;
	}
	// Bound after the start: a clip that cannot play cancels at once, which would end the ability instead of moving without it.
	ClipTask->OnBlendOut.AddDynamic(this, &UARGA_ClipMove::HandleClipDone);
	ClipTask->OnInterrupted.AddDynamic(this, &UARGA_ClipMove::HandleClipBroken);
	ClipTask->OnCancelled.AddDynamic(this, &UARGA_ClipMove::HandleClipBroken);
	return Montage;
}

void UARGA_ClipMove::PlayLoop(UAnimSequenceBase* Clip, float BlendIn)
{
	if (UAnimMontage* Montage = PlayClip(Clip, 0.f, BlendIn))
	{
		const FName Section = Montage->GetSectionName(0);
		CurrentActorInfo->GetAnimInstance()->Montage_SetNextSection(Section, Section, Montage);
	}
}

TOptional<float> UARGA_ClipMove::GetClipTime() const
{
	const UAnimInstance* Anim = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
	const UAnimMontage* Clip = GetCurrentMontage();
	return Anim && Clip ? Anim->Montage_GetPosition(Clip) : TOptional<float>();
}

void UARGA_ClipMove::PlayOnAt(float Rate, float Seconds)
{
	const auto SetRate = [this, Rate, Clip = MakeWeakObjectPtr(GetCurrentMontage())]
	{
		UAnimInstance* Anim = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
		if (Anim && Clip.IsValid() && Clip == GetCurrentMontage())
		{
			Anim->Montage_SetPlayRate(Clip.Get(), Rate);
		}
	};
	FTimerHandle Timer;
	GetWorld()->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(this, SetRate), Seconds, false);
}

void UARGA_ClipMove::WarpFeetTo(FName TargetName, const FVector& Feet, const FVector& Facing, UAnimMontage* Montage, float StartTime, float EndTime)
{
	UMotionWarpingComponent* Warping = GetCharacter()->FindComponentByClass<UMotionWarpingComponent>();
	if (!Warping)
	{
		return;
	}
	Warping->AddOrUpdateWarpTargetFromLocationAndRotation(TargetName, Feet, Facing.Rotation());
	URootMotionModifier_SkewWarp::AddRootMotionModifierSkewWarp(Warping, Montage, StartTime, EndTime, TargetName,
		EWarpPointAnimProvider::None, FTransform::Identity, NAME_None, true, false, true);
}

void UARGA_ClipMove::MoveWithoutClip(const FVector& Center, const FVector& Facing)
{
	if (ClipTask)
	{
		// The end of the clip before is not the end of this move.
		ClipTask->EndTask();
		ClipTask = nullptr;
	}
	GetCharacter()->SetActorRotation(Facing.Rotation());
	UARAbilityTask_ParkourMove* Move = UARAbilityTask_ParkourMove::ParkourMove(this, Center, Center.Z, MoveWithoutClipSeconds);
	Move->OnFinished.AddDynamic(this, &UARGA_ClipMove::HandleClipDone);
	Move->OnBlocked.AddDynamic(this, &UARGA_ClipMove::HandleClipBroken);
	Move->ReadyForActivation();
}

void UARGA_ClipMove::NotePush(int32 Side)
{
	if (Side != PushSide || GetPushedSeconds() <= 0.0)
	{
		PushSide = Side;
		PushStartTime = GetWorld()->GetTimeSeconds();
	}
	LastPushTime = GetWorld()->GetTimeSeconds();
}

double UARGA_ClipMove::GetPushedSeconds() const
{
	const UWorld* World = GetWorld();
	const double Now = World->GetTimeSeconds();
	return Now - LastPushTime <= World->GetDeltaSeconds() * 1.5 ? FMath::Max(Now - PushStartTime, UE_DOUBLE_SMALL_NUMBER) : 0.0;
}

void UARGA_ClipMove::KeepHandFree()
{
	HandBackTime = GetWorld()->GetTimeSeconds() + HandBackSeconds;
}

void UARGA_ClipMove::HandleClipDone()
{
	OnMoveDone();
}

void UARGA_ClipMove::HandleClipBroken()
{
	OnMoveBroken();
}

void UARGA_ClipMove::OnMoveBroken()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}
