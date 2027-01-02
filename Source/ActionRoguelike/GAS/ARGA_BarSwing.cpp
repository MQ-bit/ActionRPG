// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_BarSwing.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/ARCatchWarp.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARGameplayTags.h"
#include "MotionWarpingComponent.h"
#include "TimerManager.h"

namespace
{
	const FName BarTargetName(TEXT("SwingBar"));
	/** Every clip goes on for so long (s) under the next one, in the same pose. */
	constexpr float BarChainSeconds = 0.1f;
	constexpr float FlightBlendOutSeconds = 0.3f;
	constexpr float LandBlendSeconds = 0.15f;
	/** Farther than this (cm) from where the catch ends, something held the body up. */
	constexpr double OffBarCm = 40.0;
	/** A bar is not caught again for so long (s) after the hands let go of it. */
	constexpr double SameBarSeconds = 0.8;
	/** How far a jump may end up from where it started (cm): ahead, aside, up and down. */
	const FVector BarSearch(450.0, 120.0, 350.0);
	/** A cm/s off in speed counts this much of a cm off in place. */
	constexpr double SpeedShare = 0.1;
	/** Farther off than this (cm, with the speed's share) the body swings on until it fits: it would be snatched back. */
	constexpr double MaxSwingOff = 40.0;
	constexpr float BarFrameSeconds = 1.f / 30.f;

	FVector BarFeetOf(const ACharacter& Character)
	{
		return Character.GetActorLocation() - FVector::UpVector * Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	}

	double GravityOf(const ACharacter& Character)
	{
		return -Character.GetCharacterMovement()->GetGravityZ();
	}

	FVector2D SeenAlong(const FVector& Forward, const FVector& Way)
	{
		return FVector2D(FVector::DotProduct(Way, Forward), Way.Z);
	}
}

UARGA_BarSwing::UARGA_BarSwing()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	SetAssetTags(FGameplayTagContainer(TAG_Ability_BarSwing.GetTag()));
	ActivationOwnedTags.AddTag(TAG_State_BarSwing.GetTag());
	ActivationOwnedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Attacking.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Throwing.GetTag());
}

bool UARGA_BarSwing::FindBar(const ACharacter& Character, const FVector& Feet, const FVector& Velocity, FARSwingBar& OutBar, ARBarSwing::FCatch& OutCatch) const
{
	const FVector Forward = Character.GetActorForwardVector().GetSafeNormal2D();
	TOptional<double> Soonest;
	for (const FARSwingBar& Found : ARParkourProbe::FindSwingBars(Character, Feet + Forward * BarSearch.X * 0.5, Forward, FVector(BarSearch.X * 0.5 + 50.0, BarSearch.Y, BarSearch.Z)))
	{
		if (Found.Component == Bar.Component && Character.GetWorld()->TimeSince(OffBarTime) < SameBarSeconds)
		{
			continue;
		}
		const FVector2D Speed = SeenAlong(Found.Forward, Velocity);
		const TOptional<ARBarSwing::FCatch> Catch = ARBarSwing::FindCatch(SeenAlong(Found.Forward, Feet - Found.Middle), Speed, GravityOf(Character), ARBarSwing::CatchesAt(Speed.X));
		if (Catch && (!Soonest || Catch->Seconds < *Soonest))
		{
			Soonest = Catch->Seconds;
			OutBar = Found;
			OutCatch = *Catch;
		}
	}
	return Soonest.IsSet();
}

bool UARGA_BarSwing::FindCatch(const ACharacter& Character, FARSwingBar& OutBar, ARBarSwing::FCatch& OutCatch) const
{
	if (!Character.GetCharacterMovement()->IsFalling() || !FindBar(Character, BarFeetOf(Character), Character.GetVelocity(), OutBar, OutCatch) || OutCatch.Seconds > ARBarSwing::ReachSeconds)
	{
		return false;
	}
	const FVector Middle = OutBar.Middle + FVector::UpVector * Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const auto BodyAt = [&](const FVector2D& Place) { return Middle + OutBar.Forward * Place.X + FVector::UpVector * Place.Y; };
	return ARParkourProbe::BodyPathClear(Character, {BodyAt(OutCatch.Place.Feet), BodyAt(ARBarSwing::HangFeet), BodyAt(ARBarSwing::ReleaseFeet)});
}

bool UARGA_BarSwing::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	const ACharacter* Character = ActorInfo ? Cast<ACharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	FARSwingBar Found;
	ARBarSwing::FCatch Catch;
	return Character && Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags) && FindCatch(*Character, Found, Catch);
}

void UARGA_BarSwing::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* /*TriggerEventData*/)
{
	ACharacter* Character = GetCharacter();
	FARSwingBar Found;
	ARBarSwing::FCatch Catch;
	if (!Character || !FindCatch(*Character, Found, Catch) || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	Bar = Found;
	bPressed = false;
	const USkeletalMeshComponent* Mesh = Character->GetMesh();
	const FVector LeftAhead = Mesh->GetSocketLocation(TEXT("foot_l")) - Mesh->GetSocketLocation(TEXT("foot_r"));
	Side = FVector::DotProduct(LeftAhead, Bar.Forward) >= 0.0 ? 0 : 1;
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const bool bSwings = Seen(Movement->Velocity).X >= ARBarSwing::SwingSpeed;
	Phase = bSwings ? EPhase::CatchingSwing : EPhase::CatchingStill;
	Movement->SetMovementMode(MOVE_Flying);

	const float Seconds = Catch.Seconds;
	const float StartTime = FMath::Max(Catch.Place.Time - Seconds, 0.f);
	UAnimMontage* Montage = PlayClip(bSwings ? Clips[Side].Catch : Clips[Side].CatchStill, StartTime, FMath::Min(BlendSeconds, Seconds), BarChainSeconds, (Catch.Place.Time - StartTime) / Seconds);
	if (!Montage)
	{
		MoveWithoutClip(CenterAt(ARBarSwing::HangFeet), Bar.Forward);
		return;
	}
	PlayOnAt(1.f, Seconds);
	CarryTo(Catch.Place.Feet, Montage, StartTime, Catch.Place.Time, Seconds);
}

void UARGA_BarSwing::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	const ACharacter* Character = GetCharacter();
	if (Character && Phase != EPhase::None)
	{
		Phase = EPhase::None;
		OffBarTime = GetWorld()->GetTimeSeconds();
		if (UMotionWarpingComponent* Warping = Character->FindComponentByClass<UMotionWarpingComponent>())
		{
			Warping->RemoveWarpTarget(BarTargetName);
		}
		UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		if (Movement->MovementMode == MOVE_Flying)
		{
			Movement->SetMovementMode(MOVE_Falling);
		}
	}
	ClipTask = nullptr;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

FVector UARGA_BarSwing::At(const FVector2D& Place) const
{
	return Bar.Middle + Bar.Forward * Place.X + FVector::UpVector * Place.Y;
}

FVector UARGA_BarSwing::CenterAt(const FVector2D& Place) const
{
	return At(Place) + FVector::UpVector * GetCharacter()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
}

FVector2D UARGA_BarSwing::Seen(const FVector& Way) const
{
	return SeenAlong(Bar.Forward, Way);
}

bool UARGA_BarSwing::IsAhead(double RunUp) const
{
	const ACharacter* Character = GetCharacter();
	const double Speed = Character ? Character->GetVelocity().Size2D() : 0.0;
	if (!Character || Speed < ARBarSwing::SwingSpeed || !Character->GetCharacterMovement()->IsMovingOnGround())
	{
		return false;
	}
	constexpr double Step = 20.0;
	const FVector Forward = Character->GetVelocity().GetSafeNormal2D();
	const FVector Jump = Forward * Speed + FVector::UpVector * Character->GetCharacterMovement()->JumpZVelocity;
	FARSwingBar Found;
	ARBarSwing::FCatch Catch;
	for (double Along = 0.0; Along <= RunUp; Along += Step)
	{
		if (FindBar(*Character, BarFeetOf(*Character) + Forward * Along, Jump, Found, Catch))
		{
			return Along > 0.0 && ARParkourProbe::FloorAhead(*Character, Along);
		}
	}
	return false;
}

void UARGA_BarSwing::SwingOn()
{
	NotePush(1);
	if (Phase == EPhase::Settling || Phase == EPhase::Hanging)
	{
		if (const TOptional<float> Start = PickSwingStart())
		{
			StartRelease(Clips[Side].SwingOff, *Start);
		}
	}
}

void UARGA_BarSwing::Leap()
{
	bPressed = true;
	SwingOn();
	if (Phase == EPhase::Settling)
	{
		GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UARGA_BarSwing::Leap);
	}
}

void UARGA_BarSwing::LetGo()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UARGA_BarSwing::Hang()
{
	Phase = EPhase::Hanging;
	GetCharacter()->GetCharacterMovement()->StopMovementImmediately();
	PlayLoop(Clips[Side].Hang, BarChainSeconds);
}

void UARGA_BarSwing::StartRelease(UAnimSequenceBase* Clip, float StartTime)
{
	// Out of the middle of a swing the poses only match about.
	const float BlendIn = Phase == EPhase::CatchingSwing ? BarChainSeconds : BlendSeconds;
	Phase = EPhase::Releasing;
	if (!PlayOnBar(Clip, StartTime, BlendIn, ARBarSwing::ReleaseFeet))
	{
		MoveWithoutClip(CenterAt(ARBarSwing::ReleaseFeet), Bar.Forward);
	}
}

void UARGA_BarSwing::CarryTo(const FVector2D& Feet, UAnimMontage* Montage, float StartTime, float EndTime, float Seconds)
{
	const ACharacter* Character = GetCharacter();
	WarpFeetTo(BarTargetName, At(Feet), Bar.Forward, Montage, StartTime, EndTime);
	if (UMotionWarpingComponent* Warping = Character->FindComponentByClass<UMotionWarpingComponent>())
	{
		UARCatchWarp::Add(*Warping, *Montage, StartTime, EndTime, BarTargetName, Character->GetVelocity(), Seconds);
	}
}

bool UARGA_BarSwing::PlayOnBar(UAnimSequenceBase* Clip, float StartTime, float BlendIn, const FVector2D& EndFeet)
{
	UAnimMontage* Montage = PlayClip(Clip, StartTime, BlendIn, BarChainSeconds);
	if (Montage)
	{
		const float Joined = StartTime + BlendIn;
		CarryTo(EndFeet - Travel(*Clip, Joined, Clip->GetPlayLength() - BarChainSeconds), Montage, StartTime, Joined, BlendIn);
	}
	return Montage != nullptr;
}

FVector2D UARGA_BarSwing::Travel(const UAnimSequenceBase& Clip, float From, float To) const
{
	const FVector Way = GetCharacter()->GetBaseRotationOffset().RotateVector(UMotionWarpingUtilities::ExtractRootMotionFromAnimation(&Clip, From, To).GetTranslation());
	return FVector2D(Way.X, Way.Z);
}

TOptional<float> UARGA_BarSwing::PickSwingStart() const
{
	const UAnimSequenceBase* Clip = Clips[Side].SwingOff;
	const ACharacter& Character = *GetCharacter();
	if (!Clip || Phase == EPhase::Hanging)
	{
		return 0.f;
	}
	const float End = Clip->GetPlayLength() - BarChainSeconds;
	const FVector2D Place = Seen(BarFeetOf(Character) - Bar.Middle);
	const FVector2D Speed = Seen(Character.GetVelocity());
	double BestOff = MaxSwingOff;
	TOptional<float> Best;
	for (float Time = 0.f; Time < End - BlendSeconds; Time += BarFrameSeconds)
	{
		const double Off = FVector2D::Distance(ARBarSwing::ReleaseFeet - Travel(*Clip, Time, End), Place) + SpeedShare * FVector2D::Distance(Travel(*Clip, Time, Time + BarFrameSeconds) / BarFrameSeconds, Speed);
		if (Off < BestOff)
		{
			BestOff = Off;
			Best = Time;
		}
	}
	return Best;
}

FVector2D UARGA_BarSwing::GetReleaseVelocity() const
{
	const ACharacter& Character = *GetCharacter();
	TOptional<FVector2D> Velocity;
	double Nearest = UE_BIG_NUMBER;
	for (const FARSwingBar& Next : ARParkourProbe::FindSwingBars(Character, Bar.Middle + Bar.Forward * BarSearch.X, Bar.Forward, BarSearch))
	{
		const FVector2D Way = Seen(Next.Middle - Bar.Middle);
		const TOptional<FVector2D> There = Next.Component == Bar.Component ? TOptional<FVector2D>() : ARBarSwing::ReleaseTo(Way, GravityOf(Character));
		if (There && Way.X < Nearest)
		{
			Nearest = Way.X;
			Velocity = There;
		}
	}
	return Velocity.Get(ARBarSwing::ReleaseVelocity);
}

void UARGA_BarSwing::Release()
{
	ACharacter* Character = GetCharacter();
	const FVector2D Velocity = GetReleaseVelocity();
	LetGo();
	Character->GetCharacterMovement()->Velocity = Bar.Forward * Velocity.X + FVector::UpVector * Velocity.Y;
	UAnimInstance* Anim = CurrentActorInfo->GetAnimInstance();
	FlightMontage = Anim && Clips[Side].Flight ? Anim->PlaySlotAnimationAsDynamicMontage(Clips[Side].Flight, TEXT("DefaultSlot"), BarChainSeconds, FlightBlendOutSeconds) : nullptr;
	Character->LandedDelegate.AddUniqueDynamic(this, &UARGA_BarSwing::HandleLanded);
}

void UARGA_BarSwing::HandleLanded(const FHitResult& /*Hit*/)
{
	ACharacter* Character = GetCharacter();
	UAnimInstance* Anim = Character ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (Anim && FlightMontage.IsValid())
	{
		Anim->Montage_Stop(LandBlendSeconds, FlightMontage.Get());
	}
	if (Character)
	{
		Character->LandedDelegate.RemoveDynamic(this, &UARGA_BarSwing::HandleLanded);
	}
}

void UARGA_BarSwing::OnMoveDone()
{
	// The move without a clip ends walking.
	GetCharacter()->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	if (Phase == EPhase::Releasing)
	{
		Release();
		return;
	}
	if (Phase == EPhase::Settling)
	{
		Hang();
		return;
	}
	if (FVector::Dist(BarFeetOf(*GetCharacter()), At(ARBarSwing::HangFeet)) > OffBarCm)
	{
		OnMoveBroken();
		return;
	}
	const bool bGoesOn = bPressed || GetPushedSeconds() > 0.0;
	const bool bSwings = Phase == EPhase::CatchingSwing;
	if (bGoesOn)
	{
		StartRelease(bSwings ? Clips[Side].Release : Clips[Side].SwingOff, 0.f);
	}
	else if (bSwings && PlayOnBar(Clips[Side].Settle, 0.f, BarChainSeconds, ARBarSwing::HangFeet))
	{
		Phase = EPhase::Settling;
	}
	else
	{
		Hang();
	}
}
