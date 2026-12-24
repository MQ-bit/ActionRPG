// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_StunGun.h"

#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "AbilitySystemComponent.h"
#include "AI/AREnemyAIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARGE_StunGunCooldown.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Perception/AISense_Damage.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Distance (cm) from a torso bone to the skin. */
	constexpr double BoneToSkin = 12.0;
}

UARGA_StunGun::UARGA_StunGun()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	// A press during the follow-through of the last shot starts the next aim.
	bRetriggerInstancedAbility = true;

	SetAssetTags(FGameplayTagContainer(TAG_Ability_StunGun.GetTag()));
	ActivationOwnedTags.AddTag(TAG_State_GunAiming.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Attacking.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Throwing.GetTag());

	CooldownGameplayEffectClass = UARGE_StunGunCooldown::StaticClass();

	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> Fire(TEXT("/Game/Animations/StunGun/A_StunGun_Fire.A_StunGun_Fire"));
	FireAnim = Fire.Object;
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> Bolt(TEXT("/Game/VFX/StunGun/NS_StunGun_Bolt.NS_StunGun_Bolt"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> Sparks(TEXT("/Game/VFX/StunGun/NS_StunGun_Sparks.NS_StunGun_Sparks"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Zap(TEXT("/Game/Audio/StunGun/S_StunGun_Fire.S_StunGun_Fire"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Ready(TEXT("/Game/Audio/StunGun/S_StunGun_Ready.S_StunGun_Ready"));
	BoltEffect = Bolt.Object;
	HitEffect = Sparks.Object;
	FireSound = Zap.Object;
	ReadySound = Ready.Object;
}

void UARGA_StunGun::OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	Super::OnGiveAbility(ActorInfo, Spec);
	// Not a timer: the ability's timers are cleared when it ends, long before the recharge does.
	ActorInfo->AbilitySystemComponent->RegisterGameplayTagEvent(TAG_Cooldown_StunGun.GetTag(), EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &UARGA_StunGun::OnCooldownChanged);
}

void UARGA_StunGun::ActivateAbility(const FGameplayAbilitySpecHandle /*Handle*/, const FGameplayAbilityActorInfo* /*ActorInfo*/,
	const FGameplayAbilityActivationInfo /*ActivationInfo*/, const FGameplayEventData* /*TriggerEventData*/)
{
	PressTime = GetWorld()->GetTimeSeconds();
	bTriggerReleased = false;
}

bool UARGA_StunGun::CheckCooldown(const FGameplayAbilitySpecHandle /*Handle*/, const FGameplayAbilityActorInfo* /*ActorInfo*/,
	FGameplayTagContainer* /*OptionalRelevantTags*/) const
{
	return true;
}

bool UARGA_StunGun::IsCharged() const
{
	return Super::CheckCooldown(CurrentSpecHandle, CurrentActorInfo);
}

void UARGA_StunGun::ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	const FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(Handle, ActorInfo, ActivationInfo, CooldownGameplayEffectClass);
	if (Spec.IsValid())
	{
		Spec.Data->SetSetByCallerMagnitude(TAG_Data_Cooldown.GetTag(), RechargeSeconds);
		ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, Spec);
	}
}

void UARGA_StunGun::ReleaseTrigger()
{
	if (!IsActive() || bTriggerReleased)
	{
		return;
	}
	bTriggerReleased = true;
	const float SecondsUntilRaised = RaiseSeconds - static_cast<float>(GetWorld()->GetTimeSeconds() - PressTime);
	if (SecondsUntilRaised <= 0.f)
	{
		Shoot();
		return;
	}
	UAbilityTask_WaitDelay* RaiseTask = UAbilityTask_WaitDelay::WaitDelay(this, SecondsUntilRaised);
	RaiseTask->OnFinish.AddDynamic(this, &UARGA_StunGun::Shoot);
	RaiseTask->ReadyForActivation();
}

void UARGA_StunGun::Shoot()
{
	if (!IsCharged() || !CommitAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo))
	{
		EndAim();
		return;
	}

	AARPlayerCharacter* Shooter = Cast<AARPlayerCharacter>(GetAvatarActorFromActorInfo());
	UAnimInstance* Anim = CurrentActorInfo->GetAnimInstance();
	if (FireAnim && Anim)
	{
		// Does not stop the pistol hold: the arms would drop while it blends back in.
		UAnimMontage* Recoil = UAnimMontage::CreateSlotAnimationAsDynamicMontage(FireAnim, TEXT("UpperBody"), 0.05f, 0.15f);
		Anim->Montage_Play(Recoil, 1.f, EMontagePlayReturnType::MontageLength, 0.f, false);
	}
	if (Shooter)
	{
		Shooter->ReportNoise(NoiseRadius);
	}

	FHitResult Hit;
	if (AARCharacterBase* Victim = TraceShot(Hit))
	{
		const EARStunShot Effect = EffectOn(Victim, Hit);
		if (Effect == EARStunShot::KnockOut)
		{
			Victim->KnockOut(KnockOutSeconds);
		}
		else if (Effect == EARStunShot::Stagger)
		{
			Victim->Stagger(FVector::ZeroVector, StaggerSeconds);
		}
		// The amount is only the stimulus strength here: the shot takes no health.
		UAISense_Damage::ReportDamageEvent(GetWorld(), Victim, Shooter, 1.f, Hit.TraceStart, Hit.ImpactPoint);
	}
	if (Shooter)
	{
		PlayShotEffects(Shooter->GetMuzzleLocation(), Hit);
	}

	UAbilityTask_WaitDelay* FollowThrough = UAbilityTask_WaitDelay::WaitDelay(this, FollowThroughSeconds);
	FollowThrough->OnFinish.AddDynamic(this, &UARGA_StunGun::EndAim);
	FollowThrough->ReadyForActivation();
}

EARStunShot UARGA_StunGun::EffectOn(const AARCharacterBase* Victim, const FHitResult& Hit)
{
	if (!Victim || Victim->IsKnockedOut())
	{
		return EARStunShot::NoEffect;
	}
	const AAREnemyAIController* Brain = Cast<AAREnemyAIController>(Victim->GetController());
	return Brain && Brain->CanBeSurprisedFrom(Hit.TraceStart) ? EARStunShot::KnockOut : EARStunShot::Stagger;
}

EARStunShot UARGA_StunGun::PredictShot() const
{
	FHitResult Hit;
	const AARCharacterBase* Victim = TraceShot(Hit);
	return EffectOn(Victim, Hit);
}

void UARGA_StunGun::PlayShotEffects(const FVector& Muzzle, const FHitResult& Hit)
{
	FVector End = Hit.TraceEnd;
	if (Hit.bBlockingHit)
	{
		End = Hit.ImpactPoint;
		const ACharacter* Body = Cast<ACharacter>(Hit.GetActor());
		FVector Bone;
		// The capsule is wider than the body: the bolt would end in the air in front of it.
		if (Body && !Body->GetMesh()->FindClosestBone(End, &Bone, 0.f, true).IsNone())
		{
			End = Bone - (Bone - Muzzle).GetSafeNormal() * BoneToSkin;
		}
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, HitEffect, End, Hit.ImpactNormal.Rotation());
	}
	const FVector Bolt = End - Muzzle;
	// Activated by hand: the length must be set before the bolt's first frame.
	if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, BoltEffect, Muzzle, Bolt.Rotation(), FVector::OneVector, true, false))
	{
		Effect->SetVariableVec3(TEXT("User.BeamEnd"), FVector(Bolt.Size(), 0.0, 0.0));
		Effect->Activate();
	}
	UGameplayStatics::PlaySoundAtLocation(this, FireSound, Muzzle, 1.f, FMath::FRandRange(0.95f, 1.05f));
}

void UARGA_StunGun::OnCooldownChanged(const FGameplayTag /*Tag*/, int32 Count)
{
	const AActor* Shooter = GetAvatarActorFromActorInfo();
	if (Shooter && Count == 0)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ReadySound, Shooter->GetActorLocation(), 0.5f);
	}
}

void UARGA_StunGun::EndAim()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

AARCharacterBase* UARGA_StunGun::TraceShot(FHitResult& OutHit) const
{
	const APawn* Shooter = Cast<APawn>(GetAvatarActorFromActorInfo());
	const UWorld* World = GetWorld();
	if (!Shooter || !World)
	{
		return nullptr;
	}

	const FVector Shoulder = Shooter->GetActorLocation() + FVector(0.f, 0.f, ShoulderHeight);
	FVector ViewLocation = Shoulder;
	FRotator ViewRotation = Shooter->GetActorRotation();
	if (const AController* Controller = Shooter->GetController())
	{
		Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
	}
	const FVector ViewDirection = ViewRotation.Vector();
	// From beside the shooter on, so something between the camera and the shooter's back is not what is aimed at.
	const FVector AimStart = ViewLocation + ViewDirection * FMath::Max(0.0, (Shoulder - ViewLocation) | ViewDirection);
	const FVector AimEnd = AimStart + ViewDirection * Range;

	// The channel thrown props fly on: an enemy's mesh has no collision, its capsule blocks this one, and triggers do not.
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARStunGun), false, Shooter);
	FHitResult Aim;
	const bool bAimed = World->LineTraceSingleByChannel(Aim, AimStart, AimEnd, ECC_WorldDynamic, Params);
	const FVector ShotDirection = ((bAimed ? Aim.ImpactPoint : AimEnd) - Shoulder).GetSafeNormal(UE_SMALL_NUMBER, ViewDirection);
	World->SweepSingleByChannel(OutHit, Shoulder, Shoulder + ShotDirection * Range, FQuat::Identity, ECC_WorldDynamic,
		FCollisionShape::MakeSphere(ShotRadius), Params);

	AARCharacterBase* Victim = Cast<AARCharacterBase>(OutHit.GetActor());
	return Victim && FGenericTeamId::GetAttitude(Shooter, Victim) == ETeamAttitude::Hostile ? Victim : nullptr;
}
