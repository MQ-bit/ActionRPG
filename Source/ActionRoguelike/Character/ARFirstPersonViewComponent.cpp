// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARFirstPersonViewComponent.h"

#include "AbilitySystemComponent.h"
#include "Algo/AnyOf.h"
#include "Animation/AnimInstance.h"
#include "Camera/CameraTypes.h"
#include "Character/ARCharacterMovementComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GAS/ARGameplayTags.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

static TAutoConsoleVariable<bool> CVarFirstPerson(TEXT("ar.FirstPerson"), false, TEXT("1: the player looks from the character's eyes, 0: from behind. The view key changes it."));
static TAutoConsoleVariable<float> CVarFieldOfView(TEXT("ar.FirstPerson.FieldOfView"), 0.f, TEXT("Horizontal field of view in first person (degrees); 0: the character's own."));
static TAutoConsoleVariable<float> CVarHeadBob(TEXT("ar.FirstPerson.HeadBob"), 0.f, TEXT("How much of the head's bobbing the first-person view shows, 0 to 1."));
static TAutoConsoleVariable<float> CVarMotion(TEXT("ar.FirstPerson.Motion"), 1.f, TEXT("How lively the first-person view is, 0 to 1: it tilts and nods with the body, the hands come into view on the run, fast sights blur. 0: a level, calm view."));

namespace
{
	const FName HeadBone(TEXT("head"));
	/** Hidden with the head: its stump would stick into the view when the head bends back. */
	const FName NeckBone(TEXT("neck_01"));
	const FName ChestBone(TEXT("spine_05"));
	/** From this near (cm) the head would fill the view. */
	constexpr double HideHeadBelowCm = 60.0;
	/** Reaches past the corners of the near plane at any allowed field of view. */
	constexpr float EyeRadius = 7.f;

	/** Length of the motion blur, as a share of an exposure: the engine's default, and that of a full sprint. */
	constexpr float EngineBlur = 0.5f;
	constexpr float SprintBlur = 0.9f;
	constexpr double SprintSpeed = 720.0;

	double GetMotion()
	{
		return FMath::Clamp(CVarMotion.GetValueOnGameThread(), 0.f, 1.f);
	}

	struct FLimb
	{
		FName From;
		FName To;
		double Radius;
	};
	const FLimb Limbs[] = {
		{TEXT("clavicle_l"), TEXT("upperarm_l"), 5.0}, {TEXT("clavicle_r"), TEXT("upperarm_r"), 5.0},
		{TEXT("upperarm_l"), TEXT("lowerarm_l"), 5.5}, {TEXT("upperarm_r"), TEXT("lowerarm_r"), 5.5},
		{TEXT("lowerarm_l"), TEXT("hand_l"), 4.5}, {TEXT("lowerarm_r"), TEXT("hand_r"), 4.5},
	};
}

bool UARFirstPersonViewComponent::IsFirstPerson() const
{
	return CVarFirstPerson.GetValueOnGameThread() && !GetCharacter().IsDead();
}

void UARFirstPersonViewComponent::Toggle()
{
	CVarFirstPerson->Set(!CVarFirstPerson.GetValueOnGameThread(), ECVF_SetByConsole);
}

void UARFirstPersonViewComponent::Apply(FMinimalViewInfo& View, float DeltaTime)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ARFirstPersonView);
	const float Target = IsFirstPerson() ? 1.f : 0.f;
	Blend = SwitchSeconds > 0.f ? FMath::FInterpConstantTo(Blend, Target, DeltaTime, 1.f / SwitchSeconds) : Target;
	if (Blend <= 0.f)
	{
		SteadyHead = {};
		RoomToWall = {};
		Tilt = {};
		Nod = {};
		SetHeadHidden(false);
		SetBodyHidden(false);
		return;
	}

	const AARPlayerCharacter& Character = GetCharacter();
	const UARCharacterMovementComponent* Movement = CastChecked<UARCharacterMovementComponent>(Character.GetCharacterMovement());
	// The eyes only duck in a roll: with the head they would go to the floor and back under the body.
	const UAbilitySystemComponent* AbilitySystem = Character.GetAbilitySystemComponent();
	const bool bInMove = AbilitySystem->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()) && !Character.IsRolling();
	const bool bOnFoot = Movement->IsMovingOnGround() && !bInMove && Movement->GetSlidePhase() == EARSlidePhase::None;
	ARFirstPerson::ERide Ride = bOnFoot ? ARFirstPerson::ERide::OnFoot : ARFirstPerson::ERide::InMove;
	if (AbilitySystem->HasMatchingGameplayTag(TAG_State_BarSwing.GetTag()))
	{
		Ride = ARFirstPerson::ERide::OnBar;
	}
	else if (AbilitySystem->HasMatchingGameplayTag(TAG_State_HoldWall.GetTag()))
	{
		Ride = ARFirstPerson::ERide::OnHolds;
	}
	const double HalfHeight = Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Head = Character.GetMesh()->GetBoneLocation(HeadBone);
	const FVector Feet = Character.GetActorLocation() - FVector(0.0, 0.0, HalfHeight);
	const FVector Steady = SteadyHead.Update(Head, Feet, HalfHeight * 2.0, Ride, DeltaTime);
	const FVector Neck = FMath::Lerp(Steady, Head, FMath::Clamp(CVarHeadBob.GetValueOnGameThread(), 0.f, 1.f));
	// A jump at a wall only becomes a move when the hands are there, too late to back off gently.
	const double Back = RoomToWall.Update(bInMove || Movement->IsFalling() ? GetWantedBackFromWall(Head) : 0.0, DeltaTime);
	const FVector Wanted = Neck + ARFirstPerson::EyeOffset(View.Rotation, EyeForward, EyeUp) - Character.GetActorForwardVector() * Back;
	const FVector Eyes = KeepOutOfWalls(Head, Wanted);

	const float Share = ARFirstPerson::SwitchShare(Blend);
	const float WantedFieldOfView = CVarFieldOfView.GetValueOnGameThread();
	View.Location = FMath::Lerp(View.Location, Eyes, Share);
	View.FOV = FMath::Lerp(View.FOV, WantedFieldOfView > 0.f ? FMath::Clamp(WantedFieldOfView, 60.f, 120.f) : FieldOfView, Share);
	View.PerspectiveNearClipPlane = NearClipCm;
	const double Motion = GetMotion();
	EyesStep = Eyes - LastEyes;
	LastEyes = Eyes;
	View.Rotation += GetLean(Head, bInMove, DeltaTime) * (Motion * Share);
	if (Motion > 0.0)
	{
		View.PostProcessBlendWeight = 1.f;
		View.PostProcessSettings.bOverride_MotionBlurAmount = true;
		View.PostProcessSettings.MotionBlurAmount = FMath::Lerp(EngineBlur, SprintBlur, Motion * Share * FMath::Min(Character.GetVelocity().Size() / SprintSpeed, 1.0));
	}
	SetHeadHidden(FVector::DistSquared(View.Location, Head) < FMath::Square(HideHeadBelowCm));
	// On the way between the views the character itself hides its body.
	SetBodyHidden(IsAtEyes() && IsInBody(Eyes));
	UpdateShadowBody();
}

FRotator UARFirstPersonViewComponent::GetLean(const FVector& Head, bool bInMove, float DeltaTime)
{
	const AARPlayerCharacter& Character = GetCharacter();
	const FVector Chest = Character.GetMesh()->GetBoneLocation(ChestBone);
	const FVector Forward = Character.GetActorForwardVector();
	// A level horizon and a steady point to aim by.
	const bool bLevel = Character.UsesAimView();
	const double Roll = Tilt.Update(bLevel ? 0.0 : ARFirstPerson::SideLean(Chest, Head, Forward), bInMove, DeltaTime);
	const bool bInAir = Character.GetCharacterMovement()->IsFalling() && !bInMove;
	// A roll takes the head all the way round; the eyes only look down with the chin on the chest.
	constexpr double TuckedLean = 90.0;
	const bool bRolls = Character.IsRolling();
	const double Lean = bRolls ? TuckedLean : ARFirstPerson::ForwardLean(Chest, Head, Forward);
	return FRotator(Nod.Update(Lean, Character.GetVelocity().Z, bInMove || bRolls, bInAir, bLevel, DeltaTime), 0.0, Roll);
}

TOptional<FTransform> UARFirstPersonViewComponent::GetEyesForHands() const
{
	// Between the fastest walk and the slowest run.
	constexpr double RunSpeed = 300.0;
	const AARPlayerCharacter& Character = GetCharacter();
	const UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
	const UAbilitySystemComponent* AbilitySystem = Character.GetAbilitySystemComponent();
	const bool bRuns = Movement->IsFalling() || Character.GetVelocity().SizeSquared2D() > FMath::Square(RunSpeed);
	const UAnimInstance* Anim = Character.GetMesh()->GetAnimInstance();
	const bool bArmsFree = !Character.UsesAimView() && !Character.bIsCrouched && !Character.IsSliding() && !AbilitySystem->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag())
		&& !AbilitySystem->HasMatchingGameplayTag(TAG_State_Throwing.GetTag()) && Anim && !Anim->IsAnyMontagePlaying();
	if (!IsAtEyes() || GetMotion() <= 0.0 || !bRuns || !bArmsFree)
	{
		return {};
	}
	// The pose is made before the camera moves: hands held to the eyes of the last frame jump up at every landing.
	const FRotator View = Character.GetControlRotation();
	return FTransform(FRotator(FRotator::NormalizeAxis(View.Pitch) * 0.5, View.Yaw, 0.0), LastEyes + EyesStep).GetRelativeTransform(Character.GetMesh()->GetComponentTransform());
}

double UARFirstPersonViewComponent::GetWantedBackFromWall(const FVector& Head) const
{
	constexpr double LookCm = 130.0;
	// A leap aside brings a wall in front of the face within a few frames.
	constexpr double LeadSeconds = 0.15;
	const AActor* Owner = GetOwner();
	const FVector Aside = Owner->GetActorRightVector();
	const FVector From = Head + Aside * ((Owner->GetVelocity() | Aside) * LeadSeconds);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARFirstPersonWall), false, Owner);
	FHitResult Hit;
	return GetWorld()->LineTraceSingleByChannel(Hit, From, From + Owner->GetActorForwardVector() * LookCm, ECC_Camera, Params) ? ARFirstPerson::BackFromWall(Hit.Distance, EyeForward) : 0.0;
}

FVector UARFirstPersonViewComponent::KeepOutOfWalls(const FVector& Head, const FVector& Eyes) const
{
	constexpr double Gap = 0.1;
	constexpr int32 MostWalls = 3;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARFirstPersonEyes), false, GetOwner());
	FVector Out = Eyes;
	FHitResult Hit;
	// A line and not a sweep: a sweep that only brushes the corner of a wall would throw the eyes back to the head.
	if (GetWorld()->LineTraceSingleByChannel(Hit, Head, Eyes, ECC_Camera, Params) && !Hit.bStartPenetrating)
	{
		Out += Hit.Normal * (EyeRadius - ((Out - Hit.Location) | Hit.Normal));
	}
	for (int32 Wall = 0; Wall < MostWalls && GetWorld()->SweepSingleByChannel(Hit, Out, Out, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(EyeRadius), Params); ++Wall)
	{
		Out += Hit.Normal * (Hit.PenetrationDepth + Gap);
	}
	return Out;
}

bool UARFirstPersonViewComponent::IsInBody(const FVector& Eyes) const
{
	const USkeletalMeshComponent* Mesh = GetCharacter().GetMesh();
	return Algo::AnyOf(Limbs, [&](const FLimb& Limb)
	{
		return FMath::PointDistToSegment(Eyes, Mesh->GetBoneLocation(Limb.From), Mesh->GetBoneLocation(Limb.To)) < Limb.Radius + NearClipCm;
	});
}

void UARFirstPersonViewComponent::SetBodyHidden(bool bHide)
{
	// Every frame while hidden: at the end of a switch the character shows its body again.
	if (bHide || bBodyHidden)
	{
		GetCharacter().GetMesh()->SetVisibility(!bHide, true);
	}
	bBodyHidden = bHide;
}

void UARFirstPersonViewComponent::SetHeadHidden(bool bHide)
{
	if (bHide == bHeadHidden)
	{
		return;
	}
	bHeadHidden = bHide;
	USkeletalMeshComponent* Mesh = GetCharacter().GetMesh();
	if (!bHide)
	{
		Mesh->UnHideBoneByName(NeckBone);
	}
	else
	{
		Mesh->HideBoneByName(NeckBone, PBO_None);
		if (!ShadowBody)
		{
			ShadowBody = NewObject<UPoseableMeshComponent>(GetOwner(), TEXT("FirstPersonShadow"), RF_Transient);
			ShadowBody->SetSkinnedAssetAndUpdate(Mesh->GetSkinnedAsset());
			ShadowBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ShadowBody->SetHiddenInGame(true);
			ShadowBody->SetupAttachment(Mesh);
			ShadowBody->RegisterComponent();
		}
	}
	ShadowBody->SetCastHiddenShadow(bHide);
	Mesh->SetCastShadow(!bHide);
}

void UARFirstPersonViewComponent::UpdateShadowBody()
{
	if (bHeadHidden)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ARFirstPersonView_ShadowBody);
		ShadowBody->CopyPoseFromSkeletalComponent(GetCharacter().GetMesh());
		// Its own tick would show last frame's pose.
		ShadowBody->RefreshBoneTransforms();
	}
}

AARPlayerCharacter& UARFirstPersonViewComponent::GetCharacter() const
{
	return *CastChecked<AARPlayerCharacter>(GetOwner());
}
