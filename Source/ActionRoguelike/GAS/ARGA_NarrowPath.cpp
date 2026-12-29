// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGA_NarrowPath.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/ARNarrowPathActor.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARGameplayTags.h"
#include "MotionWarpingComponent.h"

namespace
{
	const FName PathWarpTargetName(TEXT("NarrowPath"));
	/** A clip that another one follows ends this late (s): see UARGA_ClipMove::PlayClip. */
	constexpr float FollowedBlendOutTrigger = 0.02f;
	/** With the key held the next clip takes over this long (s) before the end: the poses join within 7 cm, and a frame at 30 fps is shorter. */
	constexpr float ChainBeforeEnd = 0.05f;
	constexpr float ChainBlendSeconds = 0.1f;
	/** The root turns under a body that stays as it is: the pose before, blended in for longer, would turn along with it. */
	constexpr float TurnBlendSeconds = 0.05f;
	/** As high above the line (cm) as a walking capsule floats, or the ground would stop it. */
	constexpr double FloatHeight = 2.0;
	/** Farther than this (cm) from where a move should end, something held the body up. */
	constexpr double TargetMissedCm = 20.0;
}

UARGA_NarrowPath::UARGA_NarrowPath()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	SetAssetTags(FGameplayTagContainer(TAG_Ability_NarrowPath.GetTag()));
	ActivationOwnedTags.AddTag(TAG_State_NarrowPath.GetTag());
	ActivationOwnedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Attacking.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Parkouring.GetTag());
	ActivationBlockedTags.AddTag(TAG_State_Throwing.GetTag());

	const auto LoadClips = [](const TCHAR* Kind, const TCHAR* Twin)
	{
		const auto Load = [Kind, Twin](const TCHAR* Role)
		{
			return UARGA_ClipMove::LoadClip(FString::Printf(TEXT("/Game/Parkour/NarrowPath/A_NarrowPath_%s%s%s"), Kind, Role, Twin));
		};
		FARNarrowPathClips Clips;
		Clips.Enter = Load(TEXT("Enter"));
		Clips.Idle = Load(TEXT("Idle"));
		Clips.Step = Load(TEXT("Step"));
		Clips.StepBack = Load(TEXT("StepBack"));
		Clips.Turn = Load(TEXT("Turn"));
		Clips.CornerIn = Load(TEXT("CornerIn"));
		Clips.CornerOut = Load(TEXT("CornerOut"));
		Clips.Leave = Load(TEXT("Leave"));
		Clips.LeaveBack = Load(TEXT("LeaveBack"));
		return Clips;
	};
	// The clips are made with the wall on the right; the mirrored twins have it on the left.
	static const FARNarrowPathClips Ledge[2] = {LoadClips(TEXT("Ledge"), TEXT("_Mirror")), LoadClips(TEXT("Ledge"), TEXT(""))};
	static const FARNarrowPathClips Gap[2] = {LoadClips(TEXT("Gap"), TEXT("_Mirror")), LoadClips(TEXT("Gap"), TEXT(""))};
	static const FARNarrowPathClips Beam[2] = {LoadClips(TEXT("Beam"), TEXT("_Mirror")), LoadClips(TEXT("Beam"), TEXT(""))};
	for (int32 Side = 0; Side < 2; ++Side)
	{
		LedgeClips[Side] = Ledge[Side];
		GapClips[Side] = Gap[Side];
		BeamClips[Side] = Beam[Side];
	}
}

bool UARGA_NarrowPath::Enter(AARNarrowPath& InPath, const FVector& Push, TOptional<double>& OutLeft)
{
	if (IsActive() || !GetCharacter())
	{
		return false;
	}
	for (const int32 Way : {1, -1})
	{
		const double End = Way > 0 ? 0.0 : InPath.GetLength();
		const TOptional<double> Left = ARNarrowPath::LeftToEnter(Push, GetFeet() - InPath.PointAt(End), InPath.DirectionAt(End) * Way);
		if (Left && *Left > 0.0)
		{
			OutLeft = Left;
		}
		else if (Left)
		{
			Path = &InPath;
			FacingWay = Way;
			Distance = End;
			return GetAbilitySystemComponentFromActorInfo()->TryActivateAbility(CurrentSpecHandle);
		}
	}
	return false;
}

void UARGA_NarrowPath::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* /*TriggerEventData*/)
{
	if (!GetCharacter() || !Path.IsValid() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	UCharacterMovementComponent* Movement = GetCharacter()->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Flying);
	Movement->StopMovementImmediately();
	MoveWay = FacingWay;
	const FRotator View = GetCharacter()->GetControlRotation();
	ViewWay = FVector::DotProduct(View.Vector(), Path->DirectionAt(Distance) * FacingWay) < -0.3 ? -FacingWay : FacingWay;
	const USkeletalMeshComponent* Mesh = GetCharacter()->GetMesh();
	bLeftFootFirst = FVector::DotProduct(Mesh->GetSocketLocation(TEXT("foot_l")) - Mesh->GetSocketLocation(TEXT("foot_r")), Path->DirectionAt(Distance) * FacingWay) >= 0.0;
	MoveFrom = Target = GetFeet();
	ViewFrom = ViewTo = View.Yaw;
	const double EnterTo = ARNarrowPath::MovesOf(Path->Kind).EnterTo;
	MoveTo(EPhase::Entering, FacingWay > 0 ? EnterTo : Path->GetLength() - EnterTo, GetClips().Enter);
}

void UARGA_NarrowPath::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	ACharacter* Character = GetCharacter();
	if (Character && Phase != EPhase::None)
	{
		Phase = EPhase::None;
		UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
		for (const TWeakObjectPtr<UPrimitiveComponent>& Wall : IgnoredWalls)
		{
			Capsule->IgnoreComponentWhenMoving(Wall.Get(), false);
		}
		IgnoredWalls.Reset();
		if (UMotionWarpingComponent* Warping = Character->FindComponentByClass<UMotionWarpingComponent>())
		{
			Warping->RemoveWarpTarget(PathWarpTargetName);
		}
		UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		if (GapExit && Movement->MovementMode != MOVE_Walking && !GetAbilitySystemComponentFromActorInfo()->HasMatchingGameplayTag(TAG_State_Dead.GetTag()))
		{
			// The gap is narrower than the capsule: colliding with both walls again, the body would be stuck for good.
			Character->SetActorLocation(*GapExit + FVector(0.0, 0.0, Capsule->GetScaledCapsuleHalfHeight()), false, nullptr, ETeleportType::ResetPhysics);
		}
		GapExit.Reset();
		if (Movement->MovementMode == MOVE_Flying)
		{
			Movement->SetMovementMode(MOVE_Falling);
		}
	}
	ClipTask = nullptr;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UARGA_NarrowPath::Walk(const FVector& Push)
{
	if (!Path.IsValid())
	{
		OnMoveBroken();
		return;
	}
	const int32 Way = ARNarrowPath::PushWay(Push, Path->DirectionAt(Distance));
	const bool bChained = CanChain(Way);
	if (Way == 0 || (Phase != EPhase::Idle && !bChained))
	{
		return;
	}
	if (Way != FacingWay && Path->Kind != EARNarrowPathKind::Gap)
	{
		TurnAround();
		return;
	}
	Advance(Way, bChained ? ChainBlendSeconds : BlendSeconds);
}

void UARGA_NarrowPath::TurnAround()
{
	UAnimSequenceBase* Clip = GetClips().Turn;
	FacingWay = -FacingWay;
	MoveWay = FacingWay;
	MoveTo(EPhase::Turning, Distance, Clip, Path->Kind == EARNarrowPathKind::Ledge ? TurnBlendSeconds : BlendSeconds);
}

void UARGA_NarrowPath::Advance(int32 Way, float BlendIn)
{
	const ARNarrowPath::FMoves& Moves = ARNarrowPath::MovesOf(Path->Kind);
	const FARNarrowPathClips& Clips = GetClips();
	const bool bBackwards = Way != FacingWay;
	const double End = Way > 0 ? Path->GetLength() : 0.0;
	double Corner = 0.0;
	bool bInwards = false;
	const bool bCorner = Path->FindCorner(Distance, Way, Corner, bInwards);
	// Backwards the body leaves by the enter clip in reverse.
	const double Left = bCorner ? (Corner - Distance) * Way - ARNarrowPath::ToCorner : (End - Distance) * Way - (bBackwards ? Moves.EnterTo : Moves.LeaveFrom);
	const double Step = ARNarrowPath::NextStep(Left, Moves.Step);

	MoveWay = Way;
	if (Step > 0.0)
	{
		MoveTo(EPhase::Stepping, Distance + Way * Step, bBackwards ? Clips.StepBack : Clips.Step, BlendIn);
	}
	else if (bCorner)
	{
		// The body also passes the pieces of wall at the corner itself.
		IgnoreWalls(Path->PointAt(Corner), Path->PointAt(Corner));
		MoveTo(EPhase::Cornering, Corner + Way * ARNarrowPath::PastCorner, bInwards ? Clips.CornerIn : Clips.CornerOut, BlendIn);
	}
	else
	{
		MoveTo(EPhase::Leaving, End + Way * Moves.LeaveTo, bBackwards ? Clips.LeaveBack : Clips.Leave, BlendIn);
	}
}

void UARGA_NarrowPath::MoveTo(EPhase InPhase, double InDistance, UAnimSequenceBase* Clip, float BlendIn)
{
	ViewFrom = GetViewYaw();
	MoveFrom = GetFeet();
	Phase = InPhase;
	MoveStart = Distance;
	Distance = InDistance;
	ViewTo = ViewYawAt(Distance);
	const FVector Facing = Path->DirectionAt(Distance) * FacingWay;
	Target = Path->PointAt(Distance) + FVector(0.0, 0.0, FloatHeight);
	float BlendOutTrigger = FollowedBlendOutTrigger;
	if (Phase == EPhase::Leaving)
	{
		Target += Path->AwayFromWallAt(Distance) * ARNarrowPath::MovesOf(Path->Kind).LeaveAside;
		BlendOutTrigger = BlendSeconds;
	}
	if (Path->Kind == EARNarrowPathKind::Gap)
	{
		const double Out = ARNarrowPath::GapMoves.LeaveTo;
		GapExit = Path->PointAt(Distance * 2.0 < Path->GetLength() ? -Out : Path->GetLength() + Out) + FVector(0.0, 0.0, FloatHeight);
	}
	IgnoreWalls(GetFeet(), Target);
	if (UAnimMontage* Montage = PlayClip(Clip, 0.f, BlendIn, BlendOutTrigger))
	{
		WarpFeetTo(PathWarpTargetName, Target, Facing, Montage, 0.f, Montage->GetPlayLength() - BlendOutTrigger);
		return;
	}
	MoveWithoutClip(Target + FVector(0.0, 0.0, GetCharacter()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), Facing);
}

void UARGA_NarrowPath::IgnoreWalls(const FVector& From, const FVector& To)
{
	const ACharacter* Character = GetCharacter();
	UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FVector Way(To.X - From.X, To.Y - From.Y, 0.0);
	TArray<FOverlapResult> Overlaps;
	GetWorld()->OverlapMultiByChannel(Overlaps, (From + To) * 0.5 + FVector(0.0, 0.0, HalfHeight), Way.ToOrientationQuat(), ECC_Pawn,
		FCollisionShape::MakeBox(FVector(Way.Size() * 0.5 + Radius, Radius, HalfHeight)), FCollisionQueryParams(SCENE_QUERY_STAT(ARNarrowPathWalls), false, Character));
	for (const FOverlapResult& Overlap : Overlaps)
	{
		// Somebody who stands in the way stays in the way.
		if (Overlap.bBlockingHit && !Cast<APawn>(Overlap.GetActor()))
		{
			Capsule->IgnoreComponentWhenMoving(Overlap.GetComponent(), true);
			IgnoredWalls.AddUnique(Overlap.Component);
		}
	}
}

void UARGA_NarrowPath::Idle()
{
	Phase = EPhase::Idle;
	UCharacterMovementComponent* Movement = GetCharacter()->GetCharacterMovement();
	// The move without a clip ends walking.
	Movement->SetMovementMode(MOVE_Flying);
	Movement->StopMovementImmediately();
	if (UAnimMontage* Montage = PlayClip(GetClips().Idle))
	{
		const FName Section = Montage->GetSectionName(0);
		CurrentActorInfo->GetAnimInstance()->Montage_SetNextSection(Section, Section, Montage);
	}
}

bool UARGA_NarrowPath::CanChain(int32 Way) const
{
	const UAnimInstance* Anim = CurrentActorInfo ? CurrentActorInfo->GetAnimInstance() : nullptr;
	const UAnimMontage* Clip = GetCurrentMontage();
	return Phase != EPhase::Idle && Phase != EPhase::Leaving && Way == MoveWay && Anim && Clip
		&& Anim->Montage_GetPosition(Clip) >= Clip->GetPlayLength() - ChainBeforeEnd && HasReachedTarget();
}

bool UARGA_NarrowPath::HasReachedTarget() const
{
	return FVector::Dist(GetFeet(), Target) <= TargetMissedCm;
}

float UARGA_NarrowPath::GetViewYaw() const
{
	const double Way = FVector::Dist2D(MoveFrom, Target);
	const double Done = Way > 1.0 ? FMath::Clamp(1.0 - FVector::Dist2D(GetFeet(), Target) / Way, 0.0, 1.0) : 1.0;
	return ViewFrom + FMath::FindDeltaAngleDegrees(ViewFrom, ViewTo) * Done;
}

float UARGA_NarrowPath::ViewYawAt(double At) const
{
	const double Along = (Path->DirectionAt(At) * ViewWay).Rotation().Yaw;
	// Off the end the held key has to lead straight on.
	if (Path->Kind != EARNarrowPathKind::Ledge || Phase == EPhase::Leaving)
	{
		return Along;
	}
	double Corner = 0.0;
	bool bInwards = false;
	const bool bWallBehind = Path->FindCorner(At, -ViewWay, Corner, bInwards) && bInwards;
	const double ToWall = ARNarrowPath::ViewToWall(bWallBehind ? FMath::Abs(At - Corner) + ARNarrowPath::WallGap : ARNarrowPath::ViewArm);
	return Along + (Path->IsWallOnRight(ViewWay) ? ToWall : -ToWall);
}

FVector UARGA_NarrowPath::GetAwayFromWall() const
{
	return Path.IsValid() && Path->Kind == EARNarrowPathKind::Ledge ? Path->AwayFromWallAt(Distance) : FVector::ZeroVector;
}

FVector UARGA_NarrowPath::GetFeet() const
{
	const ACharacter* Character = GetCharacter();
	return Character->GetActorLocation() - FVector(0.0, 0.0, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
}

const FARNarrowPathClips& UARGA_NarrowPath::GetClips() const
{
	if (Path->Kind == EARNarrowPathKind::Beam)
	{
		return BeamClips[bLeftFootFirst ? 1 : 0];
	}
	const int32 Side = Path->IsWallOnRight(FacingWay) ? 1 : 0;
	return Path->Kind == EARNarrowPathKind::Ledge ? LedgeClips[Side] : GapClips[Side];
}

void UARGA_NarrowPath::OnMoveDone()
{
	const bool bReached = HasReachedTarget();
	if (Phase == EPhase::Leaving && bReached)
	{
		GetCharacter()->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
		return;
	}
	if (!Path.IsValid() || (Phase == EPhase::Entering && !bReached))
	{
		// The move without a clip ends walking: EndAbility would take that for a body that got out.
		GetCharacter()->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
		OnMoveBroken();
		return;
	}
	if (!bReached)
	{
		// The clip plays to its end even when the body is held up; the next move has to start from where the body is.
		Distance = MoveStart;
	}
	Idle();
}
