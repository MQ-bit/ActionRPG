// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_HoldWall.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/ARCatchWarp.h"
#include "Character/ARParkourIKComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/ARHoldWall.h"
#include "Core/ARLedgeHang.h"
#include "Core/ARMoveNeeds.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARGameplayTags.h"
#include "Misc/MemStack.h"
#include "MotionWarpingComponent.h"
#include "TimerManager.h"

namespace
{
	const FName HoldTargetName(TEXT("HoldWall"));
	const FName HipsBone(TEXT("pelvis"));
	const FName TakeOffTargetName(TEXT("HoldWallTakeOff"));
	/** The clips nearly stop at both ends: the next one starts this long (s) before the end, and mixes over that time. */
	constexpr float ChainSeconds = 0.1f;
	constexpr float MoveBlendOutTrigger = 0.02f;
	/** From the hanging to the falling pose: shorter, and the arms drop at once while the hips fall, stop and fall again. */
	constexpr float LetGoBlendSeconds = 0.4f;
	/** A body faster than this (cm/s) comes to the first hold with its own speed. */
	constexpr double MovingGrabSpeed = 50.0;
	/** Farther than this (cm) from where a move should end, something held the body up. */
	constexpr double MissedCm = 25.0;
	/** From the front of the hold to the body that stands under it (cm). */
	constexpr double StepOffDistance = 31.0;

	constexpr float FrameSeconds = 1.f / 30.f;
	/** The run goes over into its clip at least this long (s) before the take-off. */
	constexpr float LastRunUp = 0.1f;
	/** What a clip's approach may be slowed down and sped up to. */
	constexpr double SlowestRunUp = 0.8;
	constexpr double FastestRunUp = 1.35;
	/** A centimetre too far from the take-off counts this much of one that the feet are off: the warp takes it up. */
	constexpr double WayShare = 0.5;

	FVector FeetOf(const ACharacter& Character)
	{
		return Character.GetActorLocation() - FVector::UpVector * Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	}

	double GroundWay(const UAnimSequenceBase& Clip, float From, float To)
	{
		return UMotionWarpingUtilities::ExtractRootMotionFromAnimation(&Clip, From, To).GetTranslation().Size2D();
	}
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
	return Character && Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags)
		&& (FindRunHold(*Character, ARHoldWall::RunFarthest, Found) || FindFirstHold(*Character, Reach, Found));
}

void UARGA_HoldWall::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* /*TriggerEventData*/)
{
	const ACharacter* Character = GetCharacter();
	const TArray<FARHoldMove>* Runs = Character ? FindRunHold(*Character, ARHoldWall::RunFarthest, Current) : nullptr;
	if (!Character || (!Runs && !FindFirstHold(*Character, Reach, Current)) || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	PressedLeap.Reset();
	Footholds[0] = Footholds[1] = FARFootStand{FFloatInterval(0.f, 0.f), FVector::ZeroVector, FVector::ZeroVector, false};
	Phase = EPhase::Moving;
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const bool bInAir = Movement->IsFalling();
	const bool bRunsIn = !bInAir && !LowRunGrabs.IsEmpty() && Movement->Velocity.Size2D() >= ARMoveNeeds::RunClipMinSpeed;
	const FVector Velocity = Movement->Velocity.Size() > MovingGrabSpeed ? Movement->Velocity : FVector::ZeroVector;
	const FVector Feet = ARHoldWall::HangFeet(Current.Edge, Current.Inward);
	const double Rise = Feet.Z - FeetOf(*Character).Z;
	Movement->SetMovementMode(MOVE_Flying);
	if (Runs)
	{
		RunUp(*Character, *Runs, Velocity);
		return;
	}
	PlayMove(bRunsIn ? LowRunGrabs : Grabs, FVector2D(0.0, bInAir ? ARHoldWall::FirstHoldHighest : Rise), Feet, 1.f, bInAir ? GrabStartInAir : 0.f, Velocity);
}

void UARGA_HoldWall::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	const ACharacter* Character = GetCharacter();
	if (Character && Phase != EPhase::None)
	{
		Phase = EPhase::None;
		ReadySide = 0;
		if (UMotionWarpingComponent* Warping = Character->FindComponentByClass<UMotionWarpingComponent>())
		{
			Warping->RemoveWarpTarget(HoldTargetName);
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
	return FindHold(Character, MaxDistance, bInAir ? ARHoldWall::AirHoldLowest : ARHoldWall::FirstHoldLowest,
		bInAir ? ARHoldWall::AirHoldHighest : ARHoldWall::FirstHoldHighest, ARHoldWall::HoldAboveFeet, Out);
}

const TArray<FARHoldMove>* UARGA_HoldWall::FindRunHold(const ACharacter& Character, double MaxDistance, FARHangLedge& Out) const
{
	const UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
	if (!Movement->IsMovingOnGround() || Movement->Velocity.Size2D() < ARMoveNeeds::RunClipMinSpeed)
	{
		return nullptr;
	}
	const auto CanRunTo = [&](const TArray<FARHoldMove>& Moves, double Lowest, double Highest, double HandHeight)
	{
		if (Moves.IsEmpty() || !FindHold(Character, MaxDistance, Lowest, Highest, HandHeight, Out))
		{
			return false;
		}
		const double Distance = FVector::DotProduct(Out.Edge - Character.GetActorLocation(), Out.Inward);
		return Distance >= ARHoldWall::RunNearest && ARParkourProbe::FloorAhead(Character, Distance - ARHoldWall::HoldDistance)
			&& ARParkourProbe::BodyPathClear(Character, FVector(Out.HangCenter.X, Out.HangCenter.Y, Character.GetActorLocation().Z));
	};
	if (CanRunTo(RunGrabs, ARHoldWall::RunHoldLowest, ARHoldWall::RunHoldHighest, ARHoldWall::RunHands))
	{
		return &RunGrabs;
	}
	return CanRunTo(LowRunGrabs, ARHoldWall::FirstHoldLowest, ARHoldWall::FirstHoldHighest, ARHoldWall::HoldAboveFeet) ? &LowRunGrabs : nullptr;
}

bool UARGA_HoldWall::FindHold(const ACharacter& Character, double MaxDistance, double Lowest, double Highest, double HandHeight, FARHangLedge& Out)
{
	const FVector Forward = Character.GetActorForwardVector().GetSafeNormal2D();
	const FVector Feet = FeetOf(Character);
	const FVector Hands = Feet + FVector::UpVector * HandHeight;
	const FVector Extent(MaxDistance * 0.5, ARHoldWall::FirstHoldAside, (Highest - Lowest) * 0.5);

	double Nearest = UE_BIG_NUMBER;
	for (const FARHangLedge& Hold : ARParkourProbe::FindClimbHolds(Character, Feet + Forward * Extent.X + FVector::UpVector * (Lowest + Highest) * 0.5, Forward, Extent))
	{
		const double Height = Hold.Edge.Z - Feet.Z;
		const double Aside = FVector::DotProduct(Hold.Edge - Hands, ARLedgeHang::Rightward(Forward));
		const double Off = FVector2D(Aside, Hold.Edge.Z - Hands.Z).SizeSquared();
		if (Height >= Lowest && Height <= Highest && FMath::Abs(Aside) <= ARHoldWall::FirstHoldAside && Off < Nearest && ARParkourProbe::BodyPathClear(Character, Hold.HangCenter))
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
	return Character && Character->GetCharacterMovement()->IsMovingOnGround()
		&& (FindRunHold(*Character, ARHoldWall::RunFarthest + RunUp, Found) || FindFirstHold(*Character, Reach + RunUp, Found));
}

FVector2D UARGA_HoldWall::OffsetTo(const FARHangLedge& Next) const
{
	const FVector Way = Next.Edge - Current.Edge;
	return FVector2D(FVector::DotProduct(Way, ARLedgeHang::Rightward(Current.Inward)), Way.Z);
}

bool UARGA_HoldWall::HasReachedHold() const
{
	return FVector::Dist(FeetOf(*GetCharacter()), ARHoldWall::HangFeet(Current.Edge, Current.Inward)) <= MissedCm;
}

bool UARGA_HoldWall::CanMoveOn() const
{
	return Phase == EPhase::Holding || (Phase == EPhase::Moving && GetClipTime().Get(-1.f) >= MoveOnTime && HasReachedHold());
}

bool UARGA_HoldWall::Climb(const FVector2D& Keys, bool bNewPress)
{
	const FVector2D Way = ARHoldWall::WayOf(Keys, GetCharacter()->GetControlRotation().Vector(), Current.Inward);
	const int32 Side = FMath::Abs(Way.X) >= ARHoldWall::LeapFacing ? FMath::Sign(Way.X) : 0;
	NotePush(Side);
	const bool bIsReady = ReadySide != 0 && Side == ReadySide;
	if (Way.IsZero() || PressedLeap || bIsReady || !CanMoveOn())
	{
		return false;
	}
	const bool bLeaps = Way.Y > ARHoldWall::MostlyUpDown || (bNewPress && Way.Y < -ARHoldWall::MostlyUpDown);
	if (TakeHold(Way, false) || (bLeaps && TakeHold(Way, true)) || Leave(Way, bNewPress))
	{
		return true;
	}
	if (Side != 0 && GetPushedSeconds() >= ReadyAfterSeconds)
	{
		GetReady(Side);
	}
	return false;
}

void UARGA_HoldWall::GetReady(int32 Side)
{
	FARHangLedge Next;
	if (ReadyAnim[Side > 0] && FindNextHold(FVector2D(Side, 0.0), true, Next))
	{
		Phase = EPhase::Holding;
		ReadySide = Side;
		StopInAir();
		PlayReady(0.f);
		StayReady();
	}
}

void UARGA_HoldWall::PlayReady(float StartTime)
{
	PlayClip(ReadyAnim[ReadySide > 0], StartTime, ChainSeconds, MoveBlendOutTrigger);
	StandStill();
}

void UARGA_HoldWall::StayReady()
{
	if (ReadySide == 0)
	{
		return;
	}
	if (PushSide != ReadySide || GetPushedSeconds() <= 0.0)
	{
		Hold();
		return;
	}
	KeepHandFree();
	GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UARGA_HoldWall::StayReady);
}

void UARGA_HoldWall::Leap(const FVector2D& Keys)
{
	const FVector2D Way = ARHoldWall::WayOf(Keys, GetCharacter()->GetControlRotation().Vector(), Current.Inward);
	if (!CanMoveOn())
	{
		PressedLeap = Keys;
		return;
	}
	PressedLeap.Reset();
	TakeHold(Way, true) || TakeHold(Way, false) || Leave(Way, true);
}

void UARGA_HoldWall::LetGo()
{
	if (UAnimMontage* Montage = Phase == EPhase::Leaving ? nullptr : GetCurrentMontage())
	{
		Montage->BlendOut.SetBlendTime(LetGoBlendSeconds);
	}
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

bool UARGA_HoldWall::FindNextHold(const FVector2D& Way, bool bLeap, FARHangLedge& Out) const
{
	const ACharacter& Character = *GetCharacter();
	const FVector2D& Farthest = bLeap ? ARHoldWall::LeapReach : ARHoldWall::StepReach;
	TArray<FARHangLedge> Holds = ARParkourProbe::FindClimbHolds(Character, Current.Edge, Current.Inward, FVector(ARHoldWall::HoldDepth, Farthest.X, Farthest.Y));
	TArray<FVector2D> Offsets;
	for (const FARHangLedge& Hold : Holds)
	{
		Offsets.Add(OffsetTo(Hold));
	}
	int32 Index = ARHoldWall::PickHold(Offsets, Way, bLeap);
	while (Index != INDEX_NONE && !ARParkourProbe::BodyPathClear(Character, Holds[Index].HangCenter))
	{
		Holds.RemoveAt(Index);
		Offsets.RemoveAt(Index);
		Index = ARHoldWall::PickHold(Offsets, Way, bLeap);
	}
	if (Index == INDEX_NONE)
	{
		return false;
	}
	Out = Holds[Index];
	return true;
}

bool UARGA_HoldWall::TakeHold(const FVector2D& Way, bool bLeap)
{
	FARHangLedge Next;
	if (!FindNextHold(Way, bLeap, Next))
	{
		return false;
	}
	const FVector2D Offset = OffsetTo(Next);
	// Only from about halfway into the pose: before that the ordinary leap is closer.
	const bool bReady = bLeap && ReadySide != 0 && Offset.X * ReadySide > 0.0 && !ReadyLeaps.IsEmpty() && GetClipTime().Get(0.f) >= ReadyWaits * 0.5f;
	if (bReady)
	{
		StartWithFreeHand();
	}
	Current = Next;
	Phase = EPhase::Moving;
	PlayMove(bReady ? ReadyLeaps : bLeap ? Leaps : Steps, Offset, ARHoldWall::HangFeet(Current.Edge, Current.Inward), bLeap ? 1.f : StepRate);
	return true;
}

bool UARGA_HoldWall::Leave(const FVector2D& Way, bool bNewPress)
{
	if (Way.Y > ARHoldWall::MostlyUpDown)
	{
		return ClimbOntoTop();
	}
	if (Way.Y < -ARHoldWall::MostlyUpDown && StepOff())
	{
		return true;
	}
	if (!bNewPress || Way.Y > -ARHoldWall::LeapFacing)
	{
		return false;
	}
	LetGo();
	return true;
}

bool UARGA_HoldWall::ClimbOntoTop()
{
	const ACharacter& Character = *GetCharacter();
	if (!ARParkourProbe::FindTopOfHold(Character, Current))
	{
		return false;
	}
	Phase = EPhase::Leaving;
	PlayMove(TopOuts, FVector2D::ZeroVector, Current.StandCenter - FVector::UpVector * Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), 1.f);
	return true;
}

bool UARGA_HoldWall::StepOff()
{
	const ACharacter& Character = *GetCharacter();
	const FVector Under = Current.Edge - Current.Inward * StepOffDistance;
	FHitResult Floor;
	if (!ARParkourProbe::FloorUnder(Character, Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), FVector(Under.X, Under.Y, Character.GetActorLocation().Z), Floor))
	{
		return false;
	}
	Phase = EPhase::Leaving;
	PlayMove(StepsOff, FVector2D::ZeroVector, Floor.ImpactPoint, 1.f);
	return true;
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
	ReadySide = 0;
	StopInAir();
	PlayLoop(HoldAnim, BlendSeconds);
	StandStill();
}

void UARGA_HoldWall::StandStill()
{
	UAnimMontage* Montage = GetCurrentMontage();
	UARParkourIKComponent* IK = GetCharacter()->FindComponentByClass<UARParkourIKComponent>();
	for (int32 Side = 0; IK && Montage && Side < 2; ++Side)
	{
		IK->SetFootWay(Side, {Montage, {Footholds[Side]}});
	}
}

void UARGA_HoldWall::PlayMove(const TArray<FARHoldMove>& Moves, const FVector2D& Offset, const FVector& Feet, float Rate, float StartTime, const FVector& Velocity)
{
	TArray<FVector2D> Travels;
	for (const FARHoldMove& Move : Moves)
	{
		Travels.Add(Move.Travel);
	}
	// A body that comes moving does not stop to crouch for the jump.
	const auto StartOf = [&](const FARHoldMove& Chosen) { return FMath::Max(StartTime, Velocity.IsZero() ? 0.f : Chosen.Leaves); };
	LastClip = ARHoldWall::PickClip(Travels, Offset, LastClip);
	if (const int32 Twin = ARHoldWall::PickClip(Travels, Offset, LastClip); !Velocity.IsZero() && Twin != LastClip && Moves[Twin].Clip && Moves[LastClip].Clip)
	{
		// It goes on with the foot that is ahead: the other one would be dragged over the floor.
		const auto Off = [&](const FARHoldMove& Chosen) { return FeetOff(*GetCharacter(), *Chosen.Clip, StartOf(Chosen)); };
		LastClip = Off(Moves[Twin]) < Off(Moves[LastClip]) ? Twin : LastClip;
	}
	const FARHoldMove Move = Moves.IsValidIndex(LastClip) ? Moves[LastClip] : FARHoldMove();
	const bool bLeaves = Phase == EPhase::Leaving;
	const float BlendIn = ClipTask && ReadySide == 0 ? ChainSeconds : BlendSeconds;
	ReadySide = 0;
	StartTime = StartOf(Move);
	if (UAnimMontage* Montage = PlayClip(Move.Clip, StartTime, BlendIn, bLeaves ? -1.f : MoveBlendOutTrigger, Rate))
	{
		const float End = Montage->GetPlayLength() - (bLeaves ? BlendSeconds : ChainSeconds);
		const float WarpStart = FMath::Max(StartTime, Move.Leaves);
		const float WarpEnd = Move.Holds > 0.f ? Move.Holds : End;
		BeginMove(*Montage, Move, Feet, WarpStart, WarpEnd, FeetOf(*GetCharacter()).Z);
		UMotionWarpingComponent* Warping = GetCharacter()->FindComponentByClass<UMotionWarpingComponent>();
		if (Warping && !Velocity.IsZero())
		{
			UARCatchWarp::Add(*Warping, *Montage, WarpStart, WarpEnd, HoldTargetName, Velocity, (WarpEnd - WarpStart) / Rate);
		}
		return;
	}
	MoveWithoutClip(bLeaves ? Feet + FVector::UpVector * GetCharacter()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : Current.HangCenter, Current.Inward);
}

void UARGA_HoldWall::BeginMove(UAnimMontage& Montage, const FARHoldMove& Move, const FVector& Feet, float WarpStart, float WarpEnd, double FloorZ)
{
	MoveOnTime = Move.MoveOn > 0.f ? Move.MoveOn : Montage.GetPlayLength() - ChainSeconds;
	WarpFeetTo(HoldTargetName, Feet, Current.Inward, &Montage, WarpStart, WarpEnd);
	PinFeet(Montage, Move, FloorZ);
}

double UARGA_HoldWall::FeetOff(const ACharacter& Character, const UAnimSequenceBase& Clip, float Time)
{
	const USkeletalMeshComponent* Mesh = Character.GetMesh();
	const UAnimInstance* Anim = Mesh->GetAnimInstance();
	if (!Anim)
	{
		return 0.0;
	}
	const auto InClip = [&](FName Bone)
	{
		// The pose is on the memory stack, which nobody has marked outside an animation update.
		const FMemMark Mark(FMemStack::Get());
		return UMotionWarpingUtilities::ExtractBoneTransformFromAnimation(&Clip, Anim->GetRequiredBones(), Time, Mesh->GetBoneIndex(Bone)).GetLocation();
	};
	const FVector Shift = Mesh->GetSocketTransform(HipsBone, RTS_Component).GetLocation() - InClip(HipsBone);
	double Off = 0.0;
	for (const FName Ball : {FName(TEXT("ball_l")), FName(TEXT("ball_r"))})
	{
		Off += 0.5 * FVector::Dist(Mesh->GetSocketTransform(Ball, RTS_Component).GetLocation(), InClip(Ball) + Shift);
	}
	return Off;
}

UARGA_HoldWall::FRunUp UARGA_HoldWall::PickRunUp(const ACharacter& Character, const TArray<FARHoldMove>& Moves, double Behind) const
{
	const FVector From = FeetOf(Character);
	const FVector Feet = ARHoldWall::HangFeet(Current.Edge, Current.Inward);
	FRunUp Best;
	double BestCost = UE_BIG_NUMBER;
	for (int32 Index = 0; Index < Moves.Num(); ++Index)
	{
		const FARHoldMove& Move = Moves[Index];
		if (!Move.Clip)
		{
			continue;
		}
		FVector TakeOff = Feet - Current.Inward * GroundWay(*Move.Clip, Move.Leaves, Move.Holds);
		TakeOff.Z = From.Z;
		const double Distance = FVector::Dist(From, TakeOff) + Behind;
		const double TakeOffSpeed = GroundWay(*Move.Clip, Move.Leaves, Move.Leaves + FrameSeconds) / FrameSeconds;
		const double MeanSpeed = (Character.GetVelocity().Size2D() + TakeOffSpeed) * 0.5;
		for (float Time = 0.f; Time <= Move.Leaves - LastRunUp; Time += FrameSeconds)
		{
			const float Left = Move.Leaves - Time;
			const double Cost = WayShare * FMath::Abs(Distance - MeanSpeed * Left) + FeetOff(Character, *Move.Clip, Time);
			if (Cost < BestCost)
			{
				BestCost = Cost;
				Best = {Index, Time, TakeOff, static_cast<float>(FMath::Clamp(Distance / MeanSpeed, Left / FastestRunUp, Left / SlowestRunUp))};
			}
		}
	}
	return Best;
}

void UARGA_HoldWall::RunUp(const ACharacter& Character, const TArray<FARHoldMove>& Moves, const FVector& Velocity)
{
	LastClip = INDEX_NONE;
	// The hips of a run are behind the capsule and those of the clip are in it: they catch up during the blend, on top of the speed of the capsule.
	const double Behind = FMath::Max(FVector::DotProduct(Character.GetActorLocation() - Character.GetMesh()->GetSocketLocation(HipsBone), Current.Inward), 0.0);
	const FRunUp Start = PickRunUp(Character, Moves, Behind);
	const FARHoldMove Move = Moves.IsValidIndex(Start.Clip) ? Moves[Start.Clip] : FARHoldMove();
	UAnimMontage* Montage = PlayClip(Move.Clip, Start.Time, BlendSeconds, MoveBlendOutTrigger, (Move.Leaves - Start.Time) / FMath::Max(Start.Seconds, FrameSeconds));
	if (!Montage)
	{
		MoveWithoutClip(Current.HangCenter, Current.Inward);
		return;
	}
	PlayOnAt(1.f, Start.Seconds);
	WarpFeetTo(TakeOffTargetName, Start.TakeOff, Current.Inward, Montage, Start.Time, Move.Leaves);
	if (UMotionWarpingComponent* Warping = Character.FindComponentByClass<UMotionWarpingComponent>())
	{
		UARCatchWarp::Add(*Warping, *Montage, Start.Time, Move.Leaves, TakeOffTargetName, Velocity - Current.Inward * (Behind / BlendSeconds), Start.Seconds);
	}
	BeginMove(*Montage, Move, ARHoldWall::HangFeet(Current.Edge, Current.Inward), Move.Leaves, Move.Holds, Start.TakeOff.Z);
}

FVector UARGA_HoldWall::FindFoothold(const FVector& Ball) const
{
	const FVector Right = ARLedgeHang::Rightward(Current.Inward);
	TArray<FVector2D> Holds;
	for (const FARHangLedge& Hold : ARParkourProbe::FindClimbHolds(*GetCharacter(), Ball, Current.Inward,
		FVector(ARHoldWall::HoldDepth, ARHoldWall::BallAside + ARHoldWall::FootReachAside, ARHoldWall::FootReachDown)))
	{
		Holds.Add(FVector2D(FVector::DotProduct(Hold.Edge - Ball, Right), Hold.Edge.Z - Ball.Z));
	}
	const TOptional<FVector2D> Way = ARHoldWall::PickFoothold(Holds);
	const double Inside = FVector::DotProduct(Current.Edge - Ball, Current.Inward) + ARHoldWall::BallInside;
	return Way ? Ball + Right * Way->X + FVector::UpVector * Way->Y + Current.Inward * Inside : Ball;
}

void UARGA_HoldWall::PinFeet(UAnimMontage& Montage, const FARHoldMove& Move, double FloorZ)
{
	UARParkourIKComponent* IK = GetCharacter()->FindComponentByClass<UARParkourIKComponent>();
	const FVector Right = ARLedgeHang::Rightward(Current.Inward);
	const FVector Feet = ARHoldWall::HangFeet(Current.Edge, Current.Inward);
	for (int32 Side = 0; IK && Side < 2; ++Side)
	{
		const FFloatInterval& Moves = Side == 0 ? Move.LeftFoot : Move.RightFoot;
		TArray<FARFootStand> Stands = {Footholds[Side]};
		Stands[0].On = FFloatInterval(0.f, Moves.Min);
		for (const FARFootStep& Step : Move.FootSteps)
		{
			if (Step.bRight == (Side == 1))
			{
				FVector Ball = Feet + Current.Inward * Step.Ball.X + Right * Step.Ball.Y;
				Ball.Z = FloorZ + Step.Ball.Z;
				Stands.Add({Step.On, Ball, FindFoothold(Ball)});
			}
		}
		const FVector2D& Aside = ARHoldWall::RestingBall[Side];
		const FVector Rest = Current.Edge + Right * Aside.X + FVector::UpVector * Aside.Y + Current.Inward * ARHoldWall::BallInside;
		const FFloatInterval Stays(Moves.Max, MAX_flt);
		Footholds[Side] = Phase == EPhase::Leaving ? FARFootStand{Stays, Rest, Rest, false} : FARFootStand{Stays, Rest, FindFoothold(Rest)};
		Stands.Add(Footholds[Side]);
		IK->SetFootWay(Side, {&Montage, MoveTemp(Stands)});
	}
}

void UARGA_HoldWall::OnMoveDone()
{
	if (ReadySide != 0)
	{
		StartWithFreeHand();
		PlayReady(ReadyWaits);
		return;
	}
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
