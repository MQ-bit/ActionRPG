// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_LedgeHang.h"

#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Character/ARParkourIKComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Core/ARLedgeHang.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARAbilityTask_ParkourMove.h"
#include "GAS/ARGameplayTags.h"
#include "Misc/PackageName.h"
#include "MotionWarpingComponent.h"
#include "RootMotionModifier_SkewWarp.h"

namespace
{
	const FName WarpTargetName(TEXT("LedgeHang"));
	constexpr float BlendSeconds = 0.2f;
	constexpr float MoveWithoutClipSeconds = 0.6f;
	const FName HandBone[2] = {TEXT("hand_l"), TEXT("hand_r")};
	/** When each hand leaves the edge in the climb clip (s), and how long the hand takes to let go of its spot. */
	constexpr float HandLeavesEdge[2] = {0.35f, 0.25f};
	constexpr float HandRampSeconds = 0.1f;
	/** Ground speed (cm/s) from which the body counts as moving. */
	constexpr float MovingSpeed = 50.f;
}

UARGA_LedgeHang::UARGA_LedgeHang()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	SetAssetTags(FGameplayTagContainer(TAG_Ability_LedgeHang.GetTag()));
	ActivationOwnedTags.AddTag(TAG_State_Hanging.GetTag());
	ActivationOwnedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Attacking.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Throwing.GetTag());

	// Checked first: the clips are git-ignored, and a missing one must not log an error in a fresh clone.
	const auto LoadClip = [](const TCHAR* Package)
	{
		return FPackageName::DoesPackageExist(Package) ? LoadObject<UAnimSequenceBase>(nullptr, Package) : nullptr;
	};
	static UAnimSequenceBase* const Grab = LoadClip(TEXT("/Game/Parkour/LedgeHang/A_LedgeHang_Grab"));
	static UAnimSequenceBase* const Hang = LoadClip(TEXT("/Game/Parkour/LedgeHang/A_LedgeHang_Idle"));
	static UAnimSequenceBase* const Climb = LoadClip(TEXT("/Game/Parkour/LedgeHang/A_LedgeHang_Climb"));
	GrabAnim = Grab;
	HangAnim = Hang;
	ClimbAnim = Climb;
}

ACharacter* UARGA_LedgeHang::GetCharacter() const
{
	return Cast<ACharacter>(GetAvatarActorFromActorInfo());
}

bool UARGA_LedgeHang::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	const ACharacter* Character = ActorInfo ? Cast<ACharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	FARHangLedge Found;
	return Character && Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags)
		&& ARParkourProbe::FindHangLedge(*Character, Reach, Found);
}

void UARGA_LedgeHang::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* /*TriggerEventData*/)
{
	const ACharacter* Character = GetCharacter();
	if (!Character || !ARParkourProbe::FindHangLedge(*Character, Reach, Ledge) || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	Grab();
}

void UARGA_LedgeHang::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	ACharacter* Character = GetCharacter();
	if (Character && Phase != EPhase::None)
	{
		Phase = EPhase::None;
		Character->GetCapsuleComponent()->IgnoreComponentWhenMoving(Ledge.Component.Get(), false);
		if (UMotionWarpingComponent* Warping = Character->FindComponentByClass<UMotionWarpingComponent>())
		{
			Warping->RemoveWarpTarget(WarpTargetName);
		}
		if (UARParkourIKComponent* IK = Character->FindComponentByClass<UARParkourIKComponent>())
		{
			IK->End();
		}
		UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		if (Movement->MovementMode == MOVE_Flying)
		{
			Movement->SetMovementMode(MOVE_Falling);
			Movement->Velocity = -Ledge.Inward * ReleaseSpeed;
		}
	}
	ClipTask = nullptr;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UARGA_LedgeHang::Grab()
{
	ACharacter* Character = GetCharacter();
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const float StartTime = Movement->IsFalling() ? GrabStartInAir : Movement->Velocity.Size2D() > MovingSpeed ? GrabTakeoffTime : 0.f;

	Phase = EPhase::Grabbing;
	Character->GetCapsuleComponent()->IgnoreComponentWhenMoving(Ledge.Component.Get(), true);
	Movement->SetMovementMode(MOVE_Flying);
	Movement->StopMovementImmediately();

	if (UAnimMontage* Montage = PlayClip(GrabAnim, StartTime))
	{
		// Not before the feet leave the floor: they would slide.
		WarpFeetTo(ARLedgeHang::HangFeet(Ledge.Edge, Ledge.Inward), Montage, FMath::Max(StartTime, GrabTakeoffTime), GrabContactTime);
		return;
	}
	MoveWithoutClip(Ledge.HangCenter);
}

void UARGA_LedgeHang::Hang()
{
	Phase = EPhase::Hanging;
	UCharacterMovementComponent* Movement = GetCharacter()->GetCharacterMovement();
	// The move without a clip ends walking.
	Movement->SetMovementMode(MOVE_Flying);
	Movement->StopMovementImmediately();
	if (UAnimMontage* Montage = PlayClip(HangAnim))
	{
		const FName Section = Montage->GetSectionName(0);
		CurrentActorInfo->GetAnimInstance()->Montage_SetNextSection(Section, Section, Montage);
	}
}

void UARGA_LedgeHang::ClimbUp()
{
	const ACharacter* Character = GetCharacter();
	if (Phase != EPhase::Hanging || !Character || !ARParkourProbe::ClimbPathClear(*Character, Ledge))
	{
		return;
	}
	Phase = EPhase::Climbing;
	if (UAnimMontage* Montage = PlayClip(ClimbAnim))
	{
		const FVector Feet = Ledge.StandCenter - FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		WarpFeetTo(Feet, Montage, 0.f, Montage->GetPlayLength() - BlendSeconds);
		BeginClimbIK(Montage);
		return;
	}
	MoveWithoutClip(Ledge.StandCenter);
}

void UARGA_LedgeHang::BeginClimbIK(UAnimMontage* Montage)
{
	const ACharacter* Character = GetCharacter();
	UARParkourIKComponent* IK = Character->FindComponentByClass<UARParkourIKComponent>();
	if (!IK)
	{
		return;
	}
	IK->SetLedge(Ledge.Component.Get(), Ledge.Inward);
	IK->SetPullFeetToWall(false);
	// Keeping the legs out pushes the whole body back, and the hands with it.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		IK->SetHand(Side, Character->GetMesh()->GetSocketLocation(HandBone[Side]), -HandRampSeconds, HandLeavesEdge[Side]);
	}
	IK->Begin(Montage, HandRampSeconds, true);
}

void UARGA_LedgeHang::FinishClimb()
{
	GetCharacter()->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	if (AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(GetCharacter()))
	{
		Player->ReportParkourNoise(true);
	}
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UARGA_LedgeHang::LetGo()
{
	if (Phase == EPhase::Hanging)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
	}
}

void UARGA_LedgeHang::OnMoveDone()
{
	if (Phase == EPhase::Grabbing)
	{
		Hang();
	}
	else if (Phase == EPhase::Climbing)
	{
		FinishClimb();
	}
}

void UARGA_LedgeHang::OnMoveBroken()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}

UAnimMontage* UARGA_LedgeHang::PlayClip(UAnimSequenceBase* Clip, float StartTime)
{
	UAnimInstance* Anim = CurrentActorInfo->GetAnimInstance();
	UAnimMontage* Montage = Clip && Anim ? UAnimMontage::CreateSlotAnimationAsDynamicMontage(Clip, TEXT("DefaultSlot"), BlendSeconds, BlendSeconds) : nullptr;
	if (!Montage)
	{
		return nullptr;
	}
	if (ClipTask)
	{
		// Ended first: it would take the next clip for an interruption.
		ClipTask->EndTask();
	}
	ClipTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, 1.f, NAME_None, true, 1.f, StartTime);
	ClipTask->ReadyForActivation();
	if (!Anim->Montage_IsPlaying(Montage))
	{
		ClipTask->EndTask();
		ClipTask = nullptr;
		return nullptr;
	}
	// Bound after the start: a clip that cannot play cancels at once, which would end the ability instead of moving without it.
	ClipTask->OnBlendOut.AddDynamic(this, &UARGA_LedgeHang::OnMoveDone);
	ClipTask->OnInterrupted.AddDynamic(this, &UARGA_LedgeHang::OnMoveBroken);
	ClipTask->OnCancelled.AddDynamic(this, &UARGA_LedgeHang::OnMoveBroken);
	return Montage;
}

void UARGA_LedgeHang::WarpFeetTo(const FVector& Feet, UAnimMontage* Montage, float StartTime, float EndTime)
{
	UMotionWarpingComponent* Warping = GetCharacter()->FindComponentByClass<UMotionWarpingComponent>();
	if (!Warping)
	{
		return;
	}
	Warping->AddOrUpdateWarpTargetFromLocationAndRotation(WarpTargetName, Feet, Ledge.Inward.Rotation());
	URootMotionModifier_SkewWarp::AddRootMotionModifierSkewWarp(Warping, Montage, StartTime, EndTime, WarpTargetName,
		EWarpPointAnimProvider::None, FTransform::Identity, NAME_None, true, false, true);
}

void UARGA_LedgeHang::MoveWithoutClip(const FVector& Center)
{
	UARAbilityTask_ParkourMove* Move = UARAbilityTask_ParkourMove::ParkourMove(this, Center, Center.Z, MoveWithoutClipSeconds);
	Move->OnFinished.AddDynamic(this, &UARGA_LedgeHang::OnMoveDone);
	Move->OnBlocked.AddDynamic(this, &UARGA_LedgeHang::OnMoveBroken);
	Move->ReadyForActivation();
}
