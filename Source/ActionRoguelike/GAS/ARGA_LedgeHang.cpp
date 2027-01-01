// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_LedgeHang.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/ARCatchWarp.h"
#include "Character/ARCharacterMovementComponent.h"
#include "Character/ARParkourIKComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Core/ARCatch.h"
#include "Core/ARLedgeHang.h"
#include "Core/ARMovement.h"
#include "Core/ARParkour.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARGameplayTags.h"
#include "MotionWarpingComponent.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchLibrary.h"
#include "PoseSearch/PoseSearchResult.h"
#include "TimerManager.h"

namespace
{
	const FName WarpTargetName(TEXT("LedgeHang"));
	const FName DropTurnTargetName(TEXT("LedgeHangTurn"));
	/** A body in the air starts a grab clip this long before the hands are on the edge (s): the arms are on their way up. Before that they swing down. */
	constexpr float GrabReachTime = 0.11f;
	/** When the hands take the edge in the drop clip (s): the body is in line with it by then, or the hands would slide. */
	constexpr float DropTurnTime = 0.267f;
	/** The pack's clip is a sped-up one: its feet move 34 cm in a frame. */
	constexpr float DropRate = 0.85f;
	const FName WallRunTakeoffTargetName(TEXT("LedgeHangTakeoff"));
	/** When the feet leave the floor in the wall run clip, and when the first hand has the edge (s): from then on the clip has to move as it is, or that hand slides. */
	constexpr float WallRunTakeoffTime = 0.4f;
	constexpr float WallRunTouchTime = 0.833f;
	/** When both hands are up in that clip (s): a body that misses falls from here on. */
	constexpr float WallRunMissTime = 0.933f;
	/** A faster run plays the clip faster, up to this: beyond it the steps on the wall look rushed. */
	constexpr float WallRunMaxRate = 1.2f;
	TAutoConsoleVariable<bool> CVarWallKick(TEXT("ar.Parkour.WallKick"), true, TEXT("Allow a running jump to kick off the wall above normal grab height."));
	TAutoConsoleVariable<bool> CVarMoveNeeds(TEXT("ar.Parkour.MoveNeeds"), true, TEXT("A parkour press that falls short of what a move needs goes on a little, takes an easier move, or reaches for a wall that is too high and falls."));

	const FName BallBone[2] = {TEXT("ball_l"), TEXT("ball_r")};
	const FName PelvisBone(TEXT("pelvis"));
	/** The pose history node of the GASP anim blueprint. */
	const FName PoseHistoryName(TEXT("PoseHistory"));
	/** Short: the clips start in the hang pose, and a hand that holds the edge slides along it while the pose blends. */
	constexpr float ShimmyBlendSeconds = 0.05f;
	constexpr float ShimmyBlendOutTrigger = 0.02f;
	/** From this long (s) before the end of a step the next move may start: the clips nearly stop at both ends, and the two poses are about 7 cm apart at most. */
	constexpr float ShimmyChainBeforeEnd = 0.083f;
	constexpr float ShimmyChainStart = 0.067f;
	constexpr float ShimmyChainBlendSeconds = 0.1f;
	/** The same for a corner clip, at both its ends: it gets up to speed sooner. */
	constexpr float CornerChainSeconds = 0.03f;
	/** How long (s) the key is held at the end of the ledge before the body gets ready to leap: shorter, and a tap there or a leap pressed at once would twitch. */
	constexpr float ReadyAfterSeconds = 0.15f;
	/** Out of that pose the free hand comes up from below the hips: a shorter blend throws it. */
	constexpr float ReadyEndSeconds = 0.5f;
	/** Play rate of the steps after the first while the key is held, and of a step that a pressed key waits for. */
	constexpr float ShimmyHeldRate = 1.3f;
	constexpr float ShimmyHurryRate = 1.5f;
	/** When the hands leave the hold and take the next one in the clips of the leaps up, down and back (s): the root moves only between them. */
	constexpr float LeapLeaves[3] = {0.5f, 0.f, 0.433f};
	constexpr float LeapHolds[3] = {0.867f, 0.367f, 0.867f};
	/** When the view turns in the leap to the wall behind (s): it looks along both walls halfway through the air, or one of them would be in the camera's way. */
	constexpr float LeapViewTurns = 0.2f;
	constexpr float LeapViewTurned = 1.1f;
	/** When the view has risen in that leap and when it starts back down (s): the body jumps out of a capsule that stays at the height of the two ledges. */
	constexpr float LeapViewUp = 0.35f;
	constexpr float LeapViewSinks = 0.65f;
	/** From this many steps before the end of the ledge on, a leap goes there first. */
	constexpr int32 MaxStepsToLeap = 2;
	/** Farther than this (cm) from where a step should end, something held the body up. */
	constexpr double StepMissedCm = 20.0;
	/** The climb's push out of the wall turns from back to up as the hips pass the edge; at the rig's own speed (cm/s) that shows as a jump. */
	constexpr float ClimbPushSpeed = 100.f;
	/** The climb clip starts from a still hang and pulls only from ClimbPullTime (s) on. Right after a grab that reads as a rest: the feet get to the wall sooner. */
	constexpr float ClimbFlowStart = 0.1f;
	constexpr float ClimbPullTime = 0.6f;
	constexpr float ClimbFlowRate = 1.6f;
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

	const auto LoadClip = [](const TCHAR* Name) { return UARGA_ClipMove::LoadClip(FString(TEXT("/Game/Parkour/LedgeHang/A_LedgeHang_")) + Name); };
	static UAnimSequenceBase* const Grab = LoadClip(TEXT("Grab"));
	static UAnimSequenceBase* const Kicks[2] = {LoadClip(TEXT("GrabWallRun_Mirror")), LoadClip(TEXT("GrabWallRun"))};
	static UAnimSequenceBase* const Hang = LoadClip(TEXT("Idle"));
	static UAnimSequenceBase* const Climb = LoadClip(TEXT("Climb"));
	static UAnimSequenceBase* const DropDown = LoadClip(TEXT("Drop"));
	static UAnimSequenceBase* const Shimmy[2] = {LoadClip(TEXT("ShimmyLeft")), LoadClip(TEXT("ShimmyRight"))};
	static UAnimSequenceBase* const OutsideCorner[2] = {LoadClip(TEXT("CornerOutLeft")), LoadClip(TEXT("CornerOutRight"))};
	static UAnimSequenceBase* const InsideCorner[2] = {LoadClip(TEXT("CornerInLeft")), LoadClip(TEXT("CornerInRight"))};
	static UAnimSequenceBase* const Leaps[5] = {LoadClip(TEXT("LeapLeft")), LoadClip(TEXT("LeapRight")), LoadClip(TEXT("LeapUp")), LoadClip(TEXT("LeapDown")), LoadClip(TEXT("LeapBack"))};
	static UAnimSequenceBase* const MirroredLeaps[3] = {LoadClip(TEXT("LeapUp_Mirror")), LoadClip(TEXT("LeapDown_Mirror")), LoadClip(TEXT("LeapBack_Mirror"))};
	const auto LoadDatabase = [](const TCHAR* Name) { return UARGA_ClipMove::LoadClip<UPoseSearchDatabase>(FString(TEXT("/Game/Parkour/LedgeHang/PSD_LedgeGrab_")) + Name); };
	static const TMap<EARGrabFrom, TObjectPtr<UPoseSearchDatabase>> Databases = {{EARGrabFrom::Stand, LoadDatabase(TEXT("Stand"))}, {EARGrabFrom::Move, LoadDatabase(TEXT("Move"))},
		{EARGrabFrom::WallRun, LoadDatabase(TEXT("WallRun"))}, {EARGrabFrom::Rise, LoadDatabase(TEXT("Rise"))}, {EARGrabFrom::Fall, LoadDatabase(TEXT("Fall"))}};
	GrabAnim = Grab;
	GrabDatabases = Databases;
	HangAnim = Hang;
	ClimbAnim = Climb;
	DropAnim = DropDown;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		KickAnim[Side] = Kicks[Side];
		ShimmyAnim[Side] = Shimmy[Side];
		OutsideCornerAnim[Side] = OutsideCorner[Side];
		InsideCornerAnim[Side] = InsideCorner[Side];
	}
	for (int32 Way = 0; Way < UE_ARRAY_COUNT(LeapAnim); ++Way)
	{
		LeapAnim[Way] = Leaps[Way];
	}
	for (int32 Way = 0; Way < UE_ARRAY_COUNT(MirroredLeapAnim); ++Way)
	{
		MirroredLeapAnim[Way] = MirroredLeaps[Way];
	}
}

bool UARGA_LedgeHang::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	const ACharacter* Character = ActorInfo ? Cast<ACharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	FARHangLedge Found;
	EApproach FoundApproach;
	return Character && Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags)
		&& (bDroppingIn || KickPath || FindLedge(*Character, Found, FoundApproach));
}

bool UARGA_LedgeHang::TriesShortOfNeeds()
{
	return CVarMoveNeeds.GetValueOnGameThread();
}

double UARGA_LedgeHang::GetGrabDistance(const ACharacter& Character) const
{
	const UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
	return TriesShortOfNeeds() && Movement->IsMovingOnGround() ? FMath::Min<double>(Reach, ARMoveNeeds::GetHangDistance(Movement->Velocity.Size2D())) : Reach;
}

bool UARGA_LedgeHang::FindLedge(const ACharacter& Character, FARHangLedge& Out, EApproach& OutApproach) const
{
	OutApproach = EApproach::InReach;
	if (ARParkourProbe::FindHangLedge(Character, GetGrabDistance(Character), Out))
	{
		return true;
	}
	if (!RunsUpWalls())
	{
		return false;
	}
	OutApproach = EApproach::WallRun;
	if (ARParkourProbe::FindWallRunLedge(Character, Out))
	{
		return true;
	}
	if (!TriesShortOfNeeds())
	{
		return false;
	}
	OutApproach = EApproach::Miss;
	if (ARParkourProbe::FindWallRunMiss(Character, 0.0, Out))
	{
		return true;
	}
	OutApproach = EApproach::ReachMiss;
	// With a key held the body walks on until it is near enough; without one it reaches up where it is, and its own jump takes it no farther.
	const bool bWalksOn = !Character.GetCharacterMovement()->GetCurrentAcceleration().IsNearlyZero();
	const TOptional<double> Short = FindReachMiss(Character, bWalksOn ? GetGrabDistance(Character) : Reach, Out);
	if (!Short)
	{
		return false;
	}
	const FVector Back = Out.Inward * FMath::Max(*Short, 0.0);
	Out.Edge -= Back;
	Out.HangCenter -= Back;
	return true;
}

TOptional<double> UARGA_LedgeHang::FindReachMiss(const ACharacter& Character, double MaxDistance, FARHangLedge& Out) const
{
	if (!ARParkourProbe::FindReachMiss(Character, MaxDistance, Out))
	{
		return {};
	}
	return FVector::DotProduct(Out.Edge - Character.GetActorLocation(), Out.Inward) + ARLedgeHang::MissedReachOut - GetGrabDistance(Character);
}

bool UARGA_LedgeHang::WillMissWall(double RunUp, double WalkUp) const
{
	const ACharacter* Character = GetCharacter();
	FARHangLedge Found;
	if (!TriesShortOfNeeds() || !Character || !RunsUpWalls())
	{
		return false;
	}
	if (ARParkourProbe::FindWallRunMiss(*Character, RunUp, Found))
	{
		return FVector::DotProduct(Found.Edge - Character->GetActorLocation(), Found.Inward) > ARMoveNeeds::WallRun.MaxDistance;
	}
	const TOptional<double> Short = FindReachMiss(*Character, GetGrabDistance(*Character) + WalkUp, Found);
	return Short && *Short > 0.0 && ARParkourProbe::FloorAhead(*Character, *Short);
}

bool UARGA_LedgeHang::DropIn(const FVector& Push, TOptional<double>& Stop)
{
	const TOptional<double> Braking = Stop;
	Stop.Reset();
	const ACharacter* Character = GetCharacter();
	if (IsActive() || !Character)
	{
		return false;
	}
	const double Speed = Character->GetVelocity().Size2D();
	const double Brake = Speed > ARLedgeHang::DropMaxSpeed ? ARMovement::BrakeDistance(Speed, ARMovement::WallStopDeceleration) : 0.0;
	const double DropReach = ARLedgeHang::DropReach + Brake + (Braking ? ARLedgeHang::DropBrakeSlack : 0.0);
	FARHangLedge Below;
	if (!ARParkourProbe::FindHangLedgeBelow(*Character, DropReach, Below) || !ARLedgeHang::DropsTowards(Push, Below.Inward))
	{
		return false;
	}
	const double ToEdge = FVector::DotProduct(Character->GetActorLocation() - Below.Edge, Below.Inward);
	const double StopAt = Braking.Get(FMath::Max(ToEdge - Brake, -ARLedgeHang::DropOverhang));
	// By the place, not the speed alone: a held key keeps the body a little faster than the brake asks for.
	if (Brake > 0.0 && ToEdge - StopAt > ARMovement::WallStopMarginCm)
	{
		Stop = StopAt;
		CastChecked<UARCharacterMovementComponent>(Character->GetCharacterMovement())->BrakeOver(ToEdge - StopAt, ARLedgeHang::DropMaxSpeed);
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
	if (!Character || !ARParkourProbe::FindHangLedge(*Character, Reach, Found) || Found.Edge.Z - FloorZ <= ARMoveNeeds::Climb.MaxHeight
		|| Found.Edge.Z - FloorZ > ARMoveNeeds::Hang.MaxHeight)
	{
		return false;
	}
	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const double FeetZ = Character->GetActorLocation().Z - Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return ARLedgeHang::CatchesInJump(Found.Edge.Z - FeetZ, Movement->Velocity, Movement->GetCurrentAcceleration(), Found.Inward);
}

bool UARGA_LedgeHang::IsInReachFrom(double FloorZ) const
{
	const ACharacter* Character = GetCharacter();
	FARHangLedge Found;
	return Character && ARParkourProbe::FindHangLedge(*Character, Reach, Found) && Found.Edge.Z - FloorZ <= ARMoveNeeds::Hang.MaxHeight;
}

bool UARGA_LedgeHang::IsHeightInReach(double LedgeHeight, double Speed) const
{
	return LedgeHeight <= ARMoveNeeds::Hang.MaxHeight || ARLedgeHang::IsWallRunHeight(LedgeHeight, Speed);
}

bool UARGA_LedgeHang::KickWall(double FloorZ)
{
	const ACharacter* Character = GetCharacter();
	FARHangLedge Found;
	if (!CVarWallKick.GetValueOnGameThread() || IsActive() || !Character || !KickAnim[0] || !KickAnim[1])
	{
		return false;
	}
	const bool bHolds = ARParkourProbe::FindWallKickLedge(*Character, FloorZ, Found);
	if (!bHolds && !(TriesShortOfNeeds() && ARParkourProbe::FindWallKickMiss(*Character, FloorZ, Found)))
	{
		return false;
	}
	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const FVector Feet = Character->GetActorLocation() - FVector::UpVector * Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Hips = Character->GetMesh()->GetSocketLocation(PelvisBone) - Feet;
	const TOptional<ARWallKick::FPath> Path = ARWallKick::Plan(Feet, Movement->Velocity, -Movement->GetGravityZ(), ARLedgeHang::TouchFeet(Found.Edge, Found.Inward), Found.Inward,
		FMath::Max(-FVector::DotProduct(Hips, Found.Inward) - ARWallKick::HipsBehindFeet, 0.0), FMath::Max(ARLedgeHang::PelvisAboveFeet - Hips.Z, 0.0));
	if (!Path || FVector::DotProduct(Movement->GetCurrentAcceleration(), Found.Inward) < -1.0)
	{
		return false;
	}
	Ledge = Found;
	Approach = bHolds ? EApproach::InReach : EApproach::Miss;
	TGuardValue<TOptional<ARWallKick::FPath>> Guard(KickPath, Path);
	return GetAbilitySystemComponentFromActorInfo()->TryActivateAbility(CurrentSpecHandle);
}

void UARGA_LedgeHang::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* /*TriggerEventData*/)
{
	const ACharacter* Character = GetCharacter();
	if (!Character || (!bDroppingIn && !KickPath && !FindLedge(*Character, Ledge, Approach)) || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	if (bDroppingIn)
	{
		Approach = EApproach::InReach;
		Drop();
		return;
	}
	if (KickPath)
	{
		Kick();
		return;
	}
	Approach == EApproach::InReach || Approach == EApproach::ReachMiss ? Grab() : WallRun();
}

void UARGA_LedgeHang::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	ACharacter* Character = GetCharacter();
	if (Character && Phase != EPhase::None)
	{
		Phase = EPhase::None;
		PressedWay.Reset();
		bJustGrabbed = false;
		for (const TWeakObjectPtr<UPrimitiveComponent>& Wall : IgnoredWalls)
		{
			Character->GetCapsuleComponent()->IgnoreComponentWhenMoving(Wall.Get(), false);
		}
		IgnoredWalls.Reset();
		if (UMotionWarpingComponent* Warping = Character->FindComponentByClass<UMotionWarpingComponent>())
		{
			Warping->RemoveWarpTarget(WarpTargetName);
			Warping->RemoveWarpTarget(DropTurnTargetName);
			Warping->RemoveWarpTarget(WallRunTakeoffTargetName);
		}
		if (UARParkourIKComponent* IK = Character->FindComponentByClass<UARParkourIKComponent>())
		{
			IK->End();
		}
		UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		if (Movement->MovementMode == MOVE_Flying)
		{
			const double Rise = Misses() ? FMath::Max(Movement->Velocity.Z, 0.0) : 0.0;
			Movement->SetMovementMode(MOVE_Falling);
			Movement->Velocity = -Ledge.Inward * ReleaseSpeed + FVector::UpVector * Rise;
		}
	}
	ClipTask = nullptr;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UARGA_LedgeHang::Grab()
{
	const ACharacter* Character = GetCharacter();
	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const bool bInAir = Movement->IsFalling();
	const bool bMoves = Movement->Velocity.Size2D() > MovingSpeed;
	const EARGrabFrom From = bInAir ? (Movement->Velocity.Z > 0.0 ? EARGrabFrom::Rise : EARGrabFrom::Fall) : bMoves ? EARGrabFrom::Move : EARGrabFrom::Stand;
	const FGrabStart Fixed{GrabAnim, bInAir ? GrabStartInAir : bMoves ? GrabTakeoffTime : 0.f};
	FGrabStart Start = PickGrab(From, Fixed);

	const FVector HangFeet = ARLedgeHang::HangFeet(Ledge.Edge, Ledge.Inward);
	const FVector Velocity = Movement->Velocity;
	const float ContactTime = GetContactTime(Start.Clip);
	float Rate = 1.f;
	float Seconds = 0.f;
	if (bInAir)
	{
		// A picked clip may start late: its hands would shoot up to the edge if they had less time than those of GrabAnim.
		Seconds = FMath::Max(ContactTime - Start.Time, GrabContactTime - GrabStartInAir) / GrabRateInAir;
		Start.Time = FMath::Max(Start.Time, ContactTime - GrabReachTime);
		Rate = (ContactTime - Start.Time) / Seconds;
	}
	if (UAnimMontage* Montage = PlayGrab(Start, Rate))
	{
		MissAfter((ContactTime - Start.Time) / Rate);
		// Not before the feet leave the floor: they would slide.
		WarpFeetTo(WarpTargetName, HangFeet, Ledge.Inward, Montage, bInAir ? Start.Time : FMath::Max(Start.Time, GrabTakeoffTime), ContactTime);
		UMotionWarpingComponent* Warping = Character->FindComponentByClass<UMotionWarpingComponent>();
		if (bInAir && Warping)
		{
			PlayOnAt(GrabRateInAir, Seconds);
			UARCatchWarp::Add(*Warping, *Montage, Start.Time, ContactTime, WarpTargetName, Velocity, Seconds);
			if (UARParkourIKComponent* IK = Character->FindComponentByClass<UARParkourIKComponent>())
			{
				IK->SetUnfold({Montage, Start.Time, ContactTime, Seconds, static_cast<float>(ARCatch::UnfoldWeight(Velocity.Z))});
			}
		}
		return;
	}
	MoveWithoutClip(Ledge.HangCenter, Ledge.Inward);
}

void UARGA_LedgeHang::WallRun()
{
	const ACharacter* Character = GetCharacter();
	const float Time = ARLedgeHang::WallRunStartTime(FVector::DotProduct(Ledge.Edge - Character->GetActorLocation(), Ledge.Inward));
	const float Rate = FMath::Clamp(Character->GetVelocity().Size2D() / ARLedgeHang::WallRunClipSpeed, 1.0, WallRunMaxRate);
	FVector Takeoff = Ledge.Edge - Ledge.Inward * ARLedgeHang::WallRunTakeoffDistance;
	Takeoff.Z = Character->GetActorLocation().Z - Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();

	if (UAnimMontage* Montage = PlayGrab(PickGrab(EARGrabFrom::WallRun, {}, Time), Rate))
	{
		MissAfter((WallRunMissTime - Time) / Rate);
		WarpFeetTo(WallRunTakeoffTargetName, Takeoff, Ledge.Inward, Montage, Time, WallRunTakeoffTime);
		WarpFeetTo(WarpTargetName, ARLedgeHang::TouchFeet(Ledge.Edge, Ledge.Inward), Ledge.Inward, Montage, WallRunTakeoffTime, WallRunTouchTime);
		return;
	}
	MoveWithoutClip(Ledge.HangCenter, Ledge.Inward);
}

void UARGA_LedgeHang::Kick()
{
	const ACharacter* Character = GetCharacter();
	const ARWallKick::FPath Path = *KickPath;
	const auto Ahead = [this, Character](int32 Side) { return FVector::DotProduct(Character->GetMesh()->GetSocketLocation(BallBone[Side]), Ledge.Inward); };
	const int32 Foot = Ahead(1) > Ahead(0) ? 1 : 0;
	const double StepHeight = ARWallKick::StepHeight(Ledge.Edge.Z, ARWallKick::Position(Path, Path.Contact).Z);
	constexpr float ContactTime = ARWallKick::ClipContactTime;
	const float Rate = (WallRunTouchTime - ContactTime) / (Path.Seconds - Path.Contact);
	const float StartTime = ContactTime - Path.Contact * Rate;

	UAnimMontage* Montage = PlayGrab({KickAnim[Foot], StartTime}, Rate);
	UMotionWarpingComponent* Warping = Character->FindComponentByClass<UMotionWarpingComponent>();
	if (!Montage || !Warping)
	{
		MoveWithoutClip(Ledge.HangCenter, Ledge.Inward);
		return;
	}
	WarpFeetTo(WarpTargetName, Path.To, Ledge.Inward, Montage, StartTime, WallRunTouchTime);
	UARWallKickWarp::Add(*Warping, *Montage, StartTime, WallRunTouchTime, WarpTargetName, Path);
	PlayOnAt(1.f, Path.Seconds);
	MissAfter(Path.Seconds + WallRunMissTime - WallRunTouchTime);
	if (UARParkourIKComponent* IK = Character->FindComponentByClass<UARParkourIKComponent>())
	{
		// The tucked body of the jump opens as the leg pushes, not before.
		IK->SetUnfold({Montage, ContactTime, WallRunTouchTime, static_cast<float>(Path.Seconds - Path.Contact), 1.f});
		FVector Step = ARWallKick::Position(Path, Path.Contact);
		Step += Ledge.Inward * (FVector::DotProduct(Ledge.Edge - Step, Ledge.Inward) - ARWallKick::BallToWall) + FVector::UpVector * StepHeight;
		IK->SetFootPin({Montage, StartTime, ContactTime, WallRunTouchTime, Foot, Step});
	}
}

UARGA_LedgeHang::FGrabStart UARGA_LedgeHang::PickGrab(EARGrabFrom From, const FGrabStart& Fixed, TOptional<float> At) const
{
	UPoseSearchDatabase* Database = GrabDatabases.FindRef(From);
	UAnimInstance* Anim = CurrentActorInfo->GetAnimInstance();
	if (!Database || !Anim)
	{
		return Fixed;
	}
	FPoseSearchBlueprintResult Best;
	if (!At)
	{
		UPoseSearchLibrary::MotionMatch(Anim, {Database}, PoseHistoryName, FPoseSearchContinuingProperties(), FPoseSearchFutureProperties(), Best);
	}
	for (int32 Index = 0; At && Index < Database->GetNumAnimationAssets(); ++Index)
	{
		// As if the clip were playing: that search looks at one moment only.
		FPoseSearchContinuingProperties Moment;
		Moment.PlayingAsset = Database->GetDatabaseAnimationAsset(Index)->GetAnimationAsset();
		Moment.PlayingAssetAccumulatedTime = *At;
		Moment.PlayingAssetDatabase = Database;
		FPoseSearchBlueprintResult Result;
		UPoseSearchLibrary::MotionMatch(Anim, {}, PoseHistoryName, Moment, FPoseSearchFutureProperties(), Result);
		Best = Result.SearchCost < Best.SearchCost ? Result : Best;
	}
	UAnimSequenceBase* Clip = Cast<UAnimSequenceBase>(Best.SelectedAnim);
	return Clip ? FGrabStart{Clip, At ? *At : Best.SelectedTime} : Fixed;
}

float UARGA_LedgeHang::GetContactTime(const UAnimSequenceBase* Clip) const
{
	return Clip && GrabAnim ? Clip->GetPlayLength() - GrabAnim->GetPlayLength() + GrabContactTime : GrabContactTime;
}

UAnimMontage* UARGA_LedgeHang::PlayGrab(const FGrabStart& Start, float Rate)
{
	UCharacterMovementComponent* Movement = GetCharacter()->GetCharacterMovement();
	Phase = EPhase::Grabbing;
	bJustGrabbed = true;
	MoveOnTime = GetContactTime(Start.Clip);
	IgnoreWalls();
	Movement->SetMovementMode(MOVE_Flying);
	Movement->StopMovementImmediately();
	return PlayClip(Start.Clip, Start.Time, BlendSeconds, BlendSeconds, Rate);
}

void UARGA_LedgeHang::Drop()
{
	UCharacterMovementComponent* Movement = GetCharacter()->GetCharacterMovement();
	Phase = EPhase::Dropping;
	IgnoreWalls();
	IgnoreWalls(ARLedgeHang::DropTurnAside);
	Movement->SetMovementMode(MOVE_Flying);
	Movement->StopMovementImmediately();

	if (UAnimMontage* Montage = PlayClip(DropAnim, 0.f, BlendSeconds, ShimmyBlendOutTrigger, DropRate, EMontageBlendMode::Inertialization))
	{
		WarpFeetTo(DropTurnTargetName, ARLedgeHang::DropTurnFeet(Ledge.Edge, Ledge.Inward), -ARLedgeHang::Rightward(Ledge.Inward), Montage, 0.f, DropTurnTime);
		WarpFeetTo(WarpTargetName, ARLedgeHang::HangFeet(Ledge.Edge, Ledge.Inward), Ledge.Inward, Montage, DropTurnTime, Montage->GetPlayLength() - ShimmyBlendOutTrigger);
		return;
	}
	MoveWithoutClip(Ledge.HangCenter, Ledge.Inward);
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

void UARGA_LedgeHang::Hang(float BlendIn)
{
	Phase = EPhase::Hanging;
	UCharacterMovementComponent* Movement = GetCharacter()->GetCharacterMovement();
	// The move without a clip ends walking.
	Movement->SetMovementMode(MOVE_Flying);
	Movement->StopMovementImmediately();
	if (UAnimMontage* Montage = PlayClip(HangAnim, 0.f, BlendIn))
	{
		const FName Section = Montage->GetSectionName(0);
		CurrentActorInfo->GetAnimInstance()->Montage_SetNextSection(Section, Section, Montage);
	}
}

void UARGA_LedgeHang::Shimmy(const FVector& Direction)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const int32 Side = ARLedgeHang::ShimmySide(Direction, Ledge.Inward);
	if (Side != PushSide || GetPushedSeconds() <= 0.0)
	{
		PushSide = Side;
		PushStartTime = Now;
	}
	LastPushTime = Now;
	if (Phase == EPhase::Leaping && PushStartTime <= LeapStartTime && GetLeapTime() < SideLeapHeldCuts)
	{
		return;
	}
	const bool bTurnsBack = Phase == EPhase::Shimmying && Side != StepSide;
	const bool bIsReady = Phase == EPhase::Readying && Side == StepSide;
	if (Side == 0 || bTurnsBack || bIsReady || PressedWay.IsSet() || !CanMoveOn())
	{
		return;
	}
	if (TakeNextLedge(Side))
	{
		PlayStep(Side);
	}
	else if (GetPushedSeconds() >= ReadyAfterSeconds)
	{
		GetReady(Side);
	}
}

double UARGA_LedgeHang::GetPushedSeconds() const
{
	// Shimmy is called every frame while a key is held.
	const UWorld* World = GetWorld();
	const double Now = World->GetTimeSeconds();
	return Now - LastPushTime <= World->GetDeltaSeconds() * 1.5 ? FMath::Max(Now - PushStartTime, UE_DOUBLE_SMALL_NUMBER) : 0.0;
}

void UARGA_LedgeHang::GetReady(int32 Side)
{
	FARHangLedge Next;
	if (ReadyAnim[Side > 0] && FindLeap(Side > 0 ? ARLedgeHang::EWay::Right : ARLedgeHang::EWay::Left, Next))
	{
		Phase = EPhase::Readying;
		StepSide = Side;
		PlayReady(0.f, ShimmyChainBlendSeconds);
		StayReady();
	}
}

void UARGA_LedgeHang::PlayReady(float StartTime, float BlendIn)
{
	PlayClip(ReadyAnim[StepSide > 0], StartTime, BlendIn, ShimmyBlendOutTrigger);
}

void UARGA_LedgeHang::StayReady()
{
	if (Phase != EPhase::Readying)
	{
		return;
	}
	if (PushSide != StepSide || GetPushedSeconds() <= 0.0)
	{
		Hang(ReadyEndSeconds);
		return;
	}
	GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UARGA_LedgeHang::StayReady);
}

void UARGA_LedgeHang::ClimbOn(const FVector& Push, bool bForwardHeld)
{
	if (!bJustGrabbed || !CanMoveOn())
	{
		return;
	}
	// Only the first push counts: a key held through a later move must not climb.
	bJustGrabbed = false;
	// At 45 degrees, forward into the wall climbs while a diagonal key chord still shimmies.
	if (!PressedWay.IsSet() && ARLedgeHang::PushesIn(Push, Ledge.Inward) && (bForwardHeld || ARLedgeHang::ShimmySide(Push, Ledge.Inward) == 0))
	{
		Climb();
	}
}

void UARGA_LedgeHang::PlayStep(int32 Side)
{
	const bool bChained = Phase == EPhase::Shimmying && Side == StepSide;
	const float StartTime = !bChained ? 0.f : bStepTurnsCorner ? CornerChainSeconds : ShimmyChainStart;
	const float BlendIn = Phase == EPhase::Hanging ? ShimmyBlendSeconds : Phase == EPhase::Leaping ? BlendSeconds : Phase == EPhase::Readying ? ReadyEndSeconds : ShimmyChainBlendSeconds;
	Phase = EPhase::Shimmying;
	StepSide = Side;
	if (UAnimMontage* Montage = PlayClip(StepClip, StartTime, BlendIn, ShimmyBlendOutTrigger, bChained && !bStepTurnsCorner ? ShimmyHeldRate : 1.f))
	{
		MoveOnTime = Montage->GetPlayLength() - (bStepTurnsCorner ? CornerChainSeconds : ShimmyChainBeforeEnd);
		WarpFeetTo(WarpTargetName, ARLedgeHang::HangFeet(Ledge.Edge, Ledge.Inward), Ledge.Inward, Montage, StartTime, Montage->GetPlayLength() - ShimmyBlendOutTrigger);
		return;
	}
	MoveWithoutClip(Ledge.HangCenter, Ledge.Inward);
}

bool UARGA_LedgeHang::TakeNextLedge(int32 Side)
{
	const ACharacter& Character = *GetCharacter();
	const FVector Along = ARLedgeHang::Rightward(Ledge.Inward) * Side;
	FARHangLedge Next;
	double Step = ARLedgeHang::ShimmyStep;
	double ToCorner = 0.0;
	bool bOutside = false;
	if (ARParkourProbe::FindHangLedgeAround(Character, Ledge, Side, Next))
	{
		bOutside = FVector::DotProduct(Next.Inward, Along) < 0.0;
		ToCorner = FVector::DotProduct(Next.Edge - Ledge.Edge, Along);
		Step = ARLedgeHang::StepToCorner(ToCorner - (bOutside ? ARLedgeHang::ToOutsideCorner : ARLedgeHang::ToInsideCorner));
	}
	const bool bTurn = Step == 0.0;
	FARHangLedge Across;
	if (bTurn && bOutside && ARParkourProbe::FindLeapLedge(Character, Ledge, Side > 0 ? ARLedgeHang::EWay::Right : ARLedgeHang::EWay::Left, Across))
	{
		// Too narrow a gap to turn into: the camera would be in the other wall.
		return false;
	}
	if (!bTurn && !ARParkourProbe::FindHangLedgeBeside(Character, Ledge, Side, Step, Next))
	{
		// Right up to the end of the ledge: from farther away the next one may be out of reach of a leap.
		for (Step = ARLedgeHang::ShimmyStep; !ARParkourProbe::FindHangLedgeBeside(Character, Ledge, Side, Step, Next); Step -= (ARLedgeHang::ShimmyStep - ARLedgeHang::ShortestStep) * 0.5)
		{
			if (Step <= ARLedgeHang::ShortestStep)
			{
				return false;
			}
		}
	}
	StepStart = Ledge;
	bStepTurnsCorner = bTurn;
	StepClip = (!bTurn ? ShimmyAnim : bOutside ? OutsideCornerAnim : InsideCornerAnim)[Side > 0];
	if (bTurn)
	{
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

bool UARGA_LedgeHang::CanMoveOn() const
{
	if (Misses())
	{
		return false;
	}
	const bool bCanCut = Phase == EPhase::Grabbing || Phase == EPhase::Shimmying || (Phase == EPhase::Leaping && MoveOnTime > 0.f);
	if (!bCanCut)
	{
		return Phase == EPhase::Hanging || Phase == EPhase::Readying;
	}
	return GetClipTime().Get(-1.f) >= MoveOnTime && HasReachedLedge();
}

void UARGA_LedgeHang::Go(ARLedgeHang::EWay Way)
{
	using ARLedgeHang::EWay;
	FARHangLedge Next;
	if (Way == EWay::Back && IsOnLedge() && !HasWallBehind())
	{
		Way = EWay::Down;
	}
	if (Way == EWay::Down && IsOnLedge() && !ARParkourProbe::FindLeapLedge(*GetCharacter(), Ledge, Way, Next))
	{
		LetGo();
		return;
	}
	if (!CanMoveOn())
	{
		GoAfterMove(Way);
		return;
	}
	PressedWay.Reset();
	if (Way == EWay::Off)
	{
		LetGo();
		return;
	}
	const int32 Side = ARLedgeHang::SideOf(Way);
	if (Way == EWay::Down || Way == EWay::Back)
	{
		Leap(Way);
	}
	else if (Side != 0)
	{
		Leap(Way) || StepToLeap(Way) || Climb();
	}
	else
	{
		Climb() || Leap(Way);
	}
}

void UARGA_LedgeHang::GoAfterMove(ARLedgeHang::EWay Way)
{
	if (Phase == EPhase::Climbing || Phase == EPhase::None)
	{
		return;
	}
	const bool bWaits = PressedWay.IsSet();
	PressedWay = Way;
	UAnimInstance* Anim = CurrentActorInfo->GetAnimInstance();
	if (Phase == EPhase::Shimmying && !bStepTurnsCorner && Anim)
	{
		Anim->Montage_SetPlayRate(GetCurrentMontage(), ShimmyHurryRate);
	}
	if (!bWaits)
	{
		GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UARGA_LedgeHang::GoWhenReady);
	}
}

void UARGA_LedgeHang::GoWhenReady()
{
	if (!PressedWay.IsSet())
	{
		return;
	}
	if (!CanMoveOn())
	{
		GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UARGA_LedgeHang::GoWhenReady);
		return;
	}
	Go(PressedWay.GetValue());
}

bool UARGA_LedgeHang::HasWallBehind() const
{
	FARHangLedge Next;
	return IsOnLedge() && ARParkourProbe::FindLeapLedge(*GetCharacter(), Ledge, ARLedgeHang::EWay::Back, Next);
}

bool UARGA_LedgeHang::FindLeap(ARLedgeHang::EWay Way, FARHangLedge& Out) const
{
	const ACharacter& Character = *GetCharacter();
	const int32 Side = ARLedgeHang::SideOf(Way);
	FARHangLedge Beside;
	// To a side only a gap is leapt: where the ledge goes on for two steps, the hands walk.
	const bool bGoesOn = Side != 0 && ARParkourProbe::FindHangLedgeBeside(Character, Ledge, Side, ARLedgeHang::ShimmyStep, Beside)
		&& ARParkourProbe::FindHangLedgeBeside(Character, Beside, Side, ARLedgeHang::ShimmyStep, Out);
	return !bGoesOn && ARParkourProbe::FindLeapLedge(Character, Ledge, Way, Out);
}

bool UARGA_LedgeHang::StepToLeap(ARLedgeHang::EWay Way)
{
	const int32 Side = ARLedgeHang::SideOf(Way);
	const FARHangLedge Start = Ledge;
	FARHangLedge Next;
	bool bLeaps = false;
	for (int32 Step = 0; !bLeaps && Step < MaxStepsToLeap && TakeNextLedge(Side) && !bStepTurnsCorner; ++Step)
	{
		bLeaps = FindLeap(Way, Next);
	}
	Ledge = Start;
	if (!bLeaps || !TakeNextLedge(Side))
	{
		return false;
	}
	PlayStep(Side);
	GoAfterMove(Way);
	return true;
}

bool UARGA_LedgeHang::Leap(ARLedgeHang::EWay Way)
{
	FARHangLedge Next;
	if (!FindLeap(Way, Next))
	{
		return false;
	}
	const int32 Index = static_cast<int32>(Way);
	const int32 Other = Index - 2;
	const bool bAside = Other < 0;
	// Only from about halfway into the pose: before that the ordinary leap is closer.
	const bool bReady = bAside && Phase == EPhase::Readying && StepSide == ARLedgeHang::SideOf(Way) && ReadyLeapAnim[Index] && GetClipTime().Get(0.f) >= ReadyWaits * 0.5f;
	// Out of a leap, or ready for one, the body hangs under one hand.
	const float BlendIn = Phase == EPhase::Leaping || Phase == EPhase::Readying ? BlendSeconds : ShimmyBlendSeconds;
	Phase = EPhase::Leaping;
	MoveOnTime = bAside ? SideLeapPressCuts : 0.f;
	LeapStartTime = GetWorld()->GetTimeSeconds();
	LeapViewTop = FMath::Min(Ledge.Edge.Z, Next.Edge.Z);
	LeapViewGap = FMath::Abs(FVector::DotProduct(Next.Edge - Ledge.Edge, Ledge.Inward));
	// The body also passes what is between the two.
	const double Aside = FVector::DotProduct(Next.Edge - Ledge.Edge, ARLedgeHang::Rightward(Ledge.Inward));
	IgnoreWalls(Aside * 0.5);
	Ledge = Next;
	IgnoreWalls();
	const bool bMirrored = !bAside && StepSide < 0 && MirroredLeapAnim[Other];
	bLeapsBack = Way == ARLedgeHang::EWay::Back;
	if (bLeapsBack)
	{
		LeapViewFrom = GetCharacter()->GetActorRotation().Yaw + ViewYawOffset;
		const bool bLooksThere = FVector::DotProduct(GetCharacter()->GetControlRotation().Vector(), Ledge.Inward) > 0.0;
		LeapViewTurn = bLooksThere ? 0.f : bMirrored ? -180.f : 180.f;
		ViewYawOffset += bLooksThere ? 180.f : 0.f;
	}
	UAnimSequenceBase* Clip = bReady ? ReadyLeapAnim[Index] : bMirrored ? MirroredLeapAnim[Other] : LeapAnim[Index];
	if (UAnimMontage* Montage = PlayClip(Clip, bReady ? ReadyLeapStart : 0.f, BlendIn, ShimmyBlendOutTrigger))
	{
		WarpFeetTo(WarpTargetName, ARLedgeHang::HangFeet(Ledge.Edge, Ledge.Inward), Ledge.Inward, Montage, bAside ? SideLeapLeaves : LeapLeaves[Other], bAside ? SideLeapHolds : LeapHolds[Other]);
		return true;
	}
	MoveWithoutClip(Ledge.HangCenter, Ledge.Inward);
	return true;
}

float UARGA_LedgeHang::GetViewYaw() const
{
	if (Phase != EPhase::Leaping || !bLeapsBack)
	{
		return GetCharacter()->GetActorRotation().Yaw + ViewYawOffset;
	}
	return LeapViewFrom + LeapViewTurn * FMath::SmoothStep(LeapViewTurns, LeapViewTurned, GetLeapTime());
}

float UARGA_LedgeHang::GetViewRise() const
{
	if (Phase != EPhase::Leaping || !bLeapsBack)
	{
		return 0.f;
	}
	const float Time = GetLeapTime();
	const double Rise = ARLedgeHang::LeapBackViewRise(LeapViewTop - GetCharacter()->GetActorLocation().Z, LeapViewGap, FRotator::NormalizeAxis(GetCharacter()->GetControlRotation().Pitch));
	return Rise * (FMath::SmoothStep(0.f, LeapViewUp, Time) - FMath::SmoothStep(LeapViewSinks, LeapViewTurned, Time));
}

float UARGA_LedgeHang::GetLeapTime() const
{
	return GetClipTime().Get(LeapViewTurned);
}

TOptional<float> UARGA_LedgeHang::GetClipTime() const
{
	const UAnimInstance* Anim = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
	const UAnimMontage* Clip = GetCurrentMontage();
	return Anim && Clip ? Anim->Montage_GetPosition(Clip) : TOptional<float>();
}

bool UARGA_LedgeHang::Climb()
{
	const ACharacter* Character = GetCharacter();
	if (!ARParkourProbe::ClimbPathClear(*Character, Ledge))
	{
		return false;
	}
	const bool bFlowsOn = Phase == EPhase::Grabbing;
	const float StartTime = bFlowsOn ? ClimbFlowStart : 0.f;
	Phase = EPhase::Climbing;
	if (UAnimMontage* Montage = PlayClip(ClimbAnim, StartTime, BlendSeconds, BlendSeconds, bFlowsOn ? ClimbFlowRate : 1.f))
	{
		if (bFlowsOn)
		{
			PlayOnAt(1.f, (ClimbPullTime - ClimbFlowStart) / ClimbFlowRate);
		}
		const FVector Feet = Ledge.StandCenter - FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		WarpFeetTo(WarpTargetName, Feet, Ledge.Inward, Montage, StartTime, Montage->GetPlayLength() - BlendSeconds);
		BeginClimbIK(Montage);
		return true;
	}
	MoveWithoutClip(Ledge.StandCenter, Ledge.Inward);
	return true;
}

void UARGA_LedgeHang::PlayOnAt(float Rate, float Seconds)
{
	const auto SetRate = [this, Rate, Clip = MakeWeakObjectPtr(GetCurrentMontage())]
	{
		UAnimInstance* Anim = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
		if (Anim && Clip.IsValid() && Clip == GetCurrentMontage())
		{
			Anim->Montage_SetPlayRate(Clip.Get(), Rate);
		}
	};
	FTimerHandle Timer;
	GetWorld()->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(this, SetRate), Seconds, false);
}

void UARGA_LedgeHang::MissAfter(float Seconds)
{
	if (!Misses())
	{
		return;
	}
	const auto Fall = [this, Clip = MakeWeakObjectPtr(GetCurrentMontage())]
	{
		if (IsActive() && Clip.IsValid() && Clip == GetCurrentMontage())
		{
			EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
		}
	};
	FTimerHandle Timer;
	GetWorld()->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(this, Fall), Seconds, false);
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
	if (!IsOnLedge())
	{
		GoAfterMove(ARLedgeHang::EWay::Off);
		return;
	}
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UARGA_LedgeHang::OnMoveDone()
{
	const bool bToNewLedge = Phase == EPhase::Dropping || Phase == EPhase::Leaping;
	if (Phase == EPhase::Grabbing && Misses())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
	}
	else if (Phase == EPhase::Grabbing || (bToNewLedge && HasReachedLedge()))
	{
		Hang();
	}
	else if (bToNewLedge)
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
	}
	else if (Phase == EPhase::Readying)
	{
		PlayReady(ReadyWaits, ShimmyChainBlendSeconds);
	}
	else if (Phase == EPhase::Climbing)
	{
		FinishClimb();
	}
}
