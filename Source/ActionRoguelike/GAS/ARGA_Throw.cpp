// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_Throw.h"

#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "GAS/ARGameplayTags.h"
#include "Throw/ARThrowComponent.h"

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
}

bool UARGA_Throw::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	const UARThrowComponent* Thrower = FindThrower(ActorInfo);
	return Thrower && Thrower->GetCount() > 0 && Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

void UARGA_Throw::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	const UARThrowComponent* Thrower = FindThrower(ActorInfo);
	if (!Thrower || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	Target = Thrower->GetPendingTarget();
	bReleased = false;

	if (ThrowMontage)
	{
		UAbilityTask_PlayMontageAndWait* MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, ThrowMontage);
		MontageTask->OnCompleted.AddDynamic(this, &UARGA_Throw::OnMontageDone);
		MontageTask->OnBlendOut.AddDynamic(this, &UARGA_Throw::OnMontageDone);
		MontageTask->OnInterrupted.AddDynamic(this, &UARGA_Throw::OnMontageDone);
		MontageTask->OnCancelled.AddDynamic(this, &UARGA_Throw::OnMontageDone);
		MontageTask->ReadyForActivation();
	}

	UAbilityTask_WaitDelay* ReleaseTask = UAbilityTask_WaitDelay::WaitDelay(this, ReleaseDelaySeconds);
	ReleaseTask->OnFinish.AddDynamic(this, &UARGA_Throw::OnRelease);
	ReleaseTask->ReadyForActivation();
}

void UARGA_Throw::OnRelease()
{
	if (UARThrowComponent* Thrower = FindThrower(CurrentActorInfo))
	{
		Thrower->Throw(Target);
	}
	bReleased = true;
	if (!ThrowMontage)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
	}
}

void UARGA_Throw::OnMontageDone()
{
	// A montage cut before the release frame throws nothing.
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, !bReleased);
}
