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
#include "Core/ARParkour.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARAbilityTask_ParkourMove.h"
#include "GAS/ARGameplayTags.h"
#include "Misc/PackageName.h"
#include "MotionWarpingComponent.h"
#include "RootMotionModifier_SkewWarp.h"
#include "TimerManager.h"

namespace
{
	const FName WarpTargetName(TEXT("LedgeHang"));
	const FName DropTurnTargetName(TEXT("LedgeHangTurn"));
	/** When the hands take the edge in the drop clip (s): the body is in line with it by then, or the hands would slide. */
	constexpr float DropTurnTime = 0.267f;
	/** The pack's clip is a sped-up one: its feet move 34 cm in a frame. */
	constexpr float DropRate = 0.85f;
	constexpr float BlendSeconds = 0.2f;
	constexpr float MoveWithoutClipSeconds = 0.6f;
	/** Short: the clips start in the hang pose, and a hand that holds the edge slides along it while the pose blends. */
	constexpr float ShimmyBlendSeconds = 0.05f;
	constexpr float ShimmyBlendOutTrigger = 0.02f;
	/** While the key is held a step hands over to the next this long (s) before its end: the clips nearly stop at both ends, and the two poses are about 7 cm apart at most. */
	constexpr float ShimmyChainBeforeEnd = 0.083f;
	constexpr float ShimmyChainStart = 0.067f;
	constexpr float ShimmyChainBlendSeconds = 0.1f;
	/** The same for a corner clip, at both its ends: it gets up to speed sooner. */
	constexpr float CornerChainSeconds = 0.03f;
	/** Farther than this (cm) from where a step should end, something held the body up. */
	constexpr double StepMissedCm = 20.0;
	/** The climb's push out of the wall turns from back to up as the hips pass the edge; at the rig's own speed (cm/s) that shows as a jump. */
	constexpr float ClimbPushSpeed = 100.f;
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
	const auto LoadClip = [](const TCHAR* Name)
	{
		const FString Package = FString(TEXT("/Game/Parkour/LedgeHang/A_LedgeHang_")) + Name;
		return FPackageName::DoesPackageExist(Package) ? LoadObject<UAnimSequenceBase>(nullptr, *Package) : nullptr;
	};
	static UAnimSequenceBase* const Grab = LoadClip(TEXT("Grab"));
	static UAnimSequenceBase* const Hang = LoadClip(TEXT("Idle"));
	static UAnimSequenceBase* const Climb = LoadClip(TEXT("Climb"));
	static UAnimSequenceBase* const DropDown = LoadClip(TEXT("Drop"));
	static UAnimSequenceBase* const Shimmy[2] = {LoadClip(TEXT("ShimmyLeft")), LoadClip(TEXT("ShimmyRight"))};
	static UAnimSequenceBase* const ShimmyReach[2] = {LoadClip(TEXT("ReachLeft")), LoadClip(TEXT("ReachRight"))};
	static UAnimSequenceBase* const OutsideCorner[2] = {LoadClip(TEXT("CornerOutLeft")), LoadClip(TEXT("CornerOutRight"))};
	static UAnimSequenceBase* const InsideCorner[2] = {LoadClip(TEXT("CornerInLeft")), LoadClip(TEXT("CornerInRight"))};
	GrabAnim = Grab;
	HangAnim = Hang;
	ClimbAnim = Climb;
	DropAnim = DropDown;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		ShimmyAnim[Side] = Shimmy[Side];
		ReachAnim[Side] = ShimmyReach[Side];
		OutsideCornerAnim[Side] = OutsideCorner[Side];
		InsideCornerAnim[Side] = InsideCorner[Side];
	}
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
		&& (bDroppingIn || ARParkourProbe::FindHangLedge(*Character, Reach, Found));
}

bool UARGA_LedgeHang::DropIn(const FVector& Push)
{
	const ACharacter* Character = GetCharacter();
	FARHangLedge Below;
	if (IsActive() || !Character || !ARParkourProbe::FindHangLedgeBelow(*Character, ARLedgeHang::DropReach, Below)
		|| !ARLedgeHang::DropsTowards(Push, Below.Inward))
	{
		return false;
	}
	Ledge = Below;
	TGuardValue<bool> Guard(bDroppingIn, true);
	return GetAbilitySystemComponentFromActorInfo()->TryActivateAbility(CurrentSpecHandle);
}

bool UARGA_LedgeHang::CanCatchInJump(double FloorZ) const
{
	const ACharacter* Character = GetCharacter();
	FARHangLedge Found;
	if (!Character || !ARParkourProbe::FindHangLedge(*Character, Reach, Found) || Found.Edge.Z - FloorZ <= ARParkour::MantleMaxHeight)
	{
		return false;
	}
	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const double FeetZ = Character->GetActorLocation().Z - Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return ARLedgeHang::CatchesInJump(Found.Edge.Z - FeetZ, Movement->Velocity, Movement->GetCurrentAcceleration(), Found.Inward);
}

void UARGA_LedgeHang::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* /*TriggerEventData*/)
{
	const ACharacter* Character = GetCharacter();
	if (!Character || (!bDroppingIn && !ARParkourProbe::FindHangLedge(*Character, Reach, Ledge)) || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	bDroppingIn ? Drop() : Grab();
}

void UARGA_LedgeHang::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	ACharacter* Character = GetCharacter();
	if (Character && Phase != EPhase::None)
	{
		Phase = EPhase::None;
		bClimbAfterStep = false;
		for (const TWeakObjectPtr<UPrimitiveComponent>& Wall : IgnoredWalls)
		{
			Character->GetCapsuleComponent()->IgnoreComponentWhenMoving(Wall.Get(), false);
		}
		IgnoredWalls.Reset();
		if (UMotionWarpingComponent* Warping = Character->FindComponentByClass<UMotionWarpingComponent>())
		{
			Warping->RemoveWarpTarget(WarpTargetName);
			Warping->RemoveWarpTarget(DropTurnTargetName);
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
	const bool bInAir = Movement->IsFalling();
	const float StartTime = bInAir ? GrabStartInAir : Movement->Velocity.Size2D() > MovingSpeed ? GrabTakeoffTime : 0.f;

	Phase = EPhase::Grabbing;
	IgnoreWalls();
	Movement->SetMovementMode(MOVE_Flying);
	Movement->StopMovementImmediately();

	if (UAnimMontage* Montage = PlayClip(GrabAnim, StartTime, BlendSeconds, BlendSeconds, bInAir ? GrabRateInAir : 1.f))
	{
		// Not before the feet leave the floor: they would slide.
		WarpFeetTo(WarpTargetName, ARLedgeHang::HangFeet(Ledge.Edge, Ledge.Inward), Ledge.Inward, Montage, FMath::Max(StartTime, GrabTakeoffTime), GrabContactTime);
		return;
	}
	MoveWithoutClip(Ledge.HangCenter);
}

void UARGA_LedgeHang::Drop()
{
	UCharacterMovementComponent* Movement = GetCharacter()->GetCharacterMovement();
	Phase = EPhase::Dropping;
	IgnoreWalls();
	IgnoreWalls(ARLedgeHang::DropTurnAside);
	Movement->SetMovementMode(MOVE_Flying);
	Movement->StopMovementImmediately();

	if (UAnimMontage* Montage = PlayClip(DropAnim, 0.f, BlendSeconds, ShimmyBlendOutTrigger, DropRate))
	{
		WarpFeetTo(DropTurnTargetName, ARLedgeHang::DropTurnFeet(Ledge.Edge, Ledge.Inward), -ARLedgeHang::Rightward(Ledge.Inward), Montage, 0.f, DropTurnTime);
		WarpFeetTo(WarpTargetName, ARLedgeHang::HangFeet(Ledge.Edge, Ledge.Inward), Ledge.Inward, Montage, DropTurnTime, Montage->GetPlayLength() - ShimmyBlendOutTrigger);
		return;
	}
	MoveWithoutClip(Ledge.HangCenter);
}

void UARGA_LedgeHang::IgnoreWalls(double Aside)
{
	const ACharacter* Character = GetCharacter();
	UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	// From just behind the face of the wall to where the capsule ends up on top, as high as the hanging body.
	const FVector Extent((ARLedgeHang::StandInside + Radius) * 0.5 - 1.0, Radius, Capsule->GetScaledCapsuleHalfHeight());
	FVector Center = Ledge.Edge + Ledge.Inward * (Extent.X + 1.0) + ARLedgeHang::Rightward(Ledge.Inward) * Aside;
	Center.Z = Ledge.HangCenter.Z;
	TArray<FOverlapResult> Overlaps;
	GetWorld()->OverlapMultiByChannel(Overlaps, Center, Ledge.Inward.ToOrientationQuat(), ECC_Pawn, FCollisionShape::MakeBox(Extent),
		FCollisionQueryParams(SCENE_QUERY_STAT(ARLedgeHangWalls), false, Character));
	for (const FOverlapResult& Overlap : Overlaps)
	{
		Capsule->IgnoreComponentWhenMoving(Overlap.GetComponent(), true);
		IgnoredWalls.AddUnique(Overlap.Component);
	}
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

void UARGA_LedgeHang::Shimmy(const FVector& Direction)
{
	const int32 Side = ARLedgeHang::ShimmySide(Direction, Ledge.Inward);
	const bool bChained = CanChainStep(Side);
	if ((Phase != EPhase::Hanging && !bChained) || bClimbAfterStep || Side == 0 || !TakeNextLedge(Side, bChained))
	{
		return;
	}
	Phase = EPhase::Shimmying;
	StepSide = Side;
	const float StartTime = !bChained ? 0.f : bStepTurnsCorner ? CornerChainSeconds : ShimmyChainStart;
	if (UAnimMontage* Montage = PlayClip(StepClip, StartTime, bChained ? ShimmyChainBlendSeconds : ShimmyBlendSeconds, ShimmyBlendOutTrigger))
	{
		WarpFeetTo(WarpTargetName, ARLedgeHang::HangFeet(Ledge.Edge, Ledge.Inward), Ledge.Inward, Montage, StartTime, Montage->GetPlayLength() - ShimmyBlendOutTrigger);
		return;
	}
	MoveWithoutClip(Ledge.HangCenter);
}

bool UARGA_LedgeHang::FindHoldBeside(int32 Side, double Length, FARHangLedge& Out) const
{
	const ACharacter* Character = GetCharacter();
	if (Length < ARLedgeHang::ShortestReach)
	{
		return ARParkourProbe::FindHangLedgeBeside(*Character, Ledge, Side, Length, Out);
	}
	FARHangLedge HalfWay;
	return ARParkourProbe::FindHangLedgeBeside(*Character, Ledge, Side, Length * 0.5, HalfWay)
		&& ARParkourProbe::FindHangLedgeBeside(*Character, HalfWay, Side, Length * 0.5, Out);
}

bool UARGA_LedgeHang::TakeNextLedge(int32 Side, bool bReach)
{
	const FVector Along = ARLedgeHang::Rightward(Ledge.Inward) * Side;
	FARHangLedge Next;
	double Step = bReach ? ARLedgeHang::ShimmyReach : ARLedgeHang::ShimmyStep;
	double ToCorner = 0.0;
	bool bOutside = false;
	if (ARParkourProbe::FindHangLedgeAround(*GetCharacter(), Ledge, Side, Next))
	{
		bOutside = FVector::DotProduct(Next.Inward, Along) < 0.0;
		ToCorner = FVector::DotProduct(Next.Edge - Ledge.Edge, Along);
		Step = ARLedgeHang::StepToCorner(ToCorner - (bOutside ? ARLedgeHang::ToOutsideCorner : ARLedgeHang::ToInsideCorner), bReach);
	}
	const bool bTurn = Step == 0.0;
	if (!bTurn && !FindHoldBeside(Side, Step, Next))
	{
		Step = ARLedgeHang::ShimmyStep;
		if (!FindHoldBeside(Side, Step, Next))
		{
			return false;
		}
	}
	StepStart = Ledge;
	bStepTurnsCorner = bTurn;
	StepClip = (Step >= ARLedgeHang::ShortestReach ? ReachAnim : ShimmyAnim)[Side > 0];
	if (bTurn)
	{
		StepClip = (bOutside ? OutsideCornerAnim : InsideCornerAnim)[Side > 0];
		// The body also passes the pieces of wall at the corner itself.
		IgnoreWalls(Side * ToCorner);
	}
	Ledge = Next;
	IgnoreWalls();
	return true;
}

bool UARGA_LedgeHang::HasReachedLedge() const
{
	const ACharacter* Character = GetCharacter();
	const FVector Feet = Character->GetActorLocation() - FVector(0.0, 0.0, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	return FVector::Dist(Feet, ARLedgeHang::HangFeet(Ledge.Edge, Ledge.Inward)) <= StepMissedCm;
}

bool UARGA_LedgeHang::CanChainStep(int32 Side) const
{
	const UAnimInstance* Anim = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
	const UAnimMontage* Step = GetCurrentMontage();
	const float BeforeEnd = bStepTurnsCorner ? CornerChainSeconds : ShimmyChainBeforeEnd;
	return Phase == EPhase::Shimmying && Side == StepSide && Anim && Step && Anim->Montage_GetPosition(Step) >= Step->GetPlayLength() - BeforeEnd
		&& HasReachedLedge();
}

void UARGA_LedgeHang::ClimbUp()
{
	bClimbAfterStep = Phase == EPhase::Shimmying;
	const ACharacter* Character = GetCharacter();
	if (Phase != EPhase::Hanging || !Character || !ARParkourProbe::ClimbPathClear(*Character, Ledge))
	{
		return;
	}
	Phase = EPhase::Climbing;
	if (UAnimMontage* Montage = PlayClip(ClimbAnim))
	{
		const FVector Feet = Ledge.StandCenter - FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		WarpFeetTo(WarpTargetName, Feet, Ledge.Inward, Montage, 0.f, Montage->GetPlayLength() - BlendSeconds);
		BeginClimbIK(Montage);
		return;
	}
	MoveWithoutClip(Ledge.StandCenter);
}

void UARGA_LedgeHang::BeginClimbIK(UAnimMontage* Montage)
{
	UARParkourIKComponent* IK = GetCharacter()->FindComponentByClass<UARParkourIKComponent>();
	if (!IK)
	{
		return;
	}
	IK->SetLedge(Ledge.Component.Get(), Ledge.Inward);
	IK->SetPullFeetToWall(false);
	IK->SetMaxPushSpeed(ClimbPushSpeed);
	IK->Begin(Montage, 0.f, true);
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
	if (IsOnLedge())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
	}
}

void UARGA_LedgeHang::OnMoveDone()
{
	if (Phase == EPhase::Grabbing || (Phase == EPhase::Dropping && HasReachedLedge()))
	{
		Hang();
	}
	else if (Phase == EPhase::Dropping)
	{
		// Held up on the way: the edge is out of reach.
		OnMoveBroken();
	}
	else if (Phase == EPhase::Shimmying)
	{
		// The clip plays to its end even when the body is held up; the next step has to start from where the body is.
		if (!HasReachedLedge())
		{
			if (bStepTurnsCorner)
			{
				// Turned and between two walls: there is no ledge to go back to.
				LetGo();
				return;
			}
			Ledge = StepStart;
		}
		Hang();
		if (bClimbAfterStep)
		{
			// Not in this call: the finished move without a clip still switches the movement mode after it.
			GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UARGA_LedgeHang::ClimbUp);
		}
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

UAnimMontage* UARGA_LedgeHang::PlayClip(UAnimSequenceBase* Clip, float StartTime, float BlendIn, float BlendOutTrigger, float Rate)
{
	UAnimInstance* Anim = CurrentActorInfo->GetAnimInstance();
	UAnimMontage* Montage = Clip && Anim
		? UAnimMontage::CreateSlotAnimationAsDynamicMontage(Clip, TEXT("DefaultSlot"), BlendIn, BlendSeconds, 1.f, 1, BlendOutTrigger) : nullptr;
	if (!Montage)
	{
		return nullptr;
	}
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
	ClipTask->OnBlendOut.AddDynamic(this, &UARGA_LedgeHang::OnMoveDone);
	ClipTask->OnInterrupted.AddDynamic(this, &UARGA_LedgeHang::OnMoveBroken);
	ClipTask->OnCancelled.AddDynamic(this, &UARGA_LedgeHang::OnMoveBroken);
	return Montage;
}

void UARGA_LedgeHang::WarpFeetTo(FName TargetName, const FVector& Feet, const FVector& Facing, UAnimMontage* Montage, float StartTime, float EndTime)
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

void UARGA_LedgeHang::MoveWithoutClip(const FVector& Center)
{
	GetCharacter()->SetActorRotation(Ledge.Inward.Rotation());
	UARAbilityTask_ParkourMove* Move = UARAbilityTask_ParkourMove::ParkourMove(this, Center, Center.Z, MoveWithoutClipSeconds);
	Move->OnFinished.AddDynamic(this, &UARGA_LedgeHang::OnMoveDone);
	Move->OnBlocked.AddDynamic(this, &UARGA_LedgeHang::OnMoveBroken);
	Move->ReadyForActivation();
}
