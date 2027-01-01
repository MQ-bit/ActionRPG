// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_HoldWall.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/CapsuleComponent.h"
#include "Core/ARHoldWall.h"
#include "Core/ARLedgeHang.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARGameplayTags.h"
#include "MotionWarpingComponent.h"

namespace
{
	const FName WarpTargetName(TEXT("HoldWall"));
	/** The clips nearly stop at both ends: the next one starts this long (s) before the end, and mixes over that time. */
	constexpr float ChainSeconds = 0.1f;
	constexpr float MoveBlendOutTrigger = 0.02f;
	/** Farther than this (cm) from where a move should end, something held the body up. */
	constexpr double MissedCm = 25.0;
	/** With the floor at most this much (cm) under the capsule, down from the lowest hold lets go. */
	constexpr double DropHeight = 100.0;
	/** From the front of the hold to the body that stands under it (cm). */
	constexpr double StepOffDistance = 31.0;
}

UARGA_HoldWall::UARGA_HoldWall()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	SetAssetTags(FGameplayTagContainer(TAG_Ability_HoldWall.GetTag()));
	ActivationOwnedTags.AddTag(TAG_State_HoldWall.GetTag());
	ActivationOwnedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Attacking.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Throwing.GetTag());
}

bool UARGA_HoldWall::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	const ACharacter* Character = ActorInfo ? Cast<ACharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	FARHangLedge Found;
	return Character && Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags) && FindFirstHold(*Character, Reach, Found);
}

void UARGA_HoldWall::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* /*TriggerEventData*/)
{
	const ACharacter* Character = GetCharacter();
	if (!Character || !FindFirstHold(*Character, Reach, Current) || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	PressedLeap.Reset();
	Phase = EPhase::Moving;
	const bool bInAir = Character->GetCharacterMovement()->IsFalling();
	const FVector Feet = ARHoldWall::HangFeet(Current.Edge, Current.Inward);
	const double Rise = Feet.Z - Character->GetActorLocation().Z + Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	StopInAir();
	PlayMove(Grabs, FVector2D(0.0, bInAir ? ARHoldWall::FirstHoldHighest : Rise), Feet, 1.f, bInAir ? GrabStartInAir : 0.f);
}

void UARGA_HoldWall::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	const ACharacter* Character = GetCharacter();
	if (Character && Phase != EPhase::None)
	{
		Phase = EPhase::None;
		if (UMotionWarpingComponent* Warping = Character->FindComponentByClass<UMotionWarpingComponent>())
		{
			Warping->RemoveWarpTarget(WarpTargetName);
		}
		UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		if (Movement->MovementMode == MOVE_Flying)
		{
			Movement->SetMovementMode(MOVE_Falling);
			Movement->Velocity = -Current.Inward * ReleaseSpeed;
		}
	}
	ClipTask = nullptr;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

bool UARGA_HoldWall::FindFirstHold(const ACharacter& Character, double MaxDistance, FARHangLedge& Out) const
{
	const bool bInAir = Character.GetCharacterMovement()->IsFalling();
	const double Lowest = bInAir ? ARHoldWall::AirHoldLowest : ARHoldWall::FirstHoldLowest;
	const double Highest = bInAir ? ARHoldWall::AirHoldHighest : ARHoldWall::FirstHoldHighest;
	const FVector Forward = Character.GetActorForwardVector().GetSafeNormal2D();
	const FVector Feet = Character.GetActorLocation() - FVector::UpVector * Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Hands = Feet + FVector::UpVector * ARHoldWall::HoldAboveFeet;
	const FVector Extent(MaxDistance * 0.5, ARHoldWall::FirstHoldAside, (Highest - Lowest) * 0.5);

	double Nearest = UE_BIG_NUMBER;
	for (const FARHangLedge& Hold : ARParkourProbe::FindClimbHolds(Character, Feet + Forward * Extent.X + FVector::UpVector * (Lowest + Highest) * 0.5, Forward, Extent))
	{
		const double Height = Hold.Edge.Z - Feet.Z;
		const double Off = FVector::DistSquared(Hold.Edge, Hands + Forward * FVector::DotProduct(Hold.Edge - Hands, Forward));
		if (Height >= Lowest && Height <= Highest && Off < Nearest && ARParkourProbe::BodyPathClear(Character, Hold.HangCenter))
		{
			Nearest = Off;
			Out = Hold;
		}
	}
	return Nearest < UE_BIG_NUMBER;
}

bool UARGA_HoldWall::IsAhead(double RunUp) const
{
	const ACharacter* Character = GetCharacter();
	FARHangLedge Found;
	return Character && Character->GetCharacterMovement()->IsMovingOnGround() && FindFirstHold(*Character, Reach + RunUp, Found);
}

FVector2D UARGA_HoldWall::OffsetTo(const FARHangLedge& Next) const
{
	const FVector Way = Next.Edge - Current.Edge;
	return FVector2D(FVector::DotProduct(Way, ARLedgeHang::Rightward(Current.Inward)), Way.Z);
}

bool UARGA_HoldWall::HasReachedHold() const
{
	const ACharacter* Character = GetCharacter();
	const FVector Feet = Character->GetActorLocation() - FVector::UpVector * Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return FVector::Dist(Feet, ARHoldWall::HangFeet(Current.Edge, Current.Inward)) <= MissedCm;
}

bool UARGA_HoldWall::CanMoveOn() const
{
	return Phase == EPhase::Holding || (Phase == EPhase::Moving && GetClipTime().Get(-1.f) >= MoveOnTime && HasReachedHold());
}

void UARGA_HoldWall::Climb(const FVector2D& Keys)
{
	const FVector2D Way = ARHoldWall::WayOf(Keys, GetCharacter()->GetControlRotation().Vector(), Current.Inward);
	if (Way.IsZero() || PressedLeap || !CanMoveOn() || TakeHold(Way, false))
	{
		return;
	}
	if (Way.Y > ARHoldWall::MostlyUpDown)
	{
		ClimbOntoTop();
	}
	else if (Way.Y < -ARHoldWall::MostlyUpDown)
	{
		StepOff();
	}
}

void UARGA_HoldWall::Leap(const FVector2D& Keys)
{
	const FVector2D Way = ARHoldWall::WayOf(Keys, GetCharacter()->GetControlRotation().Vector(), Current.Inward);
	if (Way.Y < -ARHoldWall::MostlyUpDown)
	{
		LetGo();
		return;
	}
	if (!CanMoveOn())
	{
		PressedLeap = Keys;
		return;
	}
	PressedLeap.Reset();
	if (!TakeHold(Way, true) && !TakeHold(Way, false) && Way.Y > ARHoldWall::MostlyUpDown)
	{
		ClimbOntoTop();
	}
}

void UARGA_HoldWall::LetGo()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

bool UARGA_HoldWall::TakeHold(const FVector2D& Way, bool bLeap)
{
	const ACharacter& Character = *GetCharacter();
	const FVector2D& Farthest = bLeap ? ARHoldWall::LeapReach : ARHoldWall::StepReach;
	const TArray<FARHangLedge> Holds = ARParkourProbe::FindClimbHolds(Character, Current.Edge, Current.Inward, FVector(ARHoldWall::HoldDepth, Farthest.X, Farthest.Y));
	TArray<FVector2D> Offsets;
	for (const FARHangLedge& Hold : Holds)
	{
		Offsets.Add(OffsetTo(Hold));
	}
	const int32 Index = ARHoldWall::PickHold(Offsets, Way, bLeap);
	if (Index == INDEX_NONE || !ARParkourProbe::BodyPathClear(Character, Holds[Index].HangCenter))
	{
		return false;
	}
	Current = Holds[Index];
	Phase = EPhase::Moving;
	PlayMove(bLeap ? Leaps : Steps, Offsets[Index], ARHoldWall::HangFeet(Current.Edge, Current.Inward), bLeap ? 1.f : StepRate);
	return true;
}

void UARGA_HoldWall::ClimbOntoTop()
{
	const ACharacter& Character = *GetCharacter();
	if (ARParkourProbe::FindTopOfHold(Character, Current))
	{
		Phase = EPhase::Leaving;
		PlayMove(TopOuts, FVector2D::ZeroVector, Current.StandCenter - FVector::UpVector * Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), 1.f);
	}
}

void UARGA_HoldWall::StepOff()
{
	const ACharacter& Character = *GetCharacter();
	const FVector Under = Current.Edge - Current.Inward * StepOffDistance;
	FHitResult Floor;
	if (ARParkourProbe::FloorUnder(Character, Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), FVector(Under.X, Under.Y, Character.GetActorLocation().Z), Floor))
	{
		Phase = EPhase::Leaving;
		PlayMove(StepsOff, FVector2D::ZeroVector, Floor.ImpactPoint, 1.f);
	}
	else if (ARParkourProbe::FloorBelow(Character, DropHeight))
	{
		LetGo();
	}
}

void UARGA_HoldWall::StopInAir()
{
	UCharacterMovementComponent* Movement = GetCharacter()->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Flying);
	Movement->StopMovementImmediately();
}

void UARGA_HoldWall::Hold()
{
	Phase = EPhase::Holding;
	StopInAir();
	PlayLoop(HoldAnim, BlendSeconds);
}

void UARGA_HoldWall::PlayMove(const TArray<FARHoldMove>& Moves, const FVector2D& Offset, const FVector& Feet, float Rate, float StartTime)
{
	TArray<FVector2D> Travels;
	for (const FARHoldMove& Move : Moves)
	{
		Travels.Add(Move.Travel);
	}
	LastClip = ARHoldWall::PickClip(Travels, Offset, LastClip);
	const FARHoldMove Move = Moves.IsValidIndex(LastClip) ? Moves[LastClip] : FARHoldMove();
	const bool bLeaves = Phase == EPhase::Leaving;
	if (UAnimMontage* Montage = PlayClip(Move.Clip, StartTime, ClipTask ? ChainSeconds : BlendSeconds, bLeaves ? -1.f : MoveBlendOutTrigger, Rate))
	{
		const float End = Montage->GetPlayLength() - (bLeaves ? BlendSeconds : ChainSeconds);
		MoveOnTime = Move.MoveOn > 0.f ? Move.MoveOn : End;
		WarpFeetTo(WarpTargetName, Feet, Current.Inward, Montage, FMath::Max(StartTime, Move.Leaves), Move.Holds > 0.f ? Move.Holds : End);
		return;
	}
	MoveWithoutClip(bLeaves ? Feet + FVector::UpVector * GetCharacter()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : Current.HangCenter, Current.Inward);
}

void UARGA_HoldWall::OnMoveDone()
{
	if (Phase == EPhase::Leaving)
	{
		GetCharacter()->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		LetGo();
		return;
	}
	if (!HasReachedHold())
	{
		// Held up on the way: the hold is out of reach.
		OnMoveBroken();
		return;
	}
	Hold();
	if (PressedLeap)
	{
		Leap(*PressedLeap);
	}
}
