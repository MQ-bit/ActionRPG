// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARGaspAnimInstance.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimClassInterface.h"
#include "BoneControllers/AnimNode_FootPlacement.h"
#include "BoneControllers/AnimNode_StrideWarping.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/ARMovement.h"
#include "GAS/ARGameplayTags.h"
#include "Misc/PackageName.h"
#include "PoseSearch/AnimNode_PoseSearchHistoryCollector.h"
#include "PoseSearch/MotionMatchingAnimNodeLibrary.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "Types/TagTypes.h"

namespace
{
	/** Slower than any step (cm/s): a body in the air that something has stopped. */
	constexpr double BlockedSpeed = 20.0;
}

UARGaspAnimInstance::UARGaspAnimInstance()
{
	const auto Load = [](const TCHAR* Package) { return FPackageName::DoesPackageExist(Package) ? LoadObject<UPoseSearchDatabase>(nullptr, Package) : nullptr; };
	static UPoseSearchDatabase* const LeftAhead = Load(TEXT("/Game/Parkour/Jump/PSD_RunJump_LeftAhead"));
	static UPoseSearchDatabase* const RightAhead = Load(TEXT("/Game/Parkour/Jump/PSD_RunJump_RightAhead"));
	static UPoseSearchDatabase* const LeftAheadWalk = Load(TEXT("/Game/Parkour/Jump/PSD_WalkJump_LeftAhead"));
	static UPoseSearchDatabase* const RightAheadWalk = Load(TEXT("/Game/Parkour/Jump/PSD_WalkJump_RightAhead"));
	LeftAheadJump = LeftAhead;
	RightAheadJump = RightAhead;
	LeftAheadWalkJump = LeftAheadWalk;
	RightAheadWalkJump = RightAheadWalk;
	// The plugin lays its overlay pose over the arms in the body's space, so a swinging arm folds the fingers into the palm (ADR-109).
	AnimNames.LayeringArmLeftName = NAME_None;
	AnimNames.LayeringArmRightName = NAME_None;
}

float UARGaspAnimInstance::GetMatchingBlendTimeWithLanding() const
{
	if (MovingJump)
	{
		return MovingJumpBlendTime;
	}
	// The plugin forces a new search on this frame (mode changed), so it is the one that picks the land clip.
	const bool bJustLanded = MovementMode == MovementModeTags::Grounded && PreviousMovementMode == MovementModeTags::InAir;
	return bJustLanded ? LandingBlendTime : GetMatchingBlendTime();
}

EOffsetRootBoneMode UARGaspAnimInstance::GetOffsetRootRotationModeWithAimLock() const
{
	if (IsSlotActive(AnimNames.AnimationSlotName))
	{
		return EOffsetRootBoneMode::Release;
	}
	if (IsInPistolStance())
	{
		return bTurningToAim ? EOffsetRootBoneMode::Interpolate : EOffsetRootBoneMode::Accumulate;
	}
	return !IsMoving() && RotationMode == RotationTags::Aim && GetLegLag() >= AimMaxLegLag
		? EOffsetRootBoneMode::LockOffsetAndConsumeAnimation
		: EOffsetRootBoneMode::Accumulate;
}

EOffsetRootBoneMode UARGaspAnimInstance::GetOffsetRootTranslationMode() const
{
	// The clip below a montage has not run: it brings no root motion on its first frame, and Interpolate would leave the body behind (ADR-79).
	// The graph asks before this update, so bWasInMontage is the last one's.
	return bWasInMontage ? EOffsetRootBoneMode::Release : Super::GetOffsetRootTranslationMode();
}

float UARGaspAnimInstance::GetOffsetRootMaxRotationError() const
{
	return RotationMode == RotationTags::Aim && !IsInPistolStance() ? AimMaxLegLag : -1.f;
}

bool UARGaspAnimInstance::IsInPistolStance() const
{
	return StanceMode == TAG_Stance_PistolAiming.GetTag();
}

float UARGaspAnimInstance::GetLegLag() const
{
	return FMath::Abs(FRotator::NormalizeAxis(CharacterInfo.ActorTransform.Rotator().Yaw - CharacterInfo.RootTransform.Rotator().Yaw));
}

void UARGaspAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	const IAnimClassInterface* AnimClass = IAnimClassInterface::GetFromClass(GetClass());
	if (!AnimClass)
	{
		return;
	}
	LegTurners.Reset();
	// Set on the nodes of this instance, so the plugin's graph asset stays as it is.
	for (const FStructProperty* NodeProperty : AnimClass->GetAnimNodeProperties())
	{
		if (NodeProperty->Struct->IsChildOf(FAnimNode_StrideWarping::StaticStruct()))
		{
			FInputClampConstants& Scale = NodeProperty->ContainerPtrToValuePtr<FAnimNode_StrideWarping>(this)->StrideScaleModifier;
			Scale.bClampResult = true;
			Scale.ClampMin = 0.f;
			Scale.ClampMax = MaxStrideScale;
		}
		else if (NodeProperty->Struct->IsChildOf(FAnimNode_OrientationWarping::StaticStruct()))
		{
			FAnimNode_OrientationWarping* Node = NodeProperty->ContainerPtrToValuePtr<FAnimNode_OrientationWarping>(this);
			LegTurners.Emplace(Node, NodeProperty->ContainerPtrToValuePtr<FAnimNode_OrientationWarping>(GetClass()->GetDefaultObject())->MinRootMotionSpeedThreshold);
		}
		else if (NodeProperty->Struct->IsChildOf(FAnimNode_FootPlacement::StaticStruct()))
		{
			FootPlacement = NodeProperty->ContainerPtrToValuePtr<FAnimNode_FootPlacement>(this);
			AuthoredMaxPelvisOffset = FootPlacement->PelvisSettings.MaxOffset;
			bAuthoredFootTrace = FootPlacement->TraceSettings.bEnabled;
		}
		else if (NodeProperty->Struct->IsChildOf(FAnimNode_PoseSearchHistoryCollector_Base::StaticStruct()))
		{
			// A ledge is grabbed with the clip whose arms fit too (UARGA_LedgeHang::PickGrab); the plugin only searches by the legs.
			TArray<FBoneReference>& Bones = NodeProperty->ContainerPtrToValuePtr<FAnimNode_PoseSearchHistoryCollector_Base>(this)->CollectedBones;
			for (const TCHAR* Bone : {TEXT("hand_l"), TEXT("hand_r"), TEXT("head")})
			{
				Bones.AddUnique(FBoneReference(Bone));
			}
		}
	}
}

void UARGaspAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	// Read here: the pose may not be read on the worker thread that picks the clip.
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const FVector Feet = Mesh->GetSocketLocation(TEXT("foot_l")) - Mesh->GetSocketLocation(TEXT("foot_r"));
	const double Now = FVector::DotProduct(Feet, Mesh->GetOwner() ? Mesh->GetOwner()->GetActorForwardVector() : FVector::ZeroVector);
	LeftAheadSpeed = DeltaSeconds > 0.f ? (Now - LeftAheadCm) / DeltaSeconds : 0.0;
	LeftAheadCm = Now;
	const AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(Mesh->GetOwner());
	bRolling = Player && Player->IsRolling();

	if (FootPlacement)
	{
		// The node looks for the floor from above the foot: a hold over it would count, and the foot would be pulled up to it.
		const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Mesh->GetOwner());
		FootPlacement->TraceSettings.bEnabled = bAuthoredFootTrace && (!ASC || !ASC->HasMatchingGameplayTag(TAG_State_HoldWall.GetTag()));
	}
}

void UARGaspAnimInstance::RefreshMovingJump()
{
	// Not "left the ground": a jump just past an edge starts in the air.
	const bool bRising = MovementMode == MovementModeTags::InAir && CharacterInfo.Velocity.Z > 0.0;
	const bool bTakesOff = bRising && !bWasRising;
	bWasRising = bRising;
	if (!bRising || IsSlotActive(AnimNames.AnimationSlotName))
	{
		MovingJump = nullptr;
		return;
	}
	const double Speed = FVector::DotProduct(CharacterInfo.Velocity, CharacterInfo.ActorTransform.GetUnitAxis(EAxis::X));
	if (bTakesOff && Speed >= WalkingJumpSpeed)
	{
		const bool bRuns = Speed >= RunningJumpSpeed;
		const bool bLeftAhead = ARMovement::JumpsWithLeftAhead(LeftAheadCm + LeftAheadSpeed * JumpLegLookahead, bRuns ? ARMovement::RunJumpLead : ARMovement::WalkJumpLead);
		MovingJump = bRuns ? (bLeftAhead ? LeftAheadJump : RightAheadJump) : (bLeftAhead ? LeftAheadWalkJump : RightAheadWalkJump);
	}
}

FFloatInterval UARGaspAnimInstance::GetMatchingPlayRate() const
{
	// Sped up to the sprint, the clip landed while the body was still in the air.
	return MovingJump ? FFloatInterval(1.f, 1.f) : Super::GetMatchingPlayRate();
}

void UARGaspAnimInstance::RefreshMotionMatchingMovement(const FAnimUpdateContext& Context, const FAnimNodeReference& Node)
{
	EAnimNodeReferenceConversionResult Result{};
	const FMotionMatchingAnimNodeReference Reference = UMotionMatchingAnimNodeLibrary::ConvertToMotionMatchingNode(Node, Result);
	if (MovingJump && Result == EAnimNodeReferenceConversionResult::Succeeded)
	{
		// The plugin only interrupts when the movement mode changes, which a jump past an edge no longer does.
		UMotionMatchingAnimNodeLibrary::SetDatabaseToSearch(Reference, MovingJump, EPoseSearchInterruptMode::InterruptOnDatabaseChange);
		return;
	}
	Super::RefreshMotionMatchingMovement(Context, Node);
}

void UARGaspAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);
	RefreshMovingJump();
	bWasInMontage = IsSlotActive(AnimNames.AnimationSlotName);
	// The plugin never writes this field, so the struct default is its value outside the aim.
	CharacterInfo.MaxTurnInPlaceAngle = RotationMode == RotationTags::Aim ? AimTurnInPlaceAngle : FCharacterInfo().MaxTurnInPlaceAngle;

	const float LegLag = GetLegLag();
	bTurningToAim = IsInPistolStance() && (IsMoving() || LegLag >= AimMaxLegLag || (bTurningToAim && LegLag > 2.f));

	// A takeoff clip still plants its push-off foot after the capsule has left the ground; a locked foot would be pinned in mid-air.
	const UARGaspAnimInstance* Authored = GetDefault<UARGaspAnimInstance>(GetClass());
	const bool bInAir = MovementMode == MovementModeTags::InAir;
	// The pistol stance plants the feet itself once it stands (UARParkourIKAnimInstance): this lock would let them slide round with the body.
	const bool bOwnSteps = IsInPistolStance() && CharacterInfo.Speed < ARMovement::CrouchStillMaxSpeed;
	PlantSettings_Default.LockType = bInAir || bOwnSteps ? EFootPlacementLockType::Unlocked : Authored->PlantSettings_Default.LockType;
	PlantSettings_Stops.LockType = bInAir ? EFootPlacementLockType::Unlocked : Authored->PlantSettings_Stops.LockType;

	if (FootPlacement)
	{
		// In a hang or a roll the feet stand on nothing: the node still moves the pelvis after them, off the ledge or the floor.
		const bool bHanging = bInAir && IsSlotActive(AnimNames.AnimationSlotName);
		FootPlacement->PelvisSettings.MaxOffset = bHanging || bRolling ? 0.f : AuthoredMaxPelvisOffset;
	}

	// A jump against a wall stops while its clip runs on. The direction of no speed is noise: turned after it, the legs cross.
	const bool bBlocked = bInAir && CharacterInfo.Velocity.Size2D() < BlockedSpeed;
	for (const auto& [Node, MinClipSpeed] : LegTurners)
	{
		Node->MinRootMotionSpeedThreshold = bBlocked ? UE_BIG_NUMBER : MinClipSpeed;
	}

	const bool bPivotClip = BlendStack.DatabaseTags.Contains(AnimNames.PivotsTag);
	PlantSettings_Default.UnplantRadius = bPivotClip ? PivotUnplantRadius : Authored->PlantSettings_Default.UnplantRadius;
}
