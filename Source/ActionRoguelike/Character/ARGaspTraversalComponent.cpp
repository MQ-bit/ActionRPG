// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARGaspTraversalComponent.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/ARCatchWarp.h"
#include "Animation/ARRiseWarp.h"
#include "Character/ARParkourIKComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/ARCatch.h"
#include "Core/ARParkour.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARGameplayTags.h"
#include "HAL/IConsoleManager.h"
#include "MotionWarpingComponent.h"
#include "RootMotionModifier.h"
#include "RootMotionModifier_SkewWarp.h"

namespace
{
	DEFINE_LOG_CATEGORY_STATIC(LogTraversalReach, Log, All);

	TAutoConsoleVariable<bool> CVarLowVault(TEXT("ar.Parkour.LowVault"), true,
		TEXT("Lowers the body onto a wall lower than the clip's own as soon as the floor allows (0 = off, for A/B measurements)."));

	using ARTraversalClip::FrontLedgeName;
	// The plugin sets this target only for a move that lands behind the obstacle.
	const FName BackFloorName(TEXT("BackFloor"));

	// A FrontLedge warp that would have to take the root this far (cm) below the floor is stopped by it.
	constexpr float FloorBlockedMinCm = 2.f;
	// A ledge this much (cm) higher than the clip's own gets the body lifted before the hands reach it.
	constexpr float ReachHigherMinCm = 20.f;
	// The hand IK blends in and out over this long around each hand's time on the ledge (s).
	constexpr float HandContactRampSeconds = 0.1f;
	// A move that ends this much (cm) above its start counts as a mantle for the noise radius.
	constexpr float MantleMinRiseCm = 30.f;
}

UARGaspTraversalComponent::UARGaspTraversalComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// The movement component waits for this tick and would move to its later default group with it.
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

AARPlayerCharacter* UARGaspTraversalComponent::GetPlayer() const
{
	return CastChecked<AARPlayerCharacter>(GetOwner());
}

UAnimInstance* UARGaspTraversalComponent::GetAnimInstance() const
{
	return GetPlayer()->GetMesh()->GetAnimInstance();
}

double UARGaspTraversalComponent::FloorZ() const
{
	const AARPlayerCharacter* Player = GetPlayer();
	return Player->GetActorLocation().Z - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
}

void UARGaspTraversalComponent::BeginPlay()
{
	Super::BeginPlay();
	Warping = GetOwner()->FindComponentByClass<UMotionWarpingComponent>();
	ParkourIK = GetOwner()->FindComponentByClass<UARParkourIKComponent>();
	if (Warping)
	{
		Warping->OnPreUpdate.AddDynamic(this, &UARGaspTraversalComponent::AddPendingReachWarp);
	}
	// The movement component advances the montage: a rate set after it would be a frame late.
	GetPlayer()->GetCharacterMovement()->AddTickPrerequisiteComponent(this);
}

void UARGaspTraversalComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Warping)
	{
		Warping->OnPreUpdate.RemoveDynamic(this, &UARGaspTraversalComponent::AddPendingReachWarp);
	}
	Super::EndPlay(EndPlayReason);
}

void UARGaspTraversalComponent::SyncState(bool bFromGround)
{
	AARPlayerCharacter* Player = GetPlayer();
	UAbilitySystemComponent* ASC = Player->GetAbilitySystemComponent();
	const bool bTraversing = Player->IsDoingTraversal();
	// Before BeginPlay nothing traverses, so the early return covers the references found there.
	if (bTraversing == bTagged || !Warping || !ParkourIK || !ASC)
	{
		// The replay on the start frame has its own play rate.
		UpdatePlayRate();
		return;
	}
	// GASP replays the montage on the start frame, interrupting the first play without ending traversal (ADR-23).
	if (!bTraversing && GFrameCounter == StartFrame)
	{
		return;
	}
	bTagged = bTraversing;
	EaseMontage = nullptr;
	CatchMontage = nullptr;
	if (bTraversing)
	{
		StartFrame = GFrameCounter;
		StartZ = Player->GetActorLocation().Z;
		const FMotionWarpingTarget* FrontLedge = Warping->FindWarpTarget(FrontLedgeName);
		LedgeZ = FrontLedge ? FrontLedge->GetLocation().Z : TNumericLimits<double>::Max();
		ASC->AddLooseGameplayTag(TAG_State_Parkouring.GetTag());
		UPrimitiveComponent* Obstacle = FindObstacle();
		if (const FMotionWarpingTarget* BackFloor = Warping->FindWarpTarget(BackFloorName); BackFloor && Obstacle)
		{
			Player->BeginVaultCamera(*Obstacle, FrontLedge->GetLocation(), BackFloor->GetLocation().Z);
		}
		if (UAnimMontage* Montage = Player->GetCurrentMontage())
		{
			const FARTraversalClip& Clip = GetClip(Montage);
			// IK and both warps need the original ledge before the missing-bone offset moves the target.
			BeginIK(Montage, Clip, Obstacle);
			if (bFromGround || !CatchLedge(Montage, Clip))
			{
				WarpReachOntoLedge(Montage, Clip);
			}
			WarpRiseOntoLedge(Montage, Clip);
			ARTraversalClip::OffsetWarpTargetsForMissingBones(*Player, *Warping, *Montage);
			if (bFromGround)
			{
				BeginSprintEase(Montage, Clip);
			}
		}
		return;
	}
	SetLintel(nullptr);
	ParkourIK->End();
	ASC->RemoveLooseGameplayTag(TAG_State_Parkouring.GetTag());
	Player->ReportParkourNoise(Player->GetActorLocation().Z > StartZ + MantleMinRiseCm);
}

void UARGaspTraversalComponent::SetLintel(UPrimitiveComponent* NewLintel)
{
	UCapsuleComponent* Capsule = GetPlayer()->GetCapsuleComponent();
	if (Lintel.IsValid())
	{
		Capsule->IgnoreComponentWhenMoving(Lintel.Get(), false);
	}
	Lintel = NewLintel;
	if (NewLintel)
	{
		Capsule->IgnoreComponentWhenMoving(NewLintel, true);
	}
}

const FARTraversalClip& UARGaspTraversalComponent::GetClip(UAnimMontage* Montage)
{
	if (const FARTraversalClip* Found = Clips.Find(Montage))
	{
		return *Found;
	}
	return Clips.Add(Montage, ARTraversalClip::Read(*GetPlayer(), *Montage));
}

void UARGaspTraversalComponent::WarpRiseOntoLedge(UAnimMontage* Montage, const FARTraversalClip& Clip)
{
	const FMotionWarpingTarget* FrontLedge = Warping->FindWarpTarget(FrontLedgeName);
	if (!FrontLedge)
	{
		return;
	}
	const double LedgeHeight = FrontLedge->GetLocation().Z - FloorZ();
	const float SettleTime = CVarLowVault.GetValueOnGameThread() ? Clip.GetSettleTime(LedgeHeight) : Clip.RiseEnd;
	if (SettleTime <= Clip.WarpEnd || LedgeHeight - Clip.LedgeAboveRootAtWarpEnd > -FloorBlockedMinCm)
	{
		return;
	}
	// The attach bone stays on the ledge point all through these clips, so the same target is right at the later time too.
	URootMotionModifier_SkewWarp::AddRootMotionModifierSkewWarp(Warping, Montage, Clip.WarpEnd, SettleTime, FrontLedgeName,
		EWarpPointAnimProvider::Bone, FTransform::Identity, Clip.WarpBone, true, false, false);
}

void UARGaspTraversalComponent::WarpReachOntoLedge(UAnimMontage* Montage, const FARTraversalClip& Clip)
{
	PendingReachMontage = nullptr;
	const FMotionWarpingTarget* FrontLedge = Warping->FindWarpTarget(FrontLedgeName);
	const UAnimInstance* Anim = GetAnimInstance();
	if (!FrontLedge || !Anim || Clip.LedgeAboveRoot.IsEmpty())
	{
		return;
	}
	const float Now = Anim->Montage_GetPosition(Montage);
	const int32 Frame = FMath::Clamp(FMath::RoundToInt32(Now / ARTraversalClip::SampleSeconds), 0, Clip.LedgeAboveRoot.Num() - 1);
	const double Higher = FrontLedge->GetLocation().Z - FloorZ() - Clip.LedgeAboveRoot[Frame];
	const float ReachTime = Clip.GetReachTime();
	UE_LOG(LogTraversalReach, Verbose, TEXT("%s from %.3f gait %s speed %.1f higher %.1f warp end %.3f L %.3f..%.3f R %.3f..%.3f reach %.3f"),
		*Montage->GetName(), Now, *GetPlayer()->GetGait().ToString(), GetPlayer()->GetVelocity().Size2D(), Higher, Clip.WarpEnd,
		Clip.HandStart[0], Clip.HandEnd[0], Clip.HandStart[1], Clip.HandEnd[1], ReachTime);
	if (ReachTime <= Now || Higher < ReachHigherMinCm)
	{
		return;
	}
	PendingReachMontage = Montage;
	PendingReachEnd = ReachTime;
	PendingReachBone = Clip.WarpBone;
	// A hand that only passes over the edge needs the height there, and pulling the body forward as well whips the trailing leg (ADR-75).
	bPendingReachRiseOnly = Clip.GetContactTime() <= 0.f;
}

bool UARGaspTraversalComponent::CatchLedge(UAnimMontage* Montage, const FARTraversalClip& Clip)
{
	PendingReachMontage = nullptr;
	const FMotionWarpingTarget* FrontLedge = Warping->FindWarpTarget(FrontLedgeName);
	const UAnimInstance* Anim = GetAnimInstance();
	const float Now = Anim ? Anim->Montage_GetPosition(Montage) : 0.f;
	if (!FrontLedge || !Anim || Now < Clip.WarpStart || Now >= Clip.WarpEnd)
	{
		return false;
	}
	const AARPlayerCharacter* Player = GetPlayer();
	const FTransform Ledge = FrontLedge->GetTargetTrasform();
	FVector Way = Ledge.GetLocation() - Ledge.GetUnitAxis(EAxis::X) * Clip.LedgeAheadAtWarpEnd - Player->GetActorLocation();
	Way.Z = Ledge.GetLocation().Z - Clip.LedgeAboveRootAtWarpEnd - FloorZ();
	const float ClipSeconds = Clip.WarpEnd - Now;
	const float Seconds = FMath::Max<float>(ARCatch::Seconds(Way, Player->GetVelocity()), ClipSeconds);
	UARCatchWarp* Warp = UARCatchWarp::Add(*Warping, *Montage, Clip.WarpStart, Clip.WarpEnd, FrontLedgeName, Player->GetVelocity(), Seconds);
	Warp->WarpPointAnimProvider = EWarpPointAnimProvider::Bone;
	Warp->WarpPointAnimBoneName = Clip.WarpBone;
	Warp->bWarpRotation = Clip.bWarpTurns;
	UE_LOG(LogTraversalReach, Verbose, TEXT("%s catch from %.3f window %.3f..%.3f way %s velocity %s in %.3f s"),
		*Montage->GetName(), Now, Clip.WarpStart, Clip.WarpEnd, *Way.ToCompactString(), *Player->GetVelocity().ToCompactString(), Seconds);
	CatchMontage = Montage;
	CatchEnd = Clip.WarpEnd;
	CatchRate = ClipSeconds / Seconds;
	SetComponentTickEnabled(true);
	UpdateCatchRate();
	return true;
}

void UARGaspTraversalComponent::UpdateCatchRate()
{
	UAnimInstance* Anim = GetAnimInstance();
	UAnimMontage* Montage = CatchMontage.Get();
	if (!Montage || !Anim)
	{
		SetComponentTickEnabled(false);
		return;
	}
	const bool bArrived = Anim->Montage_GetPosition(Montage) >= CatchEnd;
	Anim->Montage_SetPlayRate(Montage, bArrived ? 1.f : CatchRate);
	if (bArrived)
	{
		CatchMontage = nullptr;
		SetComponentTickEnabled(false);
	}
}

void UARGaspTraversalComponent::AddPendingReachWarp(UMotionWarpingComponent* WarpingComponent)
{
	UAnimMontage* Montage = PendingReachMontage.Get();
	if (!Montage)
	{
		return;
	}
	const UAnimInstance* Anim = GetAnimInstance();
	const float Now = Anim ? Anim->Montage_GetPosition(Montage) : PendingReachEnd;
	if (!Anim || !Anim->Montage_IsPlaying(Montage) || Now >= PendingReachEnd)
	{
		PendingReachMontage = nullptr;
		return;
	}
	const bool bLedgeWarp = WarpingComponent->GetModifiers().ContainsByPredicate([Montage](const URootMotionModifier* Modifier)
	{
		const URootMotionModifier_Warp* Warp = Cast<URootMotionModifier_Warp>(Modifier);
		return Warp && Warp->Animation == Montage && Warp->WarpTargetName == FrontLedgeName;
	});
	if (!bLedgeWarp)
	{
		return;
	}
	PendingReachMontage = nullptr;
	// The attach bone stays on the ledge point all through these clips, so reaching the target at the hand's contact puts the body where the clip has it then.
	URootMotionModifier_SkewWarp* Warp = bPendingReachRiseOnly ? NewObject<UARRiseWarp>(WarpingComponent) : NewObject<URootMotionModifier_SkewWarp>(WarpingComponent);
	Warp->Animation = Montage;
	Warp->StartTime = Now;
	Warp->EndTime = PendingReachEnd;
	Warp->WarpTargetName = FrontLedgeName;
	Warp->WarpPointAnimProvider = EWarpPointAnimProvider::Bone;
	Warp->WarpPointAnimBoneName = PendingReachBone;
	Warp->bIgnoreZAxis = false;
	Warp->bWarpRotation = false;
	WarpingComponent->AddModifier(Warp);
	UE_LOG(LogTraversalReach, Verbose, TEXT("%s reach warp %.3f..%.3f"), *Montage->GetName(), Now, PendingReachEnd);
}

UPrimitiveComponent* UARGaspTraversalComponent::FindObstacle() const
{
	const FMotionWarpingTarget* FrontLedge = Warping->FindWarpTarget(FrontLedgeName);
	if (!FrontLedge)
	{
		return nullptr;
	}
	const FTransform LedgeTarget = FrontLedge->GetTargetTrasform();
	const FVector OnTop = LedgeTarget.GetLocation() + LedgeTarget.GetUnitAxis(EAxis::X) * 5.f;
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(TraversalLedge), false, GetOwner());
	GetWorld()->LineTraceSingleByChannel(Hit, OnTop + FVector(0.f, 0.f, 30.f), OnTop - FVector(0.f, 0.f, 30.f), ECC_Visibility, Params);
	return Hit.GetComponent();
}

void UARGaspTraversalComponent::BeginIK(UAnimMontage* Montage, const FARTraversalClip& Clip, UPrimitiveComponent* Obstacle)
{
	if (!Obstacle)
	{
		return;
	}
	const FTransform LedgeTarget = Warping->FindWarpTarget(FrontLedgeName)->GetTargetTrasform();
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (Clip.HasHandContact(Side))
		{
			ParkourIK->SetHand(Side, LedgeTarget.TransformPosition(Clip.HandOffset[Side]), Clip.HandStart[Side], Clip.HandEnd[Side]);
		}
	}
	ParkourIK->SetLedge(Obstacle, LedgeTarget.GetUnitAxis(EAxis::X));
	// GASP clips already plant the feet on the wall, so extra pull drives the thighs into it (ADR-22).
	ParkourIK->SetPullFeetToWall(false);
	// Compatible UEFN montages keep the original rig path. Resolve residual intersections on native clips.
	const USkeletalMesh* Mesh = GetPlayer()->GetMesh()->GetSkeletalMeshAsset();
	ParkourIK->Begin(Montage, HandContactRampSeconds, Mesh && Mesh->GetSkeleton() == Montage->GetSkeleton());
}

void UARGaspTraversalComponent::BeginSprintEase(UAnimMontage* Montage, const FARTraversalClip& Clip)
{
	const UAnimInstance* Anim = GetAnimInstance();
	EaseEntrySpeed = GetPlayer()->GetVelocity().Size2D();
	if (EaseEntrySpeed < ARParkour::SprintEntryMinSpeed || !Anim)
	{
		return;
	}
	EaseMontage = Montage;
	EaseClipSpeed = Clip.GetApproachSpeed(Anim->Montage_GetPosition(Montage));
	EaseStartTime = GetWorld()->GetTimeSeconds();
	SetComponentTickEnabled(true);
	UpdateSprintEase();
}

void UARGaspTraversalComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UpdatePlayRate();
}

void UARGaspTraversalComponent::UpdatePlayRate()
{
	CatchMontage.IsValid() ? UpdateCatchRate() : UpdateSprintEase();
}

void UARGaspTraversalComponent::UpdateSprintEase()
{
	UAnimMontage* Montage = EaseMontage.Get();
	UAnimInstance* Anim = GetAnimInstance();
	const FMotionWarpingTarget* FrontLedge = Warping ? Warping->FindWarpTarget(FrontLedgeName) : nullptr;
	if (!Montage || !Anim || !FrontLedge || !Anim->Montage_IsPlaying(Montage))
	{
		SetComponentTickEnabled(false);
		return;
	}
	const float Seconds = GetWorld()->TimeSince(EaseStartTime);
	const float LedgeDistance = FVector::Dist2D(FrontLedge->GetLocation(), GetPlayer()->GetActorLocation());
	const float WarpScale = GetClip(Montage).GetWarpScale(Anim->Montage_GetPosition(Montage), LedgeDistance);
	Anim->Montage_SetPlayRate(Montage, ARParkour::SprintEntryPlayRate(EaseEntrySpeed, EaseClipSpeed * WarpScale, Seconds));
	if (Seconds >= ARParkour::SprintEntrySeconds)
	{
		SetComponentTickEnabled(false);
	}
}

bool UARGaspTraversalComponent::LeaveEarly()
{
	AARPlayerCharacter* Player = GetPlayer();
	UAnimInstance* Anim = GetAnimInstance();
	UAnimMontage* Montage = Player->GetCurrentMontage();
	if (!Player->IsDoingTraversal() || !Anim || !Montage || !ARTraversalClip::InBlendOutWindow(*Montage, Anim->Montage_GetPosition(Montage)))
	{
		return false;
	}
	// An interrupted montage is what makes the traversal component hand the character back.
	Anim->Montage_StopWithBlendSettings(FMontageBlendSettings(0.2f), Montage);
	return true;
}
