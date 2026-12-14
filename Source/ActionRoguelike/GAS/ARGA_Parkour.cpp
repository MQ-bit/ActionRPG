// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_Parkour.h"

#include "ActionRoguelike.h"
#include "AbilitySystemComponent.h"
#include "Character/ARCharacterMovementComponent.h"
#include "Character/ARParkourIKComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/ARPlayerAnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "MotionWarpingComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GAS/ARAbilityTask_ParkourMove.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARParkourProbe.h"
#include "Character/ARPlayerCharacter.h"

namespace
{
	/** A matched start leaves at least this much of the approach to play (s). */
	constexpr float MinMatchedApproachSeconds = 0.05f;
	/** The blend-out of a clip that ends early because the player moves (s). */
	constexpr float MoveCancelBlendSeconds = 0.25f;
	TAutoConsoleVariable<int32> CVarStopExit(TEXT("ar.Parkour.StopExit"), 1, TEXT("1 (default) ends a parkour move that stops (no direction held) with the clip's exit: the rest of the clip and a pose-matched stop clip. 0 blends the clip's last pose into the idle."));
	TAutoConsoleVariable<int32> CVarCloseWall(TEXT("ar.Parkour.CloseWall"), 2, TEXT("A tall mantle (150 cm and up) closer than 80 cm to the wall: 1 skips the move (a plain jump), 0 plays the clip from a late start (the body goes 10-20 cm into the wall), 2 (default) walks a step backwards first when standing or slow (else skips the move)."));
	/** CloseWall 2: the wall distance the step back aims for (cm), the longest step (cm), the walking speed backwards (cm/s) and the speed above which there is no step back (cm/s). */
	constexpr float StepBackTargetWallCm = 85.f;
	constexpr float StepBackMaxCm = 40.f;
	constexpr float StepBackWalkSpeed = 170.f;
	constexpr float StepBackMaxSpeed = 150.f;
	void SetWalkSpeedCap(const ACharacter* Character, float CapCmPerSecond)
	{
		if (UARCharacterMovementComponent* Movement = Cast<UARCharacterMovementComponent>(Character->GetCharacterMovement()))
		{
			Movement->SetWalkSpeedCap(CapCmPerSecond);
		}
	}
	TAutoConsoleVariable<int32> CVarMatchFeet(TEXT("ar.Parkour.MatchFeet"), 1, TEXT("1 compares the feet with the clip's feet when picking the start of a matched parkour move, 0 leaves them out."));
	/** Moving at least this fast (cm/s), a press that is too far from the wall waits until the character has run closer. */
	constexpr float BufferMinSpeed = 120.f;
	/**
	 * The approach warp absorbs up to this much (cm) more distance to the wall than the clip's reference distance. A wall farther
	 * than that is run up to first (moving) or not parkoured at all (standing). A move without a clip starts at most this far from touching the wall.
	 */
	constexpr float GlideMaxCm = 60.f;
	/** Step of the search for a mantle top's far edge beyond the probed depth (cm). */
	constexpr float FarEdgeStepCm = 5.f;
	TAutoConsoleVariable<int32> CVarSwingClearance(TEXT("ar.Parkour.SwingClearance"), 1, TEXT("1 (default) leaves the lowering of a vault started at its takeoff over a lower obstacle to the landing window (ADR-26), 0 lowers the body evenly through the back-ledge window."));

	ARParkour::EMove ClipMove(const FARParkourClip& Clip)
	{
		return Clip.Move == EARParkourMoveKind::Mantle ? ARParkour::EMove::Mantle : ARParkour::EMove::Vault;
	}

	/** Root travel of a clip's exit (cm): its tail, then its stop clip from StopStart. */
	float ExitTravelCm(const UAnimMontage* Tail, const UAnimMontage* Stop, float StopStart)
	{
		const FAnimExtractContext Context(0.0, true);
		float Distance = 0.f;
		if (Tail)
		{
			Distance += static_cast<float>(Tail->ExtractRootMotionFromTrackRange(0.f, Tail->GetPlayLength(), Context).GetTranslation().Size2D());
		}
		if (Stop)
		{
			Distance += static_cast<float>(Stop->ExtractRootMotionFromTrackRange(StopStart, Stop->GetPlayLength(), Context).GetTranslation().Size2D());
		}
		return Distance;
	}
}

UARGA_Parkour::UARGA_Parkour()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	SetAssetTags(FGameplayTagContainer(TAG_Ability_Parkour.GetTag()));
	ActivationOwnedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Attacking.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Throwing.GetTag());
}

bool UARGA_Parkour::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	FProbeResult Result;
	const bool bBase = Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
	const bool bProbed = bBase && Probe(ActorInfo, Result);
	const bool bFar = bProbed && IsTooFar(Result, ActorInfo);
	if (bBase && (!bProbed || bFar))
	{
		UE_LOG(LogAR, Verbose, TEXT("[Parkour] cannot start: probe %s, too far %s (wall %.0f cm, height %.0f)"), bProbed ? TEXT("ok") : TEXT("failed"), bFar ? TEXT("yes") : TEXT("no"), bProbed ? Result.WallDistance : 0.f, bProbed ? Result.Height : 0.f);
	}
	else if (!bBase)
	{
		UE_LOG(LogAR, Verbose, TEXT("[Parkour] cannot start: the ability itself is blocked (tags, cost, already running)"));
	}
	return bProbed && !bFar
		&& !(ARParkour::MantleTooClose(Result.Move, Result.Height, Result.WallDistance)
			&& (CVarCloseWall.GetValueOnGameThread() == 1
				|| (CVarCloseWall.GetValueOnGameThread() == 2 && ActorInfo && ActorInfo->AvatarActor.IsValid() && ActorInfo->AvatarActor->GetVelocity().Size2D() > StepBackMaxSpeed)));
}

int32 UARGA_Parkour::PickClipIndex(const FProbeResult& Result, const ACharacter* Character) const
{
	return PickClipIndex(Result, ARParkour::VariantForSpeed(Character->GetVelocity().Size2D()));
}

int32 UARGA_Parkour::PickClipIndex(const FProbeResult& Result, ARParkour::EVariant Variant) const
{
	TArray<ARParkour::FClipRule> Rules;
	Rules.Reserve(Clips.Num());
	for (const FARParkourClip& Clip : Clips)
	{
		Rules.Add({ClipMove(Clip),
			Clip.MinHeight, Clip.MaxHeight, static_cast<ARParkour::EVariant>(Clip.Variant)});
	}
	return ARParkour::PickClip(Rules, Result.Move, Result.Height, Variant);
}

bool UARGA_Parkour::IsTooFar(const FProbeResult& Result, const FGameplayAbilityActorInfo* ActorInfo) const
{
	const ACharacter* Character = ActorInfo ? Cast<ACharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	if (!Character)
	{
		return false;
	}
	const int32 Index = PickClipIndex(Result, Character);
	if (Index == INDEX_NONE)
	{
		// The interpolated move has no run-up or flight pose: from farther away it glides the capsule across the gap in the running pose.
		return Result.WallDistance - Character->GetCapsuleComponent()->GetScaledCapsuleRadius() > GlideMaxCm;
	}
	const float Excess = Result.WallDistance - StartReferenceCm(Clips[Index], Character->GetVelocity().Size2D());
	return Excess > GlideMaxCm;
}

float UARGA_Parkour::StartReferenceCm(const FARParkourClip& Clip, float Speed) const
{
	UAnimMontage* Montage = Clip.ApproachEnd > Clip.StartPosition && SkipsApproach(Clip, Speed) ? Clip.Montage.LoadSynchronous() : nullptr;
	if (!Montage)
	{
		return Clip.ReferenceDistanceCm;
	}
	return Clip.ReferenceDistanceCm - static_cast<float>(Montage->ExtractRootMotionFromTrackRange(Clip.StartPosition, Clip.ApproachEnd, FAnimExtractContext(0.0, true)).GetTranslation().Size2D());
}

bool UARGA_Parkour::SkipsApproach(const FARParkourClip& Clip, float Speed) const
{
	return ARParkour::StartsAtTakeoff(ClipMove(Clip), static_cast<ARParkour::EVariant>(Clip.Variant), Speed, SprintMinSpeed);
}

bool UARGA_Parkour::ShouldBufferJump(float MaxWaitSeconds) const
{
	FProbeResult Result;
	const ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	// Only a running character waits: a standing one too far from the wall just jumps.
	const float Speed = Character ? Character->GetVelocity().Size2D() : 0.f;
	if (!Character || !CurrentActorInfo || Speed < BufferMinSpeed || !Probe(CurrentActorInfo, Result))
	{
		return false;
	}
	const int32 Index = PickClipIndex(Result, Character);
	const float RunUpCm = Index != INDEX_NONE ? Result.WallDistance - StartReferenceCm(Clips[Index], Speed) - GlideMaxCm : 0.f;
	if (Index == INDEX_NONE || !ARParkour::ReachesClipInTime(RunUpCm, Speed, MaxWaitSeconds))
	{
		return false;
	}
	// Waiting over a gap would run the character off its ledge before the move could start: the press jumps now instead.
	// A sphere as wide as the capsule, swept down every half radius: a gap the capsule rests across still counts as floor.
	const FVector Forward = Character->GetActorForwardVector().GetSafeNormal2D();
	const float Radius = Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float Step = Radius * 0.5f;
	const double FeetZ = Character->GetActorLocation().Z - Result.HalfHeight;
	const float Drop = Character->GetCharacterMovement()->MaxStepHeight;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARParkourBufferFloor), false, Character);
	for (float Along = Step; Along < RunUpCm + Step; Along += Step)
	{
		const FVector Point = Character->GetActorLocation() + Forward * FMath::Min(Along, RunUpCm);
		FHitResult Support;
		if (!GetWorld()->SweepSingleByChannel(Support, FVector(Point.X, Point.Y, FeetZ + Radius + 5.0), FVector(Point.X, Point.Y, FeetZ + Radius - Drop),
			FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(Radius), Params))
		{
			return false;
		}
	}
	return true;
}

void UARGA_Parkour::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	FProbeResult Result;
	if (!Probe(ActorInfo, Result) || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (CVarCloseWall.GetValueOnGameThread() == 2 && ARParkour::MantleTooClose(Result.Move, Result.Height, Result.WallDistance))
	{
		BeginStepBack(Result);
		return;
	}
	BeginMove(Result);
}

void UARGA_Parkour::BeginMove(const FProbeResult& Result)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	ActiveMove = Result.Move;
	Avatar->SetActorRotation(Result.Facing);
	BeginCameraOverride(Avatar, Result.Move == ARParkour::EMove::Mantle ? MantleCameraRaiseCm : 0.f);

	if (!TryStartMontage(Result))
	{
		StartInterpolatedMove(Result);
	}
}

void UARGA_Parkour::BeginStepBack(const FProbeResult& Result)
{
	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	Character->SetActorRotation(Result.Facing);
	Movement->StopMovementImmediately();
	// Walk backwards facing the wall: the body must not turn toward the movement (the lock-on strafe does the same).
	bSavedOrientToMovement = Movement->bOrientRotationToMovement;
	Movement->bOrientRotationToMovement = false;
	SetWalkSpeedCap(Character, StepBackWalkSpeed);
	bStepBackActive = true;
	StepBackTicks = 0;
	StepBackTotal = FMath::Clamp(StepBackTargetWallCm - Result.WallDistance, 0.f, StepBackMaxCm);
	StepBackFrom = Character->GetActorLocation();
	StepBackDirection = -Result.Inward.GetSafeNormal2D();
	UE_LOG(LogAR, Verbose, TEXT("[Parkour] step back %.0f cm walking %.0f cm/s (wall %.0f cm)"), StepBackTotal, StepBackWalkSpeed, Result.WallDistance);
	Character->GetWorld()->GetTimerManager().SetTimer(StepBackTimer, this, &UARGA_Parkour::StepBackTick, 0.001f, true);
}

void UARGA_Parkour::EndStepBack()
{
	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!bStepBackActive || !Character)
	{
		return;
	}
	bStepBackActive = false;
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	Movement->bOrientRotationToMovement = bSavedOrientToMovement;
	SetWalkSpeedCap(Character, 0.f);
	Movement->StopMovementImmediately();
	Character->GetWorld()->GetTimerManager().ClearTimer(StepBackTimer);
}

void UARGA_Parkour::StepBackTick()
{
	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character || !IsActive())
	{
		return;
	}
	const float Travelled = static_cast<float>(FVector::DotProduct(Character->GetActorLocation() - StepBackFrom, StepBackDirection));
	// Ends when the distance is walked, or after 1.5 s (something in the way). The timer runs several times per frame (it catches up), so every frame gets the input (a frame without it brakes).
	if (Travelled < StepBackTotal - 1.f && ++StepBackTicks < 1500)
	{
		Character->GetCharacterMovement()->AddInputVector(StepBackDirection, true);
		return;
	}
	EndStepBack();
	FProbeResult Fresh;
	if (Probe(CurrentActorInfo, Fresh))
	{
		BeginMove(Fresh);
	}
	else
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
	}
}

void UARGA_Parkour::StartInterpolatedMove(const FProbeResult& Result)
{
	const float Duration = Result.Move == ARParkour::EMove::Vault ? VaultDuration : MantleDuration;
	UARAbilityTask_ParkourMove* Move = UARAbilityTask_ParkourMove::ParkourMove(this, Result.Target, Result.ApexZ, Duration);
	Move->OnFinished.AddDynamic(this, &UARGA_Parkour::OnMoveFinished);
	Move->OnBlocked.AddDynamic(this, &UARGA_Parkour::OnMoveBlocked);
	Move->ReadyForActivation();
}

bool UARGA_Parkour::MatchStart(const FARParkourClip& Clip, UAnimMontage* Montage, const FProbeResult& Result, const ACharacter* Character,
	float& OutStart, float& OutReference, float& OutCost, float& OutFootError) const
{
	if (!Montage || !Character || Clip.ApproachEnd <= MinMatchedApproachSeconds)
	{
		return false;
	}

	const FAnimExtractContext Context(0.0, true);
	auto Travel = [&](float From, float To)
	{
		return To > From ? static_cast<float>(Montage->ExtractRootMotionFromTrackRange(From, To, Context).GetTranslation().Size2D()) : 0.f;
	};
	// The approach ends with the capsule AtApproachEnd from the wall whatever the start time, so only the part of the approach played changes.
	const float ReferenceAtZero = Clip.ReferenceDistanceCm + Travel(0.f, Clip.StartPosition);
	const float AtApproachEnd = ReferenceAtZero - Travel(0.f, Clip.ApproachEnd);
	constexpr float Step = 1.f / 30.f;
	TArray<ARParkour::FStartCandidate> Candidates;
	int32 Frame = 0;
	for (float Time = 0.f; Time <= Clip.ApproachEnd - MinMatchedApproachSeconds; Time += Step, ++Frame)
	{
		ARParkour::FStartCandidate Candidate;
		Candidate.Time = Time;
		Candidate.Remaining = Travel(Time, Clip.ApproachEnd);
		Candidate.Speed = Travel(Time, Time + Step) / Step * Clip.PlayRate;
		if (Clip.FootPose.IsValidIndex(Frame))
		{
			Candidate.Feet = Clip.FootPose[Frame];
			Candidate.bHasFeet = true;
		}
		Candidates.Add(Candidate);
	}

	// The character's feet now, the way the clip's feet are stored: in the move direction from the capsule, height above the floor.
	FVector4 Query(0.0, 0.0, 0.0, 0.0);
	bool bHasQuery = false;
	const USkeletalMeshComponent* Mesh = Character->GetMesh();
	if (Mesh && Mesh->DoesSocketExist(TEXT("foot_l")) && Mesh->DoesSocketExist(TEXT("foot_r")))
	{
		const FVector Forward = Result.Inward.GetSafeNormal2D();
		const FVector Origin = Character->GetActorLocation();
		const double Floor = Origin.Z - Result.HalfHeight;
		const FVector Left = Mesh->GetSocketLocation(TEXT("foot_l"));
		const FVector Right = Mesh->GetSocketLocation(TEXT("foot_r"));
		Query = FVector4(FVector::DotProduct(Left - Origin, Forward), Left.Z - Floor, FVector::DotProduct(Right - Origin, Forward), Right.Z - Floor);
		bHasQuery = true;
	}

	const int32 Best = ARParkour::ChooseStart(Candidates, Result.WallDistance - AtApproachEnd, Character->GetVelocity().Size2D(), &OutCost,
		bHasQuery && CVarMatchFeet.GetValueOnGameThread() != 0 ? &Query : nullptr);
	if (Best == INDEX_NONE)
	{
		return false;
	}
	OutStart = Candidates[Best].Time;
	OutReference = ReferenceAtZero - Travel(0.f, OutStart);
	// The mean difference between the character's feet and the clip's feet at the picked start (cm), -1 when not known: what the blend has to bridge.
	OutFootError = -1.f;
	if (bHasQuery && Candidates[Best].bHasFeet)
	{
		const FVector4 Diff = Query - Candidates[Best].Feet;
		OutFootError = static_cast<float>(FMath::Sqrt((Diff.X * Diff.X + Diff.Y * Diff.Y + Diff.Z * Diff.Z + Diff.W * Diff.W) / 4.0));
	}
	return true;
}

int32 UARGA_Parkour::BestMatchedClip(const FProbeResult& Result, const ACharacter* Character, int32 Index) const
{
	int32 Best = Index;
	float BestCost = MAX_flt;
	const float Speed = Character->GetVelocity().Size2D();
	// Over a low obstacle a clip of the character's own pace wins and a slower one is only the fallback; a tall wall is a climb at any pace (ADR-9).
	const bool bKeepPace = Result.Height < ARParkour::TallMantleMinHeight;
	bool bBestOwnPace = false;
	for (int32 Other = 0; Other < Clips.Num(); ++Other)
	{
		const FARParkourClip& Candidate = Clips[Other];
		const ARParkour::EMove Move = ClipMove(Candidate);
		const ARParkour::EVariant Variant = static_cast<ARParkour::EVariant>(Candidate.Variant);
		const bool bOwnPace = bKeepPace && Variant == ARParkour::VariantForSpeed(Speed);
		if (!Candidate.bMatchStart || Move != Result.Move || Result.Height < Candidate.MinHeight || Result.Height > Candidate.MaxHeight
			|| !ARParkour::VariantAllowedForSpeed(Variant, Speed) || (bBestOwnPace && !bOwnPace))
		{
			continue;
		}
		float Start = 0.f;
		float Reference = 0.f;
		float Cost = 0.f;
		float FootError = 0.f;
		if (MatchStart(Candidate, Candidate.Montage.LoadSynchronous(), Result, Character, Start, Reference, Cost, FootError)
			&& ((bOwnPace && !bBestOwnPace) || Cost < BestCost))
		{
			Best = Other;
			BestCost = Cost;
			bBestOwnPace = bOwnPace;
		}
	}
	return Best;
}

bool UARGA_Parkour::TryStartMontage(const FProbeResult& Result)
{
	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UMotionWarpingComponent* Warp = Character ? Character->FindComponentByClass<UMotionWarpingComponent>() : nullptr;
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	UAnimInstance* AnimInstance = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
	if (Clips.IsEmpty() || !Warp || !ASC || !AnimInstance)
	{
		return false;
	}

	int32 Index = PickClipIndex(Result, Character);
	if (Index != INDEX_NONE && Clips[Index].bMatchStart)
	{
		Index = BestMatchedClip(Result, Character, Index);
	}
	if (Index == INDEX_NONE || !Clips[Index].Montage.LoadSynchronous())
	{
		return false;
	}

	return PlayClip(Result, Index);
}

struct UARGA_Parkour::FClipPlay
{
	int32 Index;
	const FARParkourClip& Clip;
	UAnimMontage& Montage;
	const FProbeResult& Result;
	ACharacter& Character;
	float StartPosition = Clip.StartPosition;
	float ReferenceDistance = Clip.ReferenceDistanceCm;
	float Speed = 0.f;
	/** ResolveStart skipped the approach: the clip starts at its takeoff (ADR-11). */
	bool bAtTakeoff = false;

	FVector Forward() const { return Result.Inward.GetSafeNormal2D(); }

	FVector MovedTo(float Time) const
	{
		return Montage.ExtractRootMotionFromTrackRange(StartPosition, Time, FAnimExtractContext(0.0, true)).GetTranslation();
	}

	/** How far past the front edge the root is once it has moved this much (cm). */
	float PastEdge(const FVector& Moved) const { return static_cast<float>(Moved.Size2D()) - ReferenceDistance; }

	FVector CenterAfter(const FVector& Moved, float Past, float FloorZ, float LedgeShift) const
	{
		const FVector Ahead = Forward();
		return FVector(Result.FrontEdgePoint.X + Ahead.X * Past, Result.FrontEdgePoint.Y + Ahead.Y * Past,
			FloorZ + static_cast<float>(Moved.Z) + LedgeShift + Result.HalfHeight);
	}

	/** The clip's root speed at its start (cm/s). */
	float ClipSpeed() const { return MovedTo(StartPosition + 1.f / 30.f).Size2D() * 30.f; }

	bool FloorUnder(const FVector& Center, FHitResult& Support) const
	{
		return ARParkourProbe::FloorUnder(Character, Result.HalfHeight, Center, Support);
	}
};

bool UARGA_Parkour::PlayClip(const FProbeResult& Result, int32 Index)
{
	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UMotionWarpingComponent* Warp = Character ? Character->FindComponentByClass<UMotionWarpingComponent>() : nullptr;
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	UAnimInstance* AnimInstance = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
	UAnimMontage* Montage = Clips.IsValidIndex(Index) ? Clips[Index].Montage.LoadSynchronous() : nullptr;
	if (!Montage || !Warp || !ASC || !AnimInstance)
	{
		return false;
	}

	const FARParkourClip& Clip = Clips[Index];
	FClipPlay Play{Index, Clip, *Montage, Result, *Character};
	ResolveStart(Play);
	AddLedgeWarps(Play, *Warp);
	FVector RigidCenter = FVector::ZeroVector;
	int32 StandIndex = INDEX_NONE;
	const bool bRigid = PlanRigidEnd(Play, RigidCenter, StandIndex);
	if (StandIndex != INDEX_NONE)
	{
		Warp->RemoveWarpTarget(ARParkour::ApproachWarpTargetName());
		Warp->RemoveWarpTarget(ARParkour::BackLedgeWarpTargetName());
		return PlayClip(Result, StandIndex);
	}

	UE_LOG(LogAR, Verbose, TEXT("[Parkour] clip %d wall %.0f cm (reference %.0f): start %.2f s%s speed %.0f"), Index, Result.WallDistance, Play.ReferenceDistance,
		Play.StartPosition, Clip.bMatchStart ? TEXT(" (matched)") : TEXT(""), Character->GetVelocity().Size2D());
	FVector Landing = ShiftedLanding(Play);
	if (bRigid)
	{
		Landing = RigidCenter;
	}
	// A rigid end plays on as made after the ledge windows (x/y), only its end height eased to the real top. Otherwise the warp target is
	// where the feet end up (the warp notify warps to the feet location).
	const float FeetAboveTarget = bRigid ? 0.f : Clip.WarpOffsetZCm;
	Warp->AddOrUpdateWarpTargetFromLocationAndRotation(ARParkour::WarpTargetName(), Landing - FVector(0.f, 0.f, Result.HalfHeight - FeetAboveTarget), Result.Facing);
	return StartClipMontage(Play, Landing, *Warp, *ASC, *AnimInstance);
}

void UARGA_Parkour::ResolveStart(FClipPlay& Play) const
{
	const FARParkourClip& Clip = Play.Clip;
	const FProbeResult& Result = Play.Result;
	// A tall mantle very close to the wall starts late in the clip (the start match skips the approach it has no room for), also for the clips that are not matched otherwise.
	if (Clip.bMatchStart || ARParkour::MantleTooClose(Result.Move, Result.Height, Result.WallDistance))
	{
		float MatchedStart = 0.f;
		float MatchedReference = 0.f;
		float MatchCost = 0.f;
		float FootError = -1.f;
		if (MatchStart(Clip, &Play.Montage, Result, &Play.Character, MatchedStart, MatchedReference, MatchCost, FootError))
		{
			Play.StartPosition = MatchedStart;
			Play.ReferenceDistance = MatchedReference;
			UE_LOG(LogAR, Verbose, TEXT("[Parkour] match: start %.2f s, cost %.2f, feet %.1f cm off"), MatchedStart, MatchCost, FootError);
		}
	}

	Play.Speed = Play.Character.GetVelocity().Size2D();
	// A sprint or a late press starts the run vault at its takeoff (the clip's run-up is slower than a sprint, ADR-11); the back-ledge window
	// stretches or shortens the jump. A jogging mantle keeps its approach: its hands must reach the edge (MantleTooClose).
	if (Clip.ApproachEnd > Play.StartPosition)
	{
		const float Travel = Play.MovedTo(Clip.ApproachEnd).Size2D();
		const bool bSprint = SkipsApproach(Clip, Play.Speed);
		const bool bLateVault = Result.Move == ARParkour::EMove::Vault && ARParkour::VariantForSpeed(Play.Speed) == ARParkour::EVariant::Run
			&& Play.ReferenceDistance - Travel > Result.WallDistance;
		if (bSprint || bLateVault)
		{
			UE_LOG(LogAR, Verbose, TEXT("[Parkour] %s: start at the takeoff %.2f s, %.0f cm from it"), bSprint ? TEXT("sprint") : TEXT("late press"),
				Clip.ApproachEnd, Result.WallDistance - (Play.ReferenceDistance - Travel));
			Play.StartPosition = Clip.ApproachEnd;
			Play.ReferenceDistance -= Travel;
			Play.bAtTakeoff = true;
		}
	}
}

void UARGA_Parkour::AddLedgeWarps(const FClipPlay& Play, UMotionWarpingComponent& Warp) const
{
	const FARParkourClip& Clip = Play.Clip;
	const FProbeResult& Result = Play.Result;
	const FVector Forward = Play.Forward();
	// The approach window of the montage warps the root to where the clip has it when the approach ends, measured from the wall:
	// the clip's reference distance minus the root motion it plays until then. Whatever the real distance, the climb part of the
	// clip then starts from the geometry it was made for.
	if (Clip.ApproachEnd > Play.StartPosition)
	{
		const float Travel = Play.MovedTo(Clip.ApproachEnd).Size2D();
		// Closer to the wall than the clip's approach ends: the capsule holds its place instead of backing away from the wall.
		const float AtEnd = FMath::Min(Play.ReferenceDistance - Travel, Result.WallDistance);
		// The warp scales the root travel of the approach by (distance to cover now) / (distance the clip covers): 1 plays it as authored.
		const float Needed = Result.WallDistance - AtEnd;
		const float ClipSpeed = Play.ClipSpeed();
		UE_LOG(LogAR, Verbose, TEXT("[Parkour] approach: start %.2f s, %.0f cm to cover, the clip covers %.0f (scale %.2f), clip speed %.0f, speed now %.0f"),
			Play.StartPosition, Needed, Travel, Travel > UE_KINDA_SMALL_NUMBER ? Needed / Travel : 0.f, ClipSpeed, Play.Character.GetVelocity().Size2D());
		const FVector Feet(Result.FrontEdgePoint.X - Forward.X * AtEnd, Result.FrontEdgePoint.Y - Forward.Y * AtEnd, Play.Character.GetActorLocation().Z - Result.HalfHeight);
		Warp.AddOrUpdateWarpTargetFromLocationAndRotation(ARParkour::ApproachWarpTargetName(), Feet, Result.Facing);
	}

	// The back-ledge window warps the body to where the clip has it while the hands are on the top (GASP's BackLedge): along the move
	// direction measured from the front edge, in height the clip's rise plus the difference between this obstacle's height and the
	// authored one (not yet for a lower obstacle vaulted from the takeoff, HoldsBackLedgeLowering). The depth of the obstacle only matters
	// after that, for the target window.
	if (Clip.BackLedgeEnd > Clip.ApproachEnd && Clip.AuthoredHeightCm > 0.f)
	{
		const FVector Moved = Play.MovedTo(Clip.BackLedgeEnd);
		const float Past = Play.PastEdge(Moved);
		const FVector Feet(Result.FrontEdgePoint.X + Forward.X * Past, Result.FrontEdgePoint.Y + Forward.Y * Past,
			Play.Character.GetActorLocation().Z - Result.HalfHeight + static_cast<float>(Moved.Z) + (HoldsBackLedgeLowering(Play) ? 0.f : Result.Height - Clip.AuthoredHeightCm));
		Warp.AddOrUpdateWarpTargetFromLocationAndRotation(ARParkour::BackLedgeWarpTargetName(), Feet, Result.Facing);
	}
}

bool UARGA_Parkour::HoldsBackLedgeLowering(const FClipPlay& Play) const
{
	return CVarSwingClearance.GetValueOnGameThread() != 0 && Play.Result.Move == ARParkour::EMove::Vault && Play.bAtTakeoff
		&& Play.Clip.AuthoredHeightCm > Play.Result.Height;
}

bool UARGA_Parkour::PlanRigidEnd(const FClipPlay& Play, FVector& OutCenter, int32& OutStandIndex)
{
	const FARParkourClip& Clip = Play.Clip;
	const FProbeResult& Result = Play.Result;
	RunThroughEnd = 0.f;
	bRunsOffTop = false;
	bCoastsToStop = false;
	OutStandIndex = INDEX_NONE;
	const bool bHasRigidEnd = Clip.bRigidAfterLedge && Clip.BackLedgeEnd > Clip.ApproachEnd && Clip.AuthoredHeightCm > 0.f;
	if (!bHasRigidEnd)
	{
		return false;
	}

	// GASP-style: where the unwarped rest of the clip ends once it is registered on the ledge (the same registration as the back-ledge target,
	// at the end of the clip). The capsule must fit there, on the top; if not the landing warp is used.
	const FVector MovedEnd = Play.MovedTo(Play.Montage.GetPlayLength());
	const float PastEnd = Play.PastEdge(MovedEnd);
	const float FloorZ = Play.Character.GetActorLocation().Z - Result.HalfHeight;
	// A vault lands back on the floor, so the ledge height difference applies only to a mantle's end on the top.
	const float LedgeShift = Result.Move == ARParkour::EMove::Mantle ? Result.Height - Clip.AuthoredHeightCm : 0.f;
	OutCenter = Play.CenterAfter(MovedEnd, PastEnd, FloorZ, LedgeShift);
	FHitResult Support;
	const bool bSupported = Play.FloorUnder(OutCenter, Support);
	const bool bFitsTop = Result.Move != ARParkour::EMove::Mantle || PastEnd + Play.Character.GetCapsuleComponent()->GetScaledCapsuleRadius() <= Result.TopDepth;
	bool bRigid = bSupported && bFitsTop && !CapsuleBlockedAt(OutCenter);
	if (bRigid)
	{
		// The clip's own end height is a few cm off the real top: the last window warps only that height (x/y stay as the clip made them),
		// otherwise the capsule drops to the floor in one frame when the montage ends.
		OutCenter.Z = Support.ImpactPoint.Z + Result.HalfHeight + 2.f; // the same clearance as the probe's targets
	}
	// A run clip overshoots a short top; with a direction held the move ends at MoveCancelFrom, so the clip only has to fit the top
	// up to there and plays as made (ADR-7).
	const AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(&Play.Character);
	if (!bRigid && Result.Move == ARParkour::EMove::Mantle && Clip.MoveCancelFrom > Play.StartPosition && Player)
	{
		const FVector MovedCancel = Play.MovedTo(Clip.MoveCancelFrom);
		const float PastCancel = Play.PastEdge(MovedCancel);
		FVector CancelCenter = Play.CenterAfter(MovedCancel, PastCancel, FloorZ, LedgeShift);
		const bool bCancelOnTop = Play.FloorUnder(CancelCenter, Support);
		if (bCancelOnTop)
		{
			CancelCenter.Z = Support.ImpactPoint.Z + Result.HalfHeight + 2.f;
		}
		if (bCancelOnTop && Player->IsMoveInputHeld())
		{
			if (!CapsuleBlockedAt(CancelCenter))
			{
				RunThroughEnd = Clip.MoveCancelFrom;
				OutCenter.Z = CancelCenter.Z;
			}
			UE_LOG(LogAR, Verbose, TEXT("[Parkour] run-through: %.0f cm past the edge at %.2f s, on the top -> %s"), PastCancel, Clip.MoveCancelFrom, RunThroughEnd > 0.f ? TEXT("rigid until then") : TEXT("landing warp"));
		}
		else
		{
			PlanShortTop(Play, CancelCenter, bCancelOnTop, PastCancel, PastEnd, OutCenter, OutStandIndex);
			if (OutStandIndex != INDEX_NONE)
			{
				return false;
			}
		}
		bRigid = RunThroughEnd > 0.f;
	}
	UE_LOG(LogAR, Verbose, TEXT("[Parkour] rigid end: %.0f cm past the edge, supported %d, fits the top %d (top depth %.0f) -> %s"), PastEnd, bSupported, bFitsTop, Result.TopDepth, bRigid ? TEXT("rigid") : TEXT("landing warp"));
	return bRigid;
}

void UARGA_Parkour::PlanShortTop(const FClipPlay& Play, const FVector& CancelCenter, bool bCancelOnTop, float PastCancel, float PastEnd, FVector& InOutCenter, int32& OutStandIndex)
{
	// The clip is never squeezed onto the top (ADR-7, Docs/features/parkour/decisions.md): coast to a stop, off the far side, or the standing clip.
	const FARParkourClip& Clip = Play.Clip;
	const FProbeResult& Result = Play.Result;
	const FVector Forward = Play.Forward();
	const float Radius = Play.Character.GetCapsuleComponent()->GetScaledCapsuleRadius();
	const UCharacterMovementComponent* Movement = Play.Character.GetCharacterMovement();
	const FVector EdgeCenter = Result.FrontEdgePoint + FVector(0.f, 0.f, Result.HalfHeight + 2.f);
	const float LandingPast = static_cast<float>(FVector::DotProduct(Result.Target - Result.FrontEdgePoint, Forward)) + FMath::Max(Clip.WarpOffsetForwardCm, 0.f);
	const float Exit = ExitTravelCm(Clip.ExitTailMontage.LoadSynchronous(), Clip.ExitStopMontage.LoadSynchronous(), Clip.ExitStopStart);
	// The slide after the handover, plus what the 30 Hz end check can be late by and a hand of slack.
	const float Friction = (Movement->bUseSeparateBrakingFriction ? Movement->BrakingFriction : Movement->GroundFriction) * Movement->BrakingFrictionFactor;
	const float Coast = ARParkour::BrakingDistance(Play.Speed, Friction, Movement->BrakingDecelerationWalking) + Play.Speed / 30.f + 10.f;
	const float StopNeeds = LandingPast + Exit + Radius;
	const float CoastNeeds = PastCancel + Coast + Radius;
	// The probe measures the top only as far as a landing needs.
	const float ScanTo = FMath::Max3(PastEnd, StopNeeds, CoastNeeds);
	float FarEdge = Result.TopDepth;
	FHitResult Support;
	while (FarEdge < ScanTo && Play.FloorUnder(EdgeCenter + Forward * (FarEdge + FarEdgeStepCm), Support))
	{
		FarEdge += FarEdgeStepCm;
	}
	const bool bRoomToStop = bCancelOnTop && StopNeeds <= FarEdge;
	// Only a run: a walk brakes within a hand's width, so its coast is just a blend from mid-stride to idle and the feet slide.
	const bool bRoomToCoast = bCancelOnTop && Clip.Variant == EARParkourVariant::Run && CoastNeeds <= FarEdge
		&& !CapsuleBlockedAt(CancelCenter) && ARParkourProbe::ExitPathClear(Play.Character, CancelCenter, Forward, Coast);
	float OffTopTime = 0.f;
	FVector OffTopCenter = FVector::ZeroVector;
	if (bRoomToCoast)
	{
		RunThroughEnd = Clip.MoveCancelFrom;
		bCoastsToStop = true;
		InOutCenter.Z = CancelCenter.Z;
	}
	// A run with no room to coast goes off the top even where its stop clip would fit: that stop starts from a squeezed landing.
	else if (PastEnd > FarEdge && (!bRoomToStop || Clip.Variant == EARParkourVariant::Run)
		&& FindRunOffTop(Play, FarEdge, Radius, OffTopTime, OffTopCenter))
	{
		RunThroughEnd = OffTopTime;
		bRunsOffTop = true;
		InOutCenter.Z = OffTopCenter.Z;
	}
	// The standing climb ends on the top without a run-out.
	const int32 StandIndex = RunThroughEnd <= 0.f && !bRoomToStop && Clip.Variant == EARParkourVariant::Walk ? PickClipIndex(Result, ARParkour::EVariant::Stand) : INDEX_NONE;
	const bool bStandInstead = StandIndex != INDEX_NONE && StandIndex != Play.Index && Clips[StandIndex].Variant == EARParkourVariant::Stand
		&& Result.WallDistance - Clips[StandIndex].ReferenceDistanceCm <= GlideMaxCm;
	UE_LOG(LogAR, Verbose, TEXT("[Parkour] no squeeze: early end %.0f cm in (on the top %d), far edge %.0f, the clip ends %.0f cm in, the coast needs %.0f, the stop %.0f -> %s"),
		PastCancel, bCancelOnTop, FarEdge, PastEnd, CoastNeeds, StopNeeds,
		bCoastsToStop ? TEXT("coast from the early end") : bRunsOffTop ? *FString::Printf(TEXT("off the far side at %.2f s"), RunThroughEnd)
		: bStandInstead ? TEXT("the standing clip instead") : TEXT("landing warp"));
	OutStandIndex = bStandInstead ? StandIndex : INDEX_NONE;
}

bool UARGA_Parkour::FindRunOffTop(const FClipPlay& Play, float FarEdge, float Radius, float& OutTime, FVector& OutCenter) const
{
	const FProbeResult& Result = Play.Result;
	const FVector EdgeCenter = Result.FrontEdgePoint + FVector(0.f, 0.f, Result.HalfHeight + 2.f);
	// The capsule is clear of the top here (the far edge lies within a step past FarEdge).
	const float Clear = FarEdge + FarEdgeStepCm + Radius + 2.f;
	const float Length = Play.Montage.GetPlayLength();
	float Time = FMath::Max(Play.Clip.BackLedgeEnd, Play.StartPosition);
	// Rounding to float before this comparison can move the handoff by one 30 Hz sample.
	while (Time < Length && Play.MovedTo(Time).Size2D() - Play.ReferenceDistance < Clear)
	{
		Time += 1.f / 30.f;
	}
	// Only onto free floor about as high as the floor in front: no wall behind the obstacle, no drop into a pit.
	OutCenter = EdgeCenter + Play.Forward() * Clear;
	OutTime = Time;
	FHitResult Behind;
	const bool bFloorBehind = Play.Character.GetWorld()->LineTraceSingleByChannel(Behind, OutCenter, OutCenter - FVector(0.f, 0.f, Result.HalfHeight + Result.Height + 50.f),
		ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(ARParkourFloorBehind), false, &Play.Character)) && Behind.ImpactNormal.Z >= 0.7f;
	return Time < Length && bFloorBehind && !CapsuleBlockedAt(OutCenter) && !CapsuleBlockedAt(Behind.ImpactPoint + FVector(0.f, 0.f, Result.HalfHeight + 2.f));
}

FVector UARGA_Parkour::ShiftedLanding(const FClipPlay& Play) const
{
	const FProbeResult& Result = Play.Result;
	if (FMath::IsNearlyZero(Play.Clip.WarpOffsetForwardCm))
	{
		return Result.Target;
	}
	const FVector Shifted = Result.Target + Play.Forward() * Play.Clip.WarpOffsetForwardCm;
	// The probe only checked the floor under the original target: the moved spot must be free and have walkable floor of about the
	// same height under it (not the edge of a platform or a gap), or the landing stays where it was probed.
	FHitResult Support;
	const bool bSupported = Play.FloorUnder(Shifted, Support);
	// On a mantle top the moved capsule must still fit on the top: its far side stays on it.
	const bool bFitsTop = Result.Move != ARParkour::EMove::Mantle
		|| FVector::DotProduct(Shifted - Result.FrontEdgePoint, Play.Forward()) + Play.Character.GetCapsuleComponent()->GetScaledCapsuleRadius() <= Result.TopDepth;
	return bSupported && bFitsTop && !CapsuleBlockedAt(Shifted) ? Shifted : Result.Target;
}

bool UARGA_Parkour::StartClipMontage(const FClipPlay& Play, const FVector& Landing, UMotionWarpingComponent& Warp, UAbilitySystemComponent& ASC, UAnimInstance& AnimInstance)
{
	const FARParkourClip& Clip = Play.Clip;
	UAnimMontage* Montage = &Play.Montage;
	ACharacter* Character = &Play.Character;
	EntrySpeed = Play.Speed;
	float PlayRate = Clip.PlayRate;
	if (RunThroughEnd > 0.f)
	{
		PlayRate *= ARParkour::RunThroughPlayRate(Play.Speed, Play.ClipSpeed());
	}
	if (ASC.PlayMontage(this, CurrentActivationInfo, Montage, PlayRate, NAME_None, Play.StartPosition) <= 0.f)
	{
		// Could not start: nothing else has been touched yet, so the interpolated move can take over.
		Warp.RemoveWarpTarget(ARParkour::WarpTargetName());
		Warp.RemoveWarpTarget(ARParkour::ApproachWarpTargetName());
		Warp.RemoveWarpTarget(ARParkour::BackLedgeWarpTargetName());
		return false;
	}
	ExtendCrouchBlendIn(*Montage);

	bMontageMove = true;
	MontageTarget = Landing;
	SafeLocation = Character->GetActorLocation();
	IgnoredObstacle = Play.Result.Obstacle;
	WarpComponent = &Warp;

	// Root motion moves the capsule: no gravity, and the obstacle must not block the sweep while it passes over or along it.
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	Movement->StopMovementImmediately();
	Movement->SetMovementMode(MOVE_Flying);
	// Flying has no braking: when the root motion ends the capsule would keep the last velocity.
	SavedBrakingDecelerationFlying = Movement->BrakingDecelerationFlying;
	Movement->BrakingDecelerationFlying = 8000.f;
	if (AActor* Obstacle = IgnoredObstacle.Get())
	{
		Character->GetCapsuleComponent()->IgnoreActorWhenMoving(Obstacle, true);
	}

	FOnMontageEnded Ended;
	Ended.BindUObject(this, &UARGA_Parkour::OnMontageEnded, ++MontagePlaybackId);
	AnimInstance.Montage_SetEndDelegate(Ended, Montage);
	FOnMontageBlendingOutStarted BlendingOut;
	BlendingOut.BindUObject(this, &UARGA_Parkour::OnMontageBlendingOut, MontagePlaybackId);
	AnimInstance.Montage_SetBlendingOutDelegate(BlendingOut, Montage);

	BeginHandIK(Play.Result, Clips[Play.Index], Montage, Character);

	Character->GetWorld()->GetTimerManager().SetTimer(SafeLocationTimer, this, &UARGA_Parkour::SampleSafeLocation, 1.f / 30.f, true);
	ActiveMontage = Montage;
	ActiveClipIndex = Play.Index;
	ActiveMoveCancelFrom = Clip.MoveCancelFrom;
	ActiveExitLocomotionPhase = Clip.ExitLocomotionPhase;
	if (Clip.MoveCancelFrom > 0.f)
	{
		Character->GetWorld()->GetTimerManager().SetTimer(MoveCancelTimer, this, &UARGA_Parkour::CheckMoveCancel, 1.f / 30.f, true);
	}
	return true;
}

void UARGA_Parkour::ExtendCrouchBlendIn(UAnimMontage& Montage) const
{
	// The anim instance has not updated since the crouch ended, so it still reports the crouch here.
	const UARPlayerAnimInstance* PlayerAnim = Cast<UARPlayerAnimInstance>(CurrentActorInfo->GetAnimInstance());
	FAnimMontageInstance* MontageInstance = PlayerAnim ? PlayerAnim->GetActiveInstanceForMontage(&Montage) : nullptr;
	if (PlayerAnim && PlayerAnim->bIsCrouching && MontageInstance && MontageInstance->GetBlendTime() < CrouchBlendInSeconds)
	{
		// Play again before the first tick: it only restarts the blend in, from weight 0, with the longer time.
		FMontageBlendSettings BlendIn(Montage.GetBlendInArgs());
		BlendIn.BlendMode = Montage.BlendModeIn;
		BlendIn.Blend.BlendTime = CrouchBlendInSeconds;
		MontageInstance->Play(MontageInstance->GetPlayRate(), BlendIn);
	}
}

void UARGA_Parkour::OnMontageBlendingOut(UAnimMontage* /*Montage*/, bool bInterrupted, int32 PlaybackId)
{
	// A montage cut short by something else is handled when it ends (OnMontageEnded cancels the move).
	if (bInterrupted || !bMontageMove || PlaybackId != MontagePlaybackId || !IsActive())
	{
		return;
	}
	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character || FVector::Dist(Character->GetActorLocation(), MontageTarget) > ArrivalTolerance)
	{
		return; // not on the target: the end handler decides what to do
	}
	if (TryBeginExit())
	{
		return;
	}

	// On the target. The ability goes on until the montage is over (ending it would cut the montage and its blend-out), but the
	// character is a walking one from here on, so the anim blueprint blends the montage into the ground pose instead of the in-air pose.
	if (AActor* Obstacle = IgnoredObstacle.Get())
	{
		Character->GetCapsuleComponent()->IgnoreActorWhenMoving(Obstacle, false);
	}
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	Movement->StopMovementImmediately();
	Movement->SetMovementMode(MOVE_Walking);
}

void UARGA_Parkour::OnMontageEnded(UAnimMontage* /*Montage*/, bool bInterrupted, int32 PlaybackId)
{
	if (!bMontageMove || PlaybackId != MontagePlaybackId || !IsActive())
	{
		return;
	}

	if (bInterrupted)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	// The end event comes from the pose update, before the movement update applies that tick's root motion. Check the
	// arrival and clean up on the next tick, when the capsule has taken the last of the warped motion.
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (UWorld* World = Avatar ? Avatar->GetWorld() : nullptr)
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, PlaybackId]()
		{
			FinishMontageMove(PlaybackId);
		}));
	}
}

void UARGA_Parkour::FinishMontageMove(int32 PlaybackId)
{
	if (!bMontageMove || PlaybackId != MontagePlaybackId || !IsActive())
	{
		return;
	}

	// A finished montage is not an arrival: the capsule may have slid along something. Check where it really is.
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	// The warp leaves a few cm of error (the blend-out weakens the last root motion) and the capsule may touch the surface it
	// stands on, so the overlap test uses a slightly smaller capsule. An arrival is snapped onto the target, which the probe
	// has already checked to be free.
	const float Distance = Avatar ? FVector::Dist(Avatar->GetActorLocation(), MontageTarget) : -1.f;
	// The target was free when the move started; something may have moved in since, so check it again with the full capsule.
	const bool bArrived = Avatar && Distance <= ArrivalTolerance && !CapsuleBlockedAt(Avatar->GetActorLocation(), ArrivalInset)
		&& !CapsuleBlockedAt(MontageTarget);
	UE_LOG(LogAR, Verbose, TEXT("[Parkour] %s: montage ended %.1f cm from the target -> %s"),
		*GetNameSafe(Avatar), Distance, bArrived ? TEXT("arrived") : TEXT("not arrived"));
	if (bArrived)
	{
		GetAvatarActorFromActorInfo()->SetActorLocation(MontageTarget, false, nullptr, ETeleportType::TeleportPhysics);
		if (TryBeginExit())
		{
			return;
		}
	}
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, !bArrived);
}

bool UARGA_Parkour::TryBeginExit()
{
	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(Character);
	// A run-through has no room on the top for more of the clip.
	if (!bMontageMove || RunThroughEnd > 0.f || !Player || Player->IsMoveInputHeld() || !Clips.IsValidIndex(ActiveClipIndex)
		|| CVarStopExit.GetValueOnGameThread() == 0 || CapsuleBlockedAt(Character->GetActorLocation(), ArrivalInset))
	{
		return false;
	}
	const FARParkourClip& Clip = Clips[ActiveClipIndex];
	UAnimMontage* Tail = Clip.ExitTailMontage.LoadSynchronous();
	UAnimMontage* Stop = Clip.ExitStopMontage.LoadSynchronous();
	if (!Tail && !Stop)
	{
		return false;
	}
	const float Distance = ExitTravelCm(Tail, Stop, Clip.ExitStopStart);
	if (!ARParkourProbe::ExitPathClear(*Character, Character->GetActorLocation(), Character->GetActorForwardVector(), Distance))
	{
		UE_LOG(LogAR, Verbose, TEXT("[Parkour] exit: %.0f cm ahead is blocked or has no floor -> no exit"), Distance);
		return false;
	}

	UE_LOG(LogAR, Verbose, TEXT("[Parkour] exit: %s then %s from %.2f s, %.0f cm"), *GetNameSafe(Tail), *GetNameSafe(Stop), Clip.ExitStopStart, Distance);
	ReportMoveNoise();
	// The character is a walking one from here: the exit moves it along the ground with plain root motion.
	CleanUpMontageMove(true);
	// The camera starts back now and not after the exit (EndAbility ends the override again, which is harmless).
	EndCameraOverride();
	bExitActive = true;
	bExitStopPending = Tail && Stop;
	if (!PlayExitMontage(Tail ? Tail : Stop, Tail ? 0.f : Clip.ExitStopStart))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
		return true;
	}
	Character->GetWorld()->GetTimerManager().SetTimer(ExitCancelTimer, this, &UARGA_Parkour::CheckExitCancel, 1.f / 30.f, true);
	return true;
}

bool UARGA_Parkour::PlayExitMontage(UAnimMontage* Montage, float StartPosition)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	UAnimInstance* AnimInstance = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
	if (!ASC || !AnimInstance || ASC->PlayMontage(this, CurrentActivationInfo, Montage, 1.f, NAME_None, StartPosition) <= 0.f)
	{
		return false;
	}
	FOnMontageEnded Ended;
	Ended.BindUObject(this, &UARGA_Parkour::OnExitMontageEnded, MontagePlaybackId);
	AnimInstance->Montage_SetEndDelegate(Ended, Montage);
	return true;
}

void UARGA_Parkour::OnExitMontageEnded(UAnimMontage* /*Montage*/, bool bInterrupted, int32 PlaybackId)
{
	if (!bExitActive || PlaybackId != MontagePlaybackId || !IsActive())
	{
		return;
	}
	if (!bInterrupted && bExitStopPending && Clips.IsValidIndex(ActiveClipIndex))
	{
		bExitStopPending = false;
		// Loaded again here: nothing kept the stop clip alive while the tail played.
		UAnimMontage* Stop = Clips[ActiveClipIndex].ExitStopMontage.LoadSynchronous();
		if (Stop && PlayExitMontage(Stop, Clips[ActiveClipIndex].ExitStopStart))
		{
			return;
		}
	}
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UARGA_Parkour::CheckExitCancel()
{
	const AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(GetAvatarActorFromActorInfo());
	if (bExitActive && IsActive() && Player && (Player->IsMoveInputHeld() || Player->IsParkourJumpBuffered()))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
	}
}

void UARGA_Parkour::ReportMoveNoise()
{
	if (ActiveMove != ARParkour::EMove::None)
	{
		if (AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(GetAvatarActorFromActorInfo()))
		{
			Player->ReportParkourNoise(ActiveMove == ARParkour::EMove::Mantle);
		}
		ActiveMove = ARParkour::EMove::None;
	}
}

void UARGA_Parkour::CheckMoveCancel()
{
	const AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(GetAvatarActorFromActorInfo());
	UAnimInstance* AnimInstance = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
	UAnimMontage* Montage = ActiveMontage.Get();
	if (!bMontageMove || !IsActive() || !Player || !AnimInstance || !Montage || !AnimInstance->Montage_IsPlaying(Montage))
	{
		return;
	}
	const float Distance = ARParkour::MoveCancelDistance(MontageTarget - Player->GetActorLocation(), Player->GetActorForwardVector());
	// A run-through has no landing on the top: it ends here even when the direction was let go, before the clip runs off the top.
	const bool bRunThroughEnds = RunThroughEnd > 0.f && AnimInstance->Montage_GetPosition(Montage) >= RunThroughEnd;
	// On the way off the far side a direction does not end the move early: the capsule would be given back half over the far edge.
	if (!bRunThroughEnds && (bRunsOffTop || !ARParkour::MoveCancelAllowed(AnimInstance->Montage_GetPosition(Montage), ActiveMoveCancelFrom, Player->IsMoveInputHeld(), Distance)))
	{
		return;
	}

	UE_LOG(LogAR, Verbose, TEXT("[Parkour] %s: movement input at %.2f s, %.1f cm from the target -> the move ends early"), *GetNameSafe(Player), AnimInstance->Montage_GetPosition(Montage), Distance);
	if (UARPlayerAnimInstance* PlayerAnim = Cast<UARPlayerAnimInstance>(AnimInstance))
	{
		PlayerAnim->SetLocomotionStartPosition(ARParkour::ExitLocomotionPhase(ActiveExitLocomotionPhase, AnimInstance->Montage_GetPosition(Montage),
			ActiveMoveCancelFrom, ExitRunCycleSeconds));
	}
	// The capsule is on the target: blend the rest of the clip out and give the character back.
	// The blend-out keeps only the pose: its root motion (the clip slowing to a stop) would override the run speed the cleanup carries on.
	if (FAnimMontageInstance* Instance = AnimInstance->GetActiveInstanceForMontage(Montage))
	{
		Instance->PushDisableRootMotion();
	}
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->CurrentMontageStop(MoveCancelBlendSeconds);
	}
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UARGA_Parkour::SampleSafeLocation()
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (bMontageMove && Avatar && !CapsuleBlockedAt(Avatar->GetActorLocation()))
	{
		SafeLocation = Avatar->GetActorLocation();
	}
}

bool UARGA_Parkour::CapsuleBlockedAt(const FVector& Location, float Inset) const
{
	const ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	return Character && ARParkourProbe::CapsuleBlockedAt(*Character, Location, Inset);
}

void UARGA_Parkour::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	// A finished move (not a cancel, not the step back) makes its noise once; EndAbility can be called again after the end.
	if (IsActive() && !bWasCancelled)
	{
		ReportMoveNoise();
	}
	ActiveMove = ARParkour::EMove::None;

	if (bExitActive)
	{
		bExitActive = false;
		bExitStopPending = false;
		// Ended early (a direction, a jump, a cancel): the exit clip must not keep moving the capsule. Nothing to stop once it has played out.
		if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
		{
			ASC->CurrentMontageStop(MoveCancelBlendSeconds);
		}
	}

	EndStepBack();
	CleanUpMontageMove(!bWasCancelled);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);

	// After the base class: it clears every timer of this ability, which would delete the camera restore timer set here.
	EndCameraOverride();
}

void UARGA_Parkour::BeginHandIK(const FProbeResult& Result, const FARParkourClip& Clip, UAnimMontage* Montage, ACharacter* Character)
{
	UARParkourIKComponent* IK = Character ? Character->FindComponentByClass<UARParkourIKComponent>() : nullptr;
	UPrimitiveComponent* Top = Result.ObstacleComponent.Get();
	if (!IK || !Top)
	{
		return;
	}

	// A clip without hand windows (the vaults) only gets the feet.
	const float Windows[2][2] = {{Clip.LeftHandStart, Clip.LeftHandEnd}, {Clip.RightHandStart, Clip.RightHandEnd}};
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (Windows[Side][1] <= Windows[Side][0])
		{
			continue;
		}

		// A hand target must lie on the obstacle's own top surface: found by tracing that component, moved further onto the
		// top once if it misses (near a corner), and left out if the top is not there.
		const float InwardTries[2] = {HandInwardCm, HandInwardCm + 20.f};
		for (const float Inward : InwardTries)
		{
			FVector Target = ARParkour::HandCandidate(Result.FrontEdgePoint, Result.Inward, Side == 0 ? -1 : 1, HandLateralCm, Inward);
			FHitResult Hit;
			if (Top->LineTraceComponent(Hit, Target + FVector(0.f, 0.f, 30.f), Target - FVector(0.f, 0.f, 30.f), FCollisionQueryParams()) && Hit.ImpactNormal.Z >= 0.7f)
			{
				Target.Z = Hit.ImpactPoint.Z + HandHeightCm;
				IK->SetHand(Side, Target, Windows[Side][0], Windows[Side][1]);
				break;
			}
		}
	}

	// Always started: the feet use the ledge even when no hand window is set.
	IK->SetLedge(Top, Result.Inward);
	IK->Begin(Montage, Clip.HandRamp);
	HandIKComponent = IK;
}

void UARGA_Parkour::EndHandIK()
{
	if (UARParkourIKComponent* IK = HandIKComponent.Get())
	{
		IK->End();
	}
	HandIKComponent.Reset();
}

void UARGA_Parkour::BeginCameraOverride(AActor* Avatar, float RaiseCm)
{
	USpringArmComponent* Boom = Avatar ? Avatar->FindComponentByClass<USpringArmComponent>() : nullptr;
	if (!Boom)
	{
		return;
	}
	if (!OverriddenBoom.IsValid())
	{
		// Not a second move while the collision test is still waiting to come back: keep the original values.
		OverriddenBoom = Boom;
		bSavedCollisionTest = Boom->bDoCollisionTest;
		bSavedCameraLag = Boom->bEnableCameraLag;
		SavedLagSpeed = Boom->CameraLagSpeed;
		SavedTargetOffset = Boom->TargetOffset;
	}
	Boom->GetWorld()->GetTimerManager().ClearTimer(CameraRestoreTimer);

	Boom->bDoCollisionTest = false;
	Boom->bEnableCameraLag = true;
	Boom->CameraLagSpeed = CameraLagSpeed;
	// The lag smooths the offset like any movement of the pivot: the camera glides up and back.
	Boom->TargetOffset = SavedTargetOffset + FVector(0.f, 0.f, RaiseCm);
}

void UARGA_Parkour::EndCameraOverride()
{
	USpringArmComponent* Boom = OverriddenBoom.Get();
	if (!Boom)
	{
		OverriddenBoom.Reset();
		return;
	}

	// The lag was for the move. The collision test comes back once the camera's spot is free of geometry: right after a vault
	// the player stands just behind the wall and the camera belongs on its other side, so restoring it at once would pull
	// the camera in to a few cm from the character.
	// The lag stays on until the camera has glided back (it is restored with the collision test, below).
	Boom->TargetOffset = SavedTargetOffset;
	CameraRestoreElapsed = 0.f;
	Boom->GetWorld()->GetTimerManager().SetTimer(CameraRestoreTimer, this, &UARGA_Parkour::TryRestoreCameraCollision, 0.1f, true);
}

void UARGA_Parkour::TryRestoreCameraCollision()
{
	USpringArmComponent* Boom = OverriddenBoom.Get();
	if (!Boom)
	{
		return;
	}
	UWorld* World = Boom->GetWorld();
	CameraRestoreElapsed += 0.1f;

	// Where the boom puts the camera: it follows the control rotation (GetTargetRotation), not the component's own rotation.
	const FRotator Rotation = Boom->GetTargetRotation();
	const FVector Pivot = Boom->GetComponentLocation() + Boom->TargetOffset;
	const FVector Desired = Pivot - Rotation.Vector() * Boom->TargetArmLength + Rotation.RotateVector(Boom->SocketOffset);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ARParkourCamera), false, Boom->GetOwner());
	const bool bBlocked = World->SweepSingleByChannel(Hit, Pivot, Desired, FQuat::Identity, Boom->ProbeChannel,
		FCollisionShape::MakeSphere(Boom->ProbeSize), Params);
	if ((!bBlocked || CameraRestoreElapsed >= MaxCameraRestoreSeconds) && CameraRestoreElapsed >= MinCameraRestoreSeconds)
	{
		Boom->bEnableCameraLag = bSavedCameraLag;
		Boom->CameraLagSpeed = SavedLagSpeed;
		UE_LOG(LogAR, Verbose, TEXT("[Parkour] camera collision restored after %.1f s (%s)"), CameraRestoreElapsed, bBlocked ? TEXT("time limit") : TEXT("path clear"));
		Boom->bDoCollisionTest = bSavedCollisionTest;
		OverriddenBoom.Reset();
		World->GetTimerManager().ClearTimer(CameraRestoreTimer);
	}
}

void UARGA_Parkour::CleanUpMontageMove(bool bArrived)
{
	if (!bMontageMove)
	{
		return;
	}
	bMontageMove = false;
	++MontagePlaybackId; // montage callbacks still queued from this move must not touch a later one

	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character)
	{
		return;
	}
	if (UWorld* World = Character->GetWorld())
	{
		World->GetTimerManager().ClearTimer(SafeLocationTimer);
		World->GetTimerManager().ClearTimer(MoveCancelTimer);
	}
	ActiveMontage.Reset();

	// Cut short: stop the montage first so no root motion is left to move the capsule, then leave any geometry it is inside.
	if (!bArrived)
	{
		if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
		{
			ASC->CurrentMontageStop(0.f);
		}
		if (CapsuleBlockedAt(Character->GetActorLocation()))
		{
			Character->SetActorLocation(SafeLocation, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	if (AActor* Obstacle = IgnoredObstacle.Get())
	{
		Character->GetCapsuleComponent()->IgnoreActorWhenMoving(Obstacle, false);
	}
	IgnoredObstacle.Reset();
	if (UMotionWarpingComponent* Warp = WarpComponent.Get())
	{
		Warp->RemoveWarpTarget(ARParkour::WarpTargetName());
		Warp->RemoveWarpTarget(ARParkour::ApproachWarpTargetName());
		Warp->RemoveWarpTarget(ARParkour::BackLedgeWarpTargetName());
	}
	WarpComponent.Reset();
	EndHandIK();

	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	// The entry speed is carried over: restarted from the clip's last speed the legs patter in place (ADR-7). Unclamped where the player does not steer.
	const AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(Character);
	const bool bOffTop = bArrived && bRunsOffTop;
	const bool bHeld = Player && Player->IsMoveInputHeld();
	const FVector Carry = bArrived && Player && (bHeld || bOffTop || bCoastsToStop)
		? Character->GetActorForwardVector().GetSafeNormal2D() * (bHeld && !bOffTop ? FMath::Min(EntrySpeed, Movement->MaxWalkSpeed) : EntrySpeed)
		: FVector::ZeroVector;
	Movement->Velocity = FVector::ZeroVector;
	Movement->BrakingDecelerationFlying = SavedBrakingDecelerationFlying;
	Movement->SetMovementMode(bArrived && !bOffTop ? MOVE_Walking : MOVE_Falling);
	Movement->Velocity = Carry;
	UE_LOG(LogAR, Verbose, TEXT("[Parkour] end: carried speed %.0f"), Carry.Size());
}

void UARGA_Parkour::OnMoveFinished()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UARGA_Parkour::OnMoveBlocked()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}

bool UARGA_Parkour::Probe(const FGameplayAbilityActorInfo* ActorInfo, FProbeResult& Out) const
{
	const ACharacter* Character = ActorInfo ? Cast<ACharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	return Character && ARParkourProbe::Probe(*Character, DetectDistance, DetectLookAheadSeconds, Out);
}
