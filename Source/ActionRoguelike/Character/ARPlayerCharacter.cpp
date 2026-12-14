// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARPlayerCharacter.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/Notifies/AnimNotifyState_MontageBlendOut.h"
#include "RootMotionModifier_SkewWarp.h"
#include "Animation/Skeleton.h"
#include "AnimNotifyState_MotionWarping.h"
#include "Blueprint/UserWidget.h"
#include "BonePose.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/GASPTraversalComponent.h"
#include "Engine/OverlapResult.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARGA_Parkour.h"
#include "GAS/ARAttributeSet.h"
#include "GAS/ARGA_Throw.h"
#include "GAS/ARGameplayTags.h"
#include "InputActionValue.h"
#include "MotionWarpingComponent.h"
#include "RootMotionModifier.h"
#include "Character/ARCharacterMovementComponent.h"
#include "Character/ARLockOnComponent.h"
#include "Character/ARParkourIKComponent.h"
#include "UI/AREnergyBarWidget.h"
#include "UI/ARHealthBarWidget.h"
#include "Core/ARCamera.h"
#include "Core/ARMovement.h"
#include "Core/ARNoise.h"
#include "Core/ARParkour.h"
#include "DrawDebugHelpers.h"
#include "HAL/IConsoleManager.h"
#include "Perception/AISense_Hearing.h"
#include "Throw/ARThrowComponent.h"
#include "Types/TagTypes.h"

static TAutoConsoleVariable<int32> CVarNoiseDebug(TEXT("ar.Noise.Debug"), 0, TEXT("1: draw every player noise as a sphere of its hearing radius for 2 s."));

namespace
{
	// Motion warping pulls the root itself to the target when the mesh lacks the montage's warp point bone (ADR-17).
	void OffsetWarpTargetsForMissingBones(const ACharacter& Character, UMotionWarpingComponent& Warping, const UAnimMontage& Montage)
	{
		USkeleton* Skeleton = Montage.GetSkeleton();
		const USkeletalMeshComponent* Mesh = Character.GetMesh();
		if (!Skeleton || !Mesh)
		{
			return;
		}
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		const FTransform MeshRotationInverse(Character.GetBaseRotationOffset().Inverse());

		TArray<FMotionWarpingWindowData> Windows;
		UMotionWarpingUtilities::GetMotionWarpingWindowsFromAnimation(&Montage, Windows);
		TArray<FName, TInlineAllocator<4>> Done;
		for (const FMotionWarpingWindowData& Window : Windows)
		{
			const URootMotionModifier_Warp* Warp = Window.AnimNotify ? Cast<URootMotionModifier_Warp>(Window.AnimNotify->RootMotionModifier) : nullptr;
			if (!Warp || Warp->WarpPointAnimProvider != EWarpPointAnimProvider::Bone || Done.Contains(Warp->WarpTargetName))
			{
				continue;
			}
			const int32 BoneIndex = RefSkeleton.FindBoneIndex(Warp->WarpPointAnimBoneName);
			const FMotionWarpingTarget* Target = Warping.FindWarpTarget(Warp->WarpTargetName);
			if (!Target || BoneIndex == INDEX_NONE || Mesh->GetBoneIndex(Warp->WarpPointAnimBoneName) != INDEX_NONE)
			{
				continue;
			}

			TArray<FBoneIndexType> RequiredBones = { 0, static_cast<FBoneIndexType>(BoneIndex) };
			RefSkeleton.EnsureParentsExistAndSort(RequiredBones);
			const FBoneContainer Bones(RequiredBones, UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::DisallowAll), *Skeleton);
			FMemMark Mark(FMemStack::Get());
			FCSPose<FCompactPose> Pose;
			UMotionWarpingUtilities::ExtractComponentSpacePose(&Montage, Bones, Window.EndTime, false, Pose);
			const FTransform Root = MeshRotationInverse * Pose.GetComponentSpaceTransform(FCompactPoseBoneIndex(0));
			const FTransform WarpPoint = MeshRotationInverse * Pose.GetComponentSpaceTransform(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIndex)));
			Warping.AddOrUpdateWarpTargetFromTransform(Warp->WarpTargetName, Root.GetRelativeTransform(WarpPoint) * Target->GetTargetTrasform());
			Done.Add(Warp->WarpTargetName);
		}
	}

	const FName FrontLedgeName(TEXT("FrontLedge"));
	// A hand counts as on the ledge in the clip while its wrist is this close to the ledge point: in height, and along the move.
	constexpr float HandContactHeightCm = 10.f;
	constexpr float HandContactDepthCm = 20.f;
	constexpr float ClipSampleSeconds = 1.f / 30.f;
	// A hand that only brushes the ledge is left alone: a few frames of IK drag the forearm through the edge.
	constexpr float HandContactMinSeconds = 0.05f;
	// The root has finished rising once it is this close (cm) to its height at the end of the clip.
	constexpr float RiseDoneCm = 1.f;
	// A FrontLedge warp that would have to take the root this far (cm) below the floor is stopped by it.
	constexpr float FloorBlockedMinCm = 2.f;
	// A ledge this much (cm) higher than the clip's own gets the body lifted before the hands reach it.
	constexpr float ReachHigherMinCm = 20.f;

	// Warping and the retargeted arms take the hands off the ledge in the game: the clip's own contact says where to put them back (ADR-22),
	// and the ledge's height above its root when the warp has to lift the body (ADR-23, 24).
	AARPlayerCharacter::FTraversalClip ReadTraversalClip(const ACharacter& Character, const UAnimMontage& Montage)
	{
		AARPlayerCharacter::FTraversalClip Clip;
		USkeleton* Skeleton = Montage.GetSkeleton();
		if (!Skeleton)
		{
			return Clip;
		}
		TArray<FMotionWarpingWindowData> Windows;
		UMotionWarpingUtilities::GetMotionWarpingWindowsFromAnimation(&Montage, Windows);
		const FMotionWarpingWindowData* LedgeWindow = Windows.FindByPredicate([](const FMotionWarpingWindowData& Window)
		{
			const URootMotionModifier_Warp* Warp = Window.AnimNotify ? Cast<URootMotionModifier_Warp>(Window.AnimNotify->RootMotionModifier) : nullptr;
			return Warp && Warp->WarpTargetName == FrontLedgeName && Warp->WarpPointAnimProvider == EWarpPointAnimProvider::Bone;
		});
		if (!LedgeWindow)
		{
			return Clip;
		}

		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		const FName BoneNames[4] = {TEXT("hand_l"), TEXT("hand_r"), Cast<URootMotionModifier_Warp>(LedgeWindow->AnimNotify->RootMotionModifier)->WarpPointAnimBoneName, NAME_None};
		int32 BoneIndices[4] = {INDEX_NONE, INDEX_NONE, INDEX_NONE, 0};
		TArray<FBoneIndexType> RequiredBones = {0};
		for (int32 Bone = 0; Bone < 3; ++Bone)
		{
			BoneIndices[Bone] = RefSkeleton.FindBoneIndex(BoneNames[Bone]);
			if (BoneIndices[Bone] == INDEX_NONE)
			{
				return Clip;
			}
			RequiredBones.AddUnique(static_cast<FBoneIndexType>(BoneIndices[Bone]));
		}
		RefSkeleton.EnsureParentsExistAndSort(RequiredBones);
		const FBoneContainer Bones(RequiredBones, UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::DisallowAll), *Skeleton);
		// Same space as the warp target, as in OffsetWarpTargetsForMissingBones.
		const FTransform MeshRotationInverse(Character.GetBaseRotationOffset().Inverse());
		// Hand left, hand right, warp point, root.
		auto Sample = [&](float Time, FTransform (&Out)[4])
		{
			FMemMark Mark(FMemStack::Get());
			FCSPose<FCompactPose> Pose;
			UMotionWarpingUtilities::ExtractComponentSpacePose(&Montage, Bones, Time, false, Pose);
			for (int32 Bone = 0; Bone < 4; ++Bone)
			{
				Out[Bone] = MeshRotationInverse * Pose.GetComponentSpaceTransform(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIndices[Bone])));
			}
		};

		// The extracted pose keeps the root still, so the hands are compared with the warp point of the same frame: it stays on the ledge all through the clip.
		FTransform AtLedge[4];
		Sample(LedgeWindow->EndTime, AtLedge);
		const FVector Forward = (AtLedge[2].GetTranslation() - AtLedge[3].GetTranslation()).GetSafeNormal2D();
		Clip.WarpEnd = LedgeWindow->EndTime;
		Clip.WarpBone = BoneNames[2];
		Clip.LedgeAboveRootAtWarpEnd = AtLedge[2].GetLocation().Z - AtLedge[3].GetLocation().Z;
		TArray<float>& LedgeAboveRoot = Clip.LedgeAboveRoot;

		// The longest run of Clip frames per hand, and the hand's mean place relative to the ledge point over it.
		int32 RunFrames[2] = {0, 0};
		FVector RunSum[2] = {FVector::ZeroVector, FVector::ZeroVector};
		int32 BestFrames[2] = {0, 0};
		const int32 Frames = FMath::FloorToInt32(Montage.GetPlayLength() / ClipSampleSeconds);
		for (int32 Frame = 0; Frame <= Frames + 1; ++Frame)
		{
			const float Time = Frame * ClipSampleSeconds;
			FTransform Now[4];
			const bool bInClip = Frame <= Frames;
			if (bInClip)
			{
				Sample(Time, Now);
				LedgeAboveRoot.Add(Now[2].GetLocation().Z - Now[3].GetLocation().Z);
			}
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FVector Offset = bInClip ? Now[Side].GetTranslation() - Now[2].GetTranslation() : FVector(BIG_NUMBER);
				const bool bOnLedge = FMath::Abs(Offset.Z) <= HandContactHeightCm && FMath::Abs(FVector::DotProduct(Offset, Forward)) <= HandContactDepthCm;
				if (bOnLedge)
				{
					++RunFrames[Side];
					RunSum[Side] += Now[Side].GetRelativeTransform(Now[2]).GetTranslation();
					continue;
				}
				if (RunFrames[Side] > BestFrames[Side])
				{
					BestFrames[Side] = RunFrames[Side];
					Clip.HandStart[Side] = (Frame - RunFrames[Side]) * ClipSampleSeconds;
					Clip.HandEnd[Side] = (Frame - 1) * ClipSampleSeconds;
					Clip.HandOffset[Side] = RunSum[Side] / RunFrames[Side];
				}
				RunFrames[Side] = 0;
				RunSum[Side] = FVector::ZeroVector;
			}
		}
		for (int32 Frame = FMath::CeilToInt32(Clip.WarpEnd / ClipSampleSeconds); Frame < LedgeAboveRoot.Num(); ++Frame)
		{
			if (LedgeAboveRoot[Frame] <= LedgeAboveRoot.Last() + RiseDoneCm)
			{
				Clip.RiseEnd = Frame * ClipSampleSeconds;
				break;
			}
		}
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (Clip.HandEnd[Side] - Clip.HandStart[Side] >= HandContactMinSeconds && (Clip.ReachTime <= 0.f || Clip.HandStart[Side] < Clip.ReachTime))
			{
				Clip.ReachTime = Clip.HandStart[Side];
			}
		}
		return Clip;
	}

	// GASP's traversal montages mark where they may be left early with this notify state; the plugin leaves there on move input.
	bool InBlendOutWindow(const UAnimMontage& Montage, float Position)
	{
		return Montage.Notifies.ContainsByPredicate([Position](const FAnimNotifyEvent& Event)
		{
			return Event.NotifyStateClass && Event.NotifyStateClass->IsA<UAnimNotifyState_MontageBlendOut>()
				&& Position >= Event.GetTriggerTime() && Position <= Event.GetEndTriggerTime();
		});
	}
}

AARPlayerCharacter::AARPlayerCharacter()
{
	TeamId = ARTeam::Player;
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);

	// The camera drives yaw; the mesh turns toward the movement direction instead.
	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.f, 540.f, 0.f);

	// Crouch: quiet (no footsteps) and low enough to hide behind ~1 m cover, since sight aims at the capsule center.
	GetCharacterMovement()->GetNavAgentPropertiesRef().bCanCrouch = true;
	GetCharacterMovement()->SetCrouchedHalfHeight(60.f);
	GetCharacterMovement()->MaxWalkSpeedCrouched = 150.f;
	GetCharacterMovement()->MaxWalkSpeed = JogSpeed;

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 400.f;
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	// Motion warping for the parkour montages comes from AGASPCharacter (MotionWarpingComponent, same subobject name).
	ParkourIK = CreateDefaultSubobject<UARParkourIKComponent>(TEXT("ParkourIK"));
	LockOn = CreateDefaultSubobject<UARLockOnComponent>(TEXT("LockOn"));
	ThrowComponent = CreateDefaultSubobject<UARThrowComponent>(TEXT("Throw"));
	ThrowAbilityClass = UARGA_Throw::StaticClass();
}

void AARPlayerCharacter::SetWalking(bool bWalk)
{
	bWalking = bWalk;
	UpdateGroundSpeed();
}

void AARPlayerCharacter::ARSprint(bool bSprint)
{
	bSprintHeld = bSprint;
	if (bSprint && bIsCrouched && !IsSliding())
	{
		UnCrouch();
	}
	UpdateGroundSpeed();
}

bool AARPlayerCharacter::IsSprinting() const
{
	return bSprintHeld && !bIsCrouched && !LockOn->IsLockedOn() && !ThrowComponent->IsAiming()
		&& !AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag());
}

bool AARPlayerCharacter::UsesGaspLocomotion() const
{
	const UARCharacterMovementComponent* Movement = Cast<UARCharacterMovementComponent>(GetCharacterMovement());
	return Movement && Movement->UsesGaspLocomotion();
}

void AARPlayerCharacter::UpdateGroundSpeed()
{
	if (UsesGaspLocomotion())
	{
		// The speeds come from the movement component's gait settings. Forced: SetDesiredGait compares against the current gait,
		// so an unforced call can leave a stale desired gait behind.
		const bool bSprint = IsSprinting();
		SetDesiredGait(bSprint ? GaitTags::Sprint : bWalking ? GaitTags::Walk : GaitTags::Run, true);
		return;
	}
	GetCharacterMovement()->MaxWalkSpeed = ARMovement::GroundSpeed(bWalking, bSprintHeld, IsSprinting(), WalkSpeed, JogSpeed, SprintSpeed);
}

float AARPlayerCharacter::GetFootstepNoiseRadius() const
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!Movement || !Movement->IsMovingOnGround())
	{
		return 0.f;
	}
	return ARNoise::FootstepRadius(GetVelocity().Size2D(), WalkSpeed, JogSpeed, WalkNoiseRadius, JogNoiseRadius, bIsCrouched, SprintSpeed, SprintNoiseRadius);
}

void AARPlayerCharacter::ReportNoise(float RadiusCm)
{
	if (RadiusCm <= 0.f || !GetWorld())
	{
		return;
	}
	const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	UAISense_Hearing::ReportNoiseEvent(this, Feet, ARNoise::LoudnessForRadius(RadiusCm), this);
	if (CVarNoiseDebug.GetValueOnGameThread() != 0)
	{
		DrawDebugSphere(GetWorld(), Feet, RadiusCm, 16, FColor::Yellow, false, 2.f);
	}
}

void AARPlayerCharacter::ReportParkourNoise(bool bMantle)
{
	ReportNoise(bMantle ? MantleNoiseRadius : VaultNoiseRadius);
}

void AARPlayerCharacter::FootstepTick()
{
	// A vault or mantle reports its own noise when it ends.
	if (!AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()))
	{
		ReportNoise(GetFootstepNoiseRadius());
	}
}

void AARPlayerCharacter::OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PrevMovementMode, PreviousCustomMode);
	// The traversal component flies the capsule for the length of a move, and sets its own flag before it changes the mode.
	if (UsesGaspLocomotion())
	{
		SyncTraversalState();
	}
	if (GetCharacterMovement()->MovementMode == MOVE_Falling)
	{
		FallStartZ = GetActorLocation().Z;
		// A slide keeps the body on the floor: off an edge it would lie in the air.
		if (bSlideStance)
		{
			EndSlideStance();
		}
		else if (IsSliding())
		{
			GetMesh()->GetAnimInstance()->Montage_Stop(CrouchAnimCutBlendSeconds, SlideMontage);
		}
	}
}

void AARPlayerCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	const float FallHeight = FallStartZ - GetActorLocation().Z;
	ReportNoise(ARNoise::LandingRadius(FallHeight, LandingMinNoiseHeight, LandingMaxNoiseHeight, LandingMinNoiseRadius, LandingMaxNoiseRadius));
	if (HardLandingMontage && FallHeight >= HardLandingMinHeight)
	{
		PlayAnimMontage(HardLandingMontage);
	}
}

bool AARPlayerCharacter::IsBodyBusy() const
{
	const UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	return AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag())
		|| ThrowComponent->IsAiming()
		|| IsSliding()
		|| (HardLandingMontage && Anim && Anim->Montage_IsPlaying(HardLandingMontage));
}

bool AARPlayerCharacter::IsSliding() const
{
	// Active, not playing: the blend out already belongs to the crouch or the run that follows.
	const UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	return bSlideGliding || (SlideMontage && Anim && Anim->Montage_IsActive(SlideMontage));
}

void AARPlayerCharacter::BeginSlideStance()
{
	bSlideStance = true;
	bSlideGliding = true;
	CastChecked<UARCharacterMovementComponent>(GetCharacterMovement())->SetSlideDeceleration(SlideDeceleration);
	RefreshSlideStance();
}

void AARPlayerCharacter::BeginSlideGetUp()
{
	bSlideGliding = false;
	SlideGetUpEndTime = GetWorld()->GetTimeSeconds() + SlideGetUpSeconds;
	CastChecked<UARCharacterMovementComponent>(GetCharacterMovement())->SetSlideDeceleration(SlideStopDeceleration);
	if (bSprintHeld)
	{
		// Now, not on the next movement update, so a held direction runs on at the sprint speed from this frame. A low ceiling keeps the crouch.
		UnCrouch();
		GetCharacterMovement()->UnCrouch(false);
	}
	RefreshSlideStance();
}

void AARPlayerCharacter::EndSlideStance()
{
	bSlideStance = false;
	bSlideGliding = false;
	CastChecked<UARCharacterMovementComponent>(GetCharacterMovement())->SetSlideDeceleration(0.f);
	SetStanceMode(bIsCrouched ? StanceTags::Crouching : StanceTags::Standing);
}

void AARPlayerCharacter::UpdateSlideStance()
{
	if (bSlideGliding)
	{
		if (GetVelocity().SizeSquared2D() <= FMath::Square(SlideGetUpSpeed))
		{
			BeginSlideGetUp();
		}
	}
	else if (bSlideStance && GetWorld()->GetTimeSeconds() >= SlideGetUpEndTime)
	{
		EndSlideStance();
	}
}

void AARPlayerCharacter::RefreshSlideStance()
{
	const FGameplayTag& GetUpStance = bIsCrouched ? TAG_Stance_SlidingToCrouch.GetTag() : TAG_Stance_SlidingToStand.GetTag();
	SetStanceMode(bSlideGliding ? TAG_Stance_Sliding.GetTag() : GetUpStance);
}

void AARPlayerCharacter::OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnStartCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	// The base class has just set the crouching stance.
	if (bSlideStance)
	{
		RefreshSlideStance();
	}
	OffsetCameraForCrouch(-ScaledHalfHeightAdjust);
	StopCrouchAnimations();
	PlayCrouchTransition(true);
}

void AARPlayerCharacter::OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnEndCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	// The base class has just set the standing stance.
	if (bSlideStance)
	{
		RefreshSlideStance();
	}
	// A held sprint counts again from here.
	UpdateGroundSpeed();
	OffsetCameraForCrouch(ScaledHalfHeightAdjust);
	StopCrouchAnimations();
	PlayCrouchTransition(false);
}

void AARPlayerCharacter::OffsetCameraForCrouch(float CapsuleDeltaZ)
{
	if (CrouchCameraBlendSeconds <= 0.f)
	{
		return;
	}
	CrouchCameraOffsetZ -= CapsuleDeltaZ;
	CrouchCameraSpeed = FMath::Abs(CrouchCameraOffsetZ) / CrouchCameraBlendSeconds;
	FVector Location = CameraBoom->GetRelativeLocation();
	Location.Z = CameraBoomBaseZ + CrouchCameraOffsetZ;
	CameraBoom->SetRelativeLocation(Location);
	if (!GetWorldTimerManager().TimerExists(CrouchCameraTimer))
	{
		CrouchCameraTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AARPlayerCharacter::UpdateCrouchCamera);
	}
}

void AARPlayerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateSlideStance();
	UpdateFacing();
	UpdateAimCamera(DeltaSeconds);
	UpdateCameraHiddenBodies();
}

void AARPlayerCharacter::UpdateFacing()
{
	// A parkour move turns orienting off and restores it itself.
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()))
	{
		return;
	}
	// Set from the state every tick: lock-on and aiming overlap, so saved-and-restored flags would go stale.
	const bool bFaceCamera = LockOn->IsLockedOn() || ThrowComponent->IsAiming();
	if (UsesGaspLocomotion())
	{
		// The rotation mode sets the movement flags and tells the anim instance to strafe.
		SetRotationMode(bFaceCamera ? RotationTags::Strafe : RotationTags::OrientToMovement);
		return;
	}
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = !bFaceCamera;
	Movement->bUseControllerDesiredRotation = bFaceCamera;
}

void AARPlayerCharacter::UpdateAimCamera(float DeltaSeconds)
{
	const bool bAiming = ThrowComponent->IsAiming();
	CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, bAiming ? AimArmLength : FollowArmLength,
		DeltaSeconds, AimCameraInterpSpeed);
	CameraBoom->SocketOffset = FMath::VInterpTo(CameraBoom->SocketOffset, bAiming ? AimSocketOffset : FollowSocketOffset,
		DeltaSeconds, AimCameraInterpSpeed);
}

void AARPlayerCharacter::UpdateCameraHiddenBodies()
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !PC->PlayerCameraManager)
	{
		return;
	}
	const FVector Camera = PC->PlayerCameraManager->GetCameraLocation();
	auto DistanceToBody = [&Camera](const ACharacter* Character)
	{
		const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
		const FVector Axis = Capsule->GetUpVector() * (Capsule->GetScaledCapsuleHalfHeight() - Capsule->GetScaledCapsuleRadius());
		const FVector Center = Capsule->GetComponentLocation();
		return FMath::PointDistToSegment(Camera, Center - Axis, Center + Axis);
	};

	const bool bHideSelf = ARCamera::ShouldHideBody(DistanceToBody(this), bSelfHiddenForCamera);
	if (bHideSelf != bSelfHiddenForCamera)
	{
		bSelfHiddenForCamera = bHideSelf;
		GetMesh()->SetVisibility(!bHideSelf, true);
	}

	TArray<FOverlapResult> Overlaps;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARCameraBodies), false, this);
	GetWorld()->OverlapMultiByObjectType(Overlaps, Camera, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeSphere(ARCamera::ShowBodyAboveCm), Params);
	TArray<TWeakObjectPtr<ACharacter>> StillHidden;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		ACharacter* Other = Cast<ACharacter>(Overlap.GetActor());
		if (!Other || Other == this || StillHidden.Contains(Other))
		{
			continue;
		}
		const bool bWasHidden = CameraHiddenBodies.Contains(Other);
		if (ARCamera::ShouldHideBody(DistanceToBody(Other), bWasHidden))
		{
			StillHidden.Add(Other);
			if (!bWasHidden)
			{
				Other->GetMesh()->SetVisibility(false, true);
			}
		}
	}
	for (const TWeakObjectPtr<ACharacter>& Body : CameraHiddenBodies)
	{
		if (Body.IsValid() && !StillHidden.Contains(Body))
		{
			Body->GetMesh()->SetVisibility(true, true);
		}
	}
	CameraHiddenBodies = MoveTemp(StillHidden);
}

void AARPlayerCharacter::UpdateCrouchCamera()
{
	CrouchCameraOffsetZ = FMath::FInterpConstantTo(CrouchCameraOffsetZ, 0.f, GetWorld()->GetDeltaSeconds(), CrouchCameraSpeed);
	FVector Location = CameraBoom->GetRelativeLocation();
	Location.Z = CameraBoomBaseZ + CrouchCameraOffsetZ;
	CameraBoom->SetRelativeLocation(Location);
	if (!FMath::IsNearlyZero(CrouchCameraOffsetZ))
	{
		CrouchCameraTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AARPlayerCharacter::UpdateCrouchCamera);
	}
}

void AARPlayerCharacter::PlayCrouchTransition(bool bEnter)
{
	UAnimMontage* Montage = bEnter ? CrouchEnterMontage : CrouchExitMontage;
	if (Montage && !bSuppressCrouchTransition && ARMovement::ShouldPlayCrouchTransition(GetVelocity().Size2D(), IsBodyBusy()))
	{
		PlayAnimMontage(Montage);
	}
}

void AARPlayerCharacter::StopCrouchAnimations()
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (!Anim)
	{
		return;
	}
	auto Stop = [&](UAnimMontage* Montage)
	{
		if (Montage && Anim->Montage_IsPlaying(Montage))
		{
			Anim->Montage_Stop(CrouchAnimCutBlendSeconds, Montage);
		}
	};
	Stop(CrouchEnterMontage);
	Stop(CrouchExitMontage);
	for (UAnimMontage* Montage : CrouchIdleBreakMontages)
	{
		Stop(Montage);
	}
}

void AARPlayerCharacter::CrouchIdleTick()
{
	const double Now = GetWorld()->GetTimeSeconds();
	const UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	// Any montage (a transition, a break or an action) counts as not idle, so the wait starts after it.
	const bool bStill = bIsCrouched && Anim && !Anim->IsAnyMontagePlaying() && !IsMoveInputHeld() && !IsBodyBusy()
		&& GetVelocity().Size2D() < ARMovement::CrouchStillMaxSpeed;
	if (!bStill)
	{
		CrouchStillSince = Now;
		return;
	}
	if (Now - CrouchStillSince < NextIdleBreakDelay)
	{
		return;
	}
	const int32 Index = ARMovement::PickIdleBreak(CrouchIdleBreakMontages.Num(), LastIdleBreak, FMath::Rand());
	if (CrouchIdleBreakMontages.IsValidIndex(Index) && CrouchIdleBreakMontages[Index])
	{
		PlayAnimMontage(CrouchIdleBreakMontages[Index]);
		LastIdleBreak = Index;
	}
	CrouchStillSince = Now;
	NextIdleBreakDelay = ARMovement::IdleBreakDelay(CrouchIdleBreakMinSeconds, CrouchIdleBreakMaxSeconds, FMath::FRand());
}

void AARPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (UARCharacterMovementComponent* Movement = Cast<UARCharacterMovementComponent>(GetCharacterMovement()); Movement && Movement->UsesGaspLocomotion())
	{
		// While the body gets up from a slide it moves by input again, at the speeds of the stance it gets up into.
		Movement->CopyMovementSettings(StanceTags::Crouching, TAG_Stance_SlidingToCrouch);
		Movement->CopyMovementSettings(StanceTags::Standing, TAG_Stance_SlidingToStand);
	}

	if (MotionWarpingComponent)
	{
		MotionWarpingComponent->OnPreUpdate.AddDynamic(this, &AARPlayerCharacter::AddPendingReachWarp);
	}
	CameraBoomBaseZ = CameraBoom->GetRelativeLocation().Z;
	FollowArmLength = CameraBoom->TargetArmLength;
	FollowSocketOffset = CameraBoom->SocketOffset;
	// The shadow stays when the camera hides the body against a wall, so the player still sees where the character is.
	TArray<USceneComponent*> BodyParts;
	GetMesh()->GetChildrenComponents(true, BodyParts);
	BodyParts.Add(GetMesh());
	for (USceneComponent* Part : BodyParts)
	{
		if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Part))
		{
			Primitive->SetCastHiddenShadow(true);
		}
	}
	if (CrouchIdleBreakMontages.Num() > 0)
	{
		NextIdleBreakDelay = ARMovement::IdleBreakDelay(CrouchIdleBreakMinSeconds, CrouchIdleBreakMaxSeconds, FMath::FRand());
		GetWorldTimerManager().SetTimer(CrouchIdleTimer, this, &AARPlayerCharacter::CrouchIdleTick, 0.25f, true);
	}

	// Overrides a speed set on the Blueprint's movement component (the GASP pawn takes its gait settings instead).
	UpdateGroundSpeed();
	GetWorldTimerManager().SetTimer(FootstepTimer, this, &AARPlayerCharacter::FootstepTick, FootstepIntervalSeconds, true);

	if (ThrowAbilityClass)
	{
		AbilitySystemComponent->GiveStartupAbility(ThrowAbilityClass);
	}

	if (ParkourIKAnimClass)
	{
		GetMesh()->SetOverridePostProcessAnimBP(ParkourIKAnimClass);
	}

	for (const FName Bone : HiddenBones)
	{
		GetMesh()->HideBoneByName(Bone, PBO_None);
	}

	AbilitySystemComponent->RegisterGameplayTagEvent(TAG_State_Parkouring.GetTag(), EGameplayTagEventType::NewOrRemoved).AddUObject(this, &AARPlayerCharacter::OnActionTagChanged);
	AbilitySystemComponent->RegisterGameplayTagEvent(TAG_State_Attacking.GetTag(), EGameplayTagEventType::NewOrRemoved).AddUObject(this, &AARPlayerCharacter::OnActionTagChanged);

	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC)
	{
		return;
	}

	// shortcut: the pawn creates its HUD; move this to the player controller if a respawn keeps the controller.
	if (HealthBarWidgetClass && PC->IsLocalController())
	{
		if (UARHealthBarWidget* HealthBar = CreateWidget<UARHealthBarWidget>(PC, HealthBarWidgetClass))
		{
			HealthBar->BindToCharacter(this);
			HealthBar->AddToViewport();
		}
	}
	if (PC->IsLocalController())
	{
		if (UAREnergyBarWidget* EnergyBar = CreateWidget<UAREnergyBarWidget>(PC, UAREnergyBarWidget::StaticClass()))
		{
			EnergyBar->BindToCharacter(this);
			EnergyBar->AddToViewport();
		}
	}

	if (ULocalPlayer* LocalPlayer = PC->GetLocalPlayer())
	{
		if (auto* Subsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			if (DefaultMappingContext)
			{
				Subsystem->AddMappingContext(DefaultMappingContext, 0);
			}
		}
	}
}

void AARPlayerCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearAllTimersForObject(this);
	if (MotionWarpingComponent)
	{
		MotionWarpingComponent->OnPreUpdate.RemoveDynamic(this, &AARPlayerCharacter::AddPendingReachWarp);
	}
	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->RegisterGameplayTagEvent(TAG_State_Parkouring.GetTag(), EGameplayTagEventType::NewOrRemoved).RemoveAll(this);
		AbilitySystemComponent->RegisterGameplayTagEvent(TAG_State_Attacking.GetTag(), EGameplayTagEventType::NewOrRemoved).RemoveAll(this);
	}
	// Other characters hidden for the camera would otherwise stay invisible.
	for (const TWeakObjectPtr<ACharacter>& Body : CameraHiddenBodies)
	{
		if (Body.IsValid())
		{
			Body->GetMesh()->SetVisibility(true, true);
		}
	}
	CameraHiddenBodies.Reset();
	Super::EndPlay(EndPlayReason);
}

void AARPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (auto* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		if (MoveAction)
		{
			EIC->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AARPlayerCharacter::Move);
		}
		if (LookAction)
		{
			EIC->BindAction(LookAction, ETriggerEvent::Triggered, this, &AARPlayerCharacter::Look);
		}
		if (AttackAction)
		{
			EIC->BindAction(AttackAction, ETriggerEvent::Started, this, &AARPlayerCharacter::OnAttackInput);
		}
		if (LockOnAction)
		{
			EIC->BindAction(LockOnAction, ETriggerEvent::Started, this, &AARPlayerCharacter::OnLockOnInput);
		}
		if (AimAction)
		{
			EIC->BindAction(AimAction, ETriggerEvent::Started, this, &AARPlayerCharacter::OnAimStarted);
			EIC->BindAction(AimAction, ETriggerEvent::Completed, this, &AARPlayerCharacter::OnAimReleased);
			// A cancelled press (e.g. focus lost) stops aiming without a throw.
			EIC->BindAction(AimAction, ETriggerEvent::Canceled, this, &AARPlayerCharacter::OnAimCanceled);
		}
		if (CrouchAction)
		{
			EIC->BindAction(CrouchAction, ETriggerEvent::Started, this, &AARPlayerCharacter::ARCrouch);
		}
		if (WalkAction)
		{
			EIC->BindAction(WalkAction, ETriggerEvent::Started, this, &AARPlayerCharacter::SetWalking, true);
			EIC->BindAction(WalkAction, ETriggerEvent::Completed, this, &AARPlayerCharacter::SetWalking, false);
		}
		if (SprintAction)
		{
			EIC->BindAction(SprintAction, ETriggerEvent::Started, this, &AARPlayerCharacter::OnSprintStarted);
			EIC->BindAction(SprintAction, ETriggerEvent::Completed, this, &AARPlayerCharacter::OnSprintCompleted);
		}
		if (JumpAction)
		{
			EIC->BindAction(JumpAction, ETriggerEvent::Started, this, &AARPlayerCharacter::OnJumpInput);
			EIC->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
		}
	}
}

void AARPlayerCharacter::ARMoveInput(float X, float Y)
{
	LastMoveInput = FVector2D(X, Y);
	LastMoveInputTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (LastMoveInput.SizeSquared() > 0.04)
	{
		StopCrouchAnimations();
	}
}

bool AARPlayerCharacter::IsMoveInputHeld() const
{
	return GetWorld() && LastMoveInput.SizeSquared() > 0.04 && GetWorld()->GetTimeSeconds() - LastMoveInputTime < 0.15;
}

void AARPlayerCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D Input = Value.Get<FVector2D>();
	ARMove(Input.X, Input.Y);
}

void AARPlayerCharacter::ARMove(float X, float Y)
{
	ARMoveInput(X, Y);
	// Lock-on, attacks and aiming start and stop without an input of their own here: re-check the sprint while moving.
	UpdateGroundSpeed();

	// Attack, parkour and hard-landing clips animate the whole body, so moving during them looks like sliding.
	// GASP's traversal montages need the input: it is what lets them blend out early (their MontageBlendOut notify).
	const bool bParkourTakesInput = UsesGaspLocomotion();
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		|| (!bParkourTakesInput && AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()))
		|| IsSliding()
		|| (HardLandingMontage && GetMesh()->GetAnimInstance() && GetMesh()->GetAnimInstance()->Montage_IsPlaying(HardLandingMontage)))
	{
		return;
	}

	const FRotator YawRotation(0.f, GetControlRotation().Yaw, 0.f);

	AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X), Y);
	AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y), X);
}

void AARPlayerCharacter::OnActionTagChanged(const FGameplayTag /*Tag*/, int32 /*Count*/)
{
	const bool bHide = AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag())
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag());
	for (const FName Bone : ActionHiddenBones)
	{
		if (bHide)
		{
			GetMesh()->HideBoneByName(Bone, PBO_None);
		}
		else
		{
			GetMesh()->UnHideBoneByName(Bone);
		}
	}
}

void AARPlayerCharacter::Look(const FInputActionValue& Value)
{
	// The controller follows the target while locked.
	if (LockOn->IsLockedOn())
	{
		return;
	}

	const FVector2D Input = Value.Get<FVector2D>();

	AddControllerYawInput(Input.X);
	AddControllerPitchInput(Input.Y);
}

void AARPlayerCharacter::ARCrouch()
{
	if (IsSliding())
	{
		return;
	}
	if (bIsCrouched)
	{
		UnCrouch();
		return;
	}
	// The attack and parkour montages animate the whole body from a standing pose.
	if (!AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		&& !AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()))
	{
		// A jump pressed just before must not start a standing parkour move from the crouch.
		ClearParkourBuffer();
		const bool bSlide = ARMovement::CanStartSlide(IsSprinting(), GetCharacterMovement()->IsMovingOnGround(), GetVelocity().Size2D(), SlideMinSpeed);
		Crouch();
		if (bSlide && UsesGaspLocomotion())
		{
			BeginSlideStance();
		}
		else if (bSlide && SlideMontage && PlayAnimMontage(SlideMontage) > 0.f)
		{
			// The clip ends in a crouch; a sprint still held then gets up and runs on.
			FOnMontageBlendingOutStarted OnBlendOut = FOnMontageBlendingOutStarted::CreateWeakLambda(this, [this](UAnimMontage*, bool)
			{
				if (bSprintHeld)
				{
					UnCrouch();
				}
			});
			GetMesh()->GetAnimInstance()->Montage_SetBlendingOutDelegate(OnBlendOut, SlideMontage);
		}
	}
}

void AARPlayerCharacter::OnAttackInput()
{
	if (IsSliding())
	{
		return;
	}
	// The attack clip is a standing swing: stand up for it. shortcut: the swing starts while the capsule grows; add a crouched attack clip if it looks wrong.
	if (bIsCrouched)
	{
		TGuardValue<bool> NoStandUpClip(bSuppressCrouchTransition, true);
		UnCrouch();
	}
	AbilitySystemComponent->AbilityInputTagPressed(TAG_InputTag_Attack.GetTag());
}

void AARPlayerCharacter::OnLockOnInput()
{
	LockOn->Toggle();
}

void AARPlayerCharacter::OnAimStarted()
{
	const UARGA_Throw* Ability = ThrowAbilityClass ? ThrowAbilityClass.GetDefaultObject() : nullptr;
	if (Ability && AttributeSet->GetEnergy() >= Ability->GetEnergyCost()
		&& !AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		&& !AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag())
		&& ThrowComponent->GrabNearest())
	{
		StopCrouchAnimations();
		ThrowComponent->StartAim();
	}
}

void AARPlayerCharacter::OnAimReleased()
{
	if (!ThrowComponent->IsAiming())
	{
		return;
	}
	const FVector Target = ThrowComponent->GetAimTarget();
	ThrowComponent->StopAim();
	ARThrowAt(Target.X, Target.Y, Target.Z);
}

void AARPlayerCharacter::OnAimCanceled()
{
	ThrowComponent->StopAim();
	ThrowComponent->DropHeld();
}

void AARPlayerCharacter::OnDeath()
{
	OnAimCanceled();
}

void AARPlayerCharacter::ARThrowAt(float X, float Y, float Z)
{
	const FVector Target(X, Y, Z);
	ThrowComponent->GrabNearest();
	ThrowComponent->SetPendingTarget(Target);
	if (!AbilitySystemComponent->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_Throw.GetTag())))
	{
		ThrowComponent->DropHeld();
	}
	else
	{
		// The body orients to movement; a throw faces where it goes.
		const FVector Flat = FVector(Target.X, Target.Y, GetActorLocation().Z) - GetActorLocation();
		if (!Flat.IsNearlyZero())
		{
			SetActorRotation(Flat.Rotation());
		}
	}
}

void AARPlayerCharacter::OnJumpInput()
{
	// An attack or a slide animates the whole body; a jump would cut it.
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag()) || IsSliding())
	{
		return;
	}
	// The press waits for the move's end and goes to the next obstacle (ParkourBufferTick); a GASP move may become a jump off its top.
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()))
	{
		bJumpPressedDuringParkour = true;
		ParkourJumpPressTime = GetWorld()->GetTimeSeconds();
		bJumpPressedOnTop = GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight() >= TraversalLedgeZ - 5.0;
		ParkourBufferEnd = ParkourJumpPressTime + ParkourBufferSeconds;
		StartParkourBuffer();
		return;
	}

	// Crouched: stand up now, not on the next movement update, so the parkour probe below sees the standing capsule.
	// A low ceiling keeps the crouch. Without an obstacle, standing up is all the press does.
	const bool bWasCrouched = bIsCrouched;
	if (bWasCrouched)
	{
		TGuardValue<bool> NoStandUpClip(bSuppressCrouchTransition, true);
		UnCrouch();
		GetCharacterMovement()->UnCrouch(false);
		ClearParkourBuffer();
		if (bIsCrouched)
		{
			return;
		}
	}

	if (TryParkour())
	{
		// Parkour turns the body itself, so the lock-on steps aside (the component also lets go when it sees the parkour tag).
		LockOn->Release();
		ClearParkourBuffer();
		return;
	}
	if (bWasCrouched)
	{
		PlayCrouchTransition(false);
		return;
	}

	// A running character that pressed early keeps running: the press waits until it is at the distance the clip needs.
	if (ParkourBufferSeconds > 0.f && ShouldBufferParkour())
	{
		ParkourBufferEnd = GetWorld()->GetTimeSeconds() + ParkourBufferSeconds;
		StartParkourBuffer();
		return;
	}
	Jump();
}

bool AARPlayerCharacter::TryParkour()
{
	if (UsesGaspLocomotion())
	{
		// GASP's own traversal as it is (Docs/features/parkour/decisions.md, ADR-16): the parkour ability is not used on this pawn.
		const FTraversalResult Result = TryTraversalAction();
		return !Result.bTraversalCheckFailed && !Result.bMontageSelectionFailed;
	}
	return AbilitySystemComponent->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_Parkour.GetTag()));
}

void AARPlayerCharacter::SyncTraversalState()
{
	const bool bTraversing = IsDoingTraversal();
	if (bTraversing == bTraversalTagged)
	{
		return;
	}
	// The traversal component performs a move from its server call and again from its multicast, replaying the montage in the frame it
	// starts it: the interrupted first play is not the move's end.
	if (!bTraversing && GFrameCounter == TraversalStartFrame)
	{
		return;
	}
	bTraversalTagged = bTraversing;
	if (bTraversing)
	{
		TraversalStartFrame = GFrameCounter;
		TraversalStartZ = GetActorLocation().Z;
		const FMotionWarpingTarget* FrontLedge = MotionWarpingComponent->FindWarpTarget(FrontLedgeName);
		TraversalLedgeZ = FrontLedge ? FrontLedge->GetLocation().Z : TNumericLimits<double>::Max();
		AbilitySystemComponent->AddLooseGameplayTag(TAG_State_Parkouring.GetTag());
		if (UAnimMontage* Montage = GetCurrentMontage())
		{
			const FTraversalClip& Clip = GetTraversalClip(Montage);
			// Before the offset below: it moves the warp target away from the ledge.
			BeginTraversalIK(Montage, Clip);
			WarpReachOntoLedge(Montage, Clip);
			WarpRiseOntoLedge(Montage, Clip);
			OffsetWarpTargetsForMissingBones(*this, *MotionWarpingComponent, *Montage);
		}
		return;
	}
	ParkourIK->End();
	AbilitySystemComponent->RemoveLooseGameplayTag(TAG_State_Parkouring.GetTag());
	ReportParkourNoise(GetActorLocation().Z > TraversalStartZ + TraversalMantleMinRiseCm);
}

const AARPlayerCharacter::FTraversalClip& AARPlayerCharacter::GetTraversalClip(UAnimMontage* Montage)
{
	if (const FTraversalClip* Found = TraversalClips.Find(Montage))
	{
		return *Found;
	}
	return TraversalClips.Add(Montage, ReadTraversalClip(*this, *Montage));
}

void AARPlayerCharacter::WarpRiseOntoLedge(UAnimMontage* Montage, const FTraversalClip& Clip)
{
	const FMotionWarpingTarget* FrontLedge = MotionWarpingComponent->FindWarpTarget(FrontLedgeName);
	if (!FrontLedge || Clip.RiseEnd <= Clip.WarpEnd)
	{
		return;
	}
	const double RootAtWarpEnd = FrontLedge->GetLocation().Z - Clip.LedgeAboveRootAtWarpEnd;
	const double Floor = GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (RootAtWarpEnd > Floor - FloorBlockedMinCm)
	{
		return;
	}
	// The attach bone stays on the ledge point all through these clips, so the same target is right at the end of the rise too.
	URootMotionModifier_SkewWarp::AddRootMotionModifierSkewWarp(MotionWarpingComponent, Montage, Clip.WarpEnd, Clip.RiseEnd, FrontLedgeName,
		EWarpPointAnimProvider::Bone, FTransform::Identity, Clip.WarpBone, true, false, false);
}

void AARPlayerCharacter::WarpReachOntoLedge(UAnimMontage* Montage, const FTraversalClip& Clip)
{
	PendingReachMontage = nullptr;
	const FMotionWarpingTarget* FrontLedge = MotionWarpingComponent->FindWarpTarget(FrontLedgeName);
	const UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (!FrontLedge || !Anim || Clip.LedgeAboveRoot.IsEmpty())
	{
		return;
	}
	const float Now = Anim->Montage_GetPosition(Montage);
	const int32 Frame = FMath::Clamp(FMath::RoundToInt32(Now / ClipSampleSeconds), 0, Clip.LedgeAboveRoot.Num() - 1);
	const double Floor = GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const double Higher = FrontLedge->GetLocation().Z - Floor - Clip.LedgeAboveRoot[Frame];
	if (Clip.ReachTime <= Now || Higher < ReachHigherMinCm)
	{
		return;
	}
	PendingReachMontage = Montage;
	PendingReachEnd = Clip.ReachTime;
	PendingReachBone = Clip.WarpBone;
}

void AARPlayerCharacter::AddPendingReachWarp(UMotionWarpingComponent* Warping)
{
	UAnimMontage* Montage = PendingReachMontage.Get();
	if (!Montage)
	{
		return;
	}
	const UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	const float Now = Anim ? Anim->Montage_GetPosition(Montage) : PendingReachEnd;
	if (!Anim || !Anim->Montage_IsPlaying(Montage) || Now >= PendingReachEnd)
	{
		PendingReachMontage = nullptr;
		return;
	}
	const bool bLedgeWarp = Warping->GetModifiers().ContainsByPredicate([Montage](const URootMotionModifier* Modifier)
	{
		const URootMotionModifier_Warp* Warp = Cast<URootMotionModifier_Warp>(Modifier);
		return Warp && Warp->Animation == Montage && Warp->WarpTargetName == FrontLedgeName;
	});
	if (!bLedgeWarp)
	{
		return;
	}
	PendingReachMontage = nullptr;
	// The attach bone stays on the ledge point all through these clips: reaching the target by the hand's contact puts the body where the clip has it then.
	URootMotionModifier_SkewWarp::AddRootMotionModifierSkewWarp(Warping, Montage, Now, PendingReachEnd, FrontLedgeName,
		EWarpPointAnimProvider::Bone, FTransform::Identity, PendingReachBone, true, false, false);
}

void AARPlayerCharacter::BeginTraversalIK(UAnimMontage* Montage, const FTraversalClip& Clip)
{
	const FMotionWarpingTarget* FrontLedge = MotionWarpingComponent->FindWarpTarget(FrontLedgeName);
	if (!FrontLedge)
	{
		return;
	}
	// The traversal component keeps the obstacle it found to itself: it is traced again, just inside the front edge.
	const FTransform LedgeTarget = FrontLedge->GetTargetTrasform();
	const FVector Inward = LedgeTarget.GetUnitAxis(EAxis::X);
	const FVector OnTop = LedgeTarget.GetLocation() + Inward * 5.f;
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(TraversalLedge), false, this);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, OnTop + FVector(0.f, 0.f, 30.f), OnTop - FVector(0.f, 0.f, 30.f), ECC_Visibility, Params))
	{
		return;
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (Clip.HandEnd[Side] - Clip.HandStart[Side] >= HandContactMinSeconds)
		{
			ParkourIK->SetHand(Side, LedgeTarget.TransformPosition(Clip.HandOffset[Side]), Clip.HandStart[Side], Clip.HandEnd[Side]);
		}
	}
	ParkourIK->SetLedge(Hit.GetComponent(), Inward);
	// GASP's clips step on the wall themselves; pulling the feet to it pushed the thighs in (Docs/features/parkour/decisions.md, ADR-22).
	ParkourIK->SetPullFeetToWall(false);
	ParkourIK->Begin(Montage, HandContactRampSeconds);
}

bool AARPlayerCharacter::ShouldBufferParkour() const
{
	if (UsesGaspLocomotion())
	{
		return false;
	}
	for (const FGameplayAbilitySpec& Spec : AbilitySystemComponent->GetActivatableAbilities())
	{
		if (const UARGA_Parkour* Parkour = Cast<UARGA_Parkour>(Spec.GetPrimaryInstance()))
		{
			return Parkour->ShouldBufferJump(ParkourBufferSeconds);
		}
	}
	return false;
}

void AARPlayerCharacter::StartParkourBuffer()
{
	GetWorldTimerManager().SetTimer(ParkourBufferTimer, this, &AARPlayerCharacter::ParkourBufferTick, 1.f / 120.f, true);
}

void AARPlayerCharacter::ParkourBufferTick()
{
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bParkouring = AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag());
	// A press made while still climbing was meant for the move that is running, not for a jump off its top, unless it came just before the exit.
	const bool bJumpWanted = UsesGaspLocomotion() && bJumpPressedDuringParkour
		&& (bJumpPressedOnTop || Now - ParkourJumpPressTime <= JumpAfterParkourSeconds);
	if (bParkouring && bJumpWanted && LeaveTraversalEarly())
	{
		ParkourJumpPressTime = Now;
		return;
	}
	const ARParkour::EBufferedJump Step = ARParkour::BufferedJumpStep(bParkouring, bJumpPressedDuringParkour, Now, ParkourBufferEnd);
	if (Step == ARParkour::EBufferedJump::Extend)
	{
		ParkourBufferEnd = Now + ParkourBufferSeconds;
		return;
	}
	// Done when the time is up, something else took over, the parkour started, or there is nothing left to wait for (the wall
	// is gone or the character stopped: a standing character is walked up to the wall by the ability itself).
	if (Step == ARParkour::EBufferedJump::Drop
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		|| TryParkour())
	{
		ClearParkourBuffer();
	}
	else if (!ShouldBufferParkour())
	{
		ClearParkourBuffer();
		if (bJumpWanted)
		{
			Jump();
		}
	}
}

bool AARPlayerCharacter::LeaveTraversalEarly()
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	UAnimMontage* Montage = GetCurrentMontage();
	if (!IsDoingTraversal() || !Anim || !Montage || !InBlendOutWindow(*Montage, Anim->Montage_GetPosition(Montage)))
	{
		return false;
	}
	// An interrupted montage is what makes the traversal component hand the character back.
	Anim->Montage_StopWithBlendSettings(FMontageBlendSettings(0.2f), Montage);
	return true;
}

void AARPlayerCharacter::ClearParkourBuffer()
{
	GetWorldTimerManager().ClearTimer(ParkourBufferTimer);
	bJumpPressedDuringParkour = false;
}

void AARPlayerCharacter::ARCancelAbilities()
{
	AbilitySystemComponent->CancelAllAbilities();
}

void AARPlayerCharacter::ARJump()
{
	OnJumpInput();
}

void AARPlayerCharacter::ARLock()
{
	OnLockOnInput();
}

void AARPlayerCharacter::ARAttack()
{
	OnAttackInput();
}
