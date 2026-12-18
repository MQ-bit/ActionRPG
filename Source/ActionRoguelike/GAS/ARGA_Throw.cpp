// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_Throw.h"

#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "GAS/ARGameplayTags.h"
#include "Throw/ARThrowComponent.h"
#include "Throw/ARThrowStyle.h"

namespace
{
	UARThrowComponent* FindThrower(const FGameplayAbilityActorInfo* ActorInfo)
	{
		const AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
		return Avatar ? Avatar->FindComponentByClass<UARThrowComponent>() : nullptr;
	}
}

UARGA_Throw::UARGA_Throw()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	SetAssetTags(FGameplayTagContainer(TAG_Ability_Throw.GetTag()));
	ActivationOwnedTags.AddTag(TAG_State_Throwing.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Attacking.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Dead.GetTag());

	EnergyCost = 25.f;
}

bool UARGA_Throw::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	const UARThrowComponent* Thrower = FindThrower(ActorInfo);
	return Thrower && Thrower->GetHeld() && Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

void UARGA_Throw::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	const UARThrowComponent* Thrower = FindThrower(ActorInfo);
	if (!Thrower || !CommitCheck(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	Target = Thrower->GetPendingTarget();
	bReleased = false;
	PlayingMontage = nullptr;
	ActiveStyle = Thrower->GetStyle();

	UAnimInstance* Anim = ActorInfo->GetAnimInstance();
	if (ActiveStyle->UpperBodyMontage && Anim)
	{
		const bool bStanding = ActiveStyle->StandingMontage && IsStandingStill();
		UAnimMontage* Montage = bStanding ? ActiveStyle->StandingMontage.Get() : ActiveStyle->UpperBodyMontage.Get();
		if (Anim->Montage_Play(Montage) > 0.f)
		{
			WatchMontage(*Anim, Montage);
			if (bStanding)
			{
				GetWorld()->GetTimerManager().SetTimer(StandingLegsTimer, FTimerDelegate::CreateUObject(this, &UARGA_Throw::UpdateStandingLegs),
					1.f / 60.f, true);
			}
		}
	}

	UAbilityTask_WaitDelay* ReleaseTask = UAbilityTask_WaitDelay::WaitDelay(this, ActiveStyle->ReleaseDelaySeconds);
	ReleaseTask->OnFinish.AddDynamic(this, &UARGA_Throw::OnRelease);
	ReleaseTask->ReadyForActivation();
}

void UARGA_Throw::OnRelease()
{
	UARThrowComponent* Thrower = FindThrower(CurrentActorInfo);
	if (Thrower && Thrower->GetHeld())
	{
		CommitExecute(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo);
		Thrower->Throw(Target);
	}
	bReleased = true;
	if (!PlayingMontage)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
	}
}

void UARGA_Throw::WatchMontage(UAnimInstance& Anim, UAnimMontage* Montage)
{
	PlayingMontage = Montage;
	FOnMontageBlendingOutStarted OnBlendOut;
	OnBlendOut.BindUObject(this, &UARGA_Throw::OnMontageBlendingOut, ++MontagePlaybackId);
	Anim.Montage_SetBlendingOutDelegate(OnBlendOut, Montage);
}

void UARGA_Throw::OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 PlaybackId)
{
	// Blend-out events are queued: one from a montage handed off, or from an earlier activation of this instance, is stale.
	if (PlaybackId != MontagePlaybackId)
	{
		return;
	}
	PlayingMontage = nullptr;
	// A montage cut before the release frame throws nothing.
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, !bReleased);
}

void UARGA_Throw::OnAvatarSet(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	Super::OnAvatarSet(ActorInfo, Spec);
	// The ActorInfo passed here, not CurrentActorInfo: it may not be set yet. A style already equipped (a new avatar) stays.
	UARThrowComponent* Thrower = FindThrower(ActorInfo);
	if (Thrower && Thrower->GetStyle() == GetDefault<UARThrowStyle>() && Styles.Num() > 0)
	{
		Thrower->SetStyle(Styles[0]);
	}
}

bool UARGA_Throw::EquipStyle(int32 Index)
{
	// Mid-aim or mid-throw the montage is fixed but the hover and release points read the component's style: a swap now would split them.
	UARThrowComponent* Thrower = FindThrower(CurrentActorInfo);
	if (IsActive() || !Thrower || Thrower->IsAiming() || !Styles.IsValidIndex(Index) || !Styles[Index])
	{
		return false;
	}
	Thrower->SetStyle(Styles[Index]);
	return true;
}

bool UARGA_Throw::IsStandingStill() const
{
	const ACharacter* Character = CurrentActorInfo ? Cast<ACharacter>(CurrentActorInfo->AvatarActor.Get()) : nullptr;
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	return Movement && Movement->IsMovingOnGround() && !Character->bIsCrouched && Movement->GetCurrentAcceleration().IsNearlyZero()
		&& Movement->Velocity.SizeSquared2D() <= FMath::Square(StandingMaxSpeed);
}

void UARGA_Throw::UpdateStandingLegs()
{
	if (IsStandingStill())
	{
		return;
	}
	GetWorld()->GetTimerManager().ClearTimer(StandingLegsTimer);
	UAnimInstance* Anim = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
	UAnimMontage* Standing = ActiveStyle ? ActiveStyle->StandingMontage.Get() : nullptr;
	if (!Anim || !Standing || PlayingMontage != Standing)
	{
		return;
	}
	// Same pose on the upper body from this frame; only the legs blend back to the locomotion. Stopped first: a play over an active
	// montage of the same slot group would cut it at the new montage's blend-in time.
	UAnimMontage* UpperBody = ActiveStyle->UpperBodyMontage;
	const float Position = Anim->Montage_GetPosition(Standing);
	PlayingMontage = nullptr;
	Anim->Montage_Stop(LegsBlendOutSeconds, Standing);
	if (Anim->Montage_PlayWithBlendSettings(UpperBody, FMontageBlendSettings(0.f), 1.f, EMontagePlayReturnType::MontageLength, Position) > 0.f)
	{
		WatchMontage(*Anim, UpperBody);
	}
	else if (bReleased)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
	}
}

void UARGA_Throw::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	GetWorld()->GetTimerManager().ClearTimer(StandingLegsTimer);
	++MontagePlaybackId;
	// Ended from outside (cancel, death) while the throw still plays: stop it; a normal end comes at its blend out.
	UAnimInstance* Anim = ActorInfo ? ActorInfo->GetAnimInstance() : nullptr;
	if (UAnimMontage* Montage = PlayingMontage.Get(); Montage && Anim && Anim->Montage_IsActive(Montage))
	{
		PlayingMontage = nullptr;
		Anim->Montage_Stop(Montage->BlendOut.GetBlendTime(), Montage);
	}
	PlayingMontage = nullptr;
	// Still held here means the release never came (cut montage, death).
	if (UARThrowComponent* Thrower = FindThrower(ActorInfo))
	{
		Thrower->DropHeld();
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
