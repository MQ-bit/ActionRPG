// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARPlayerCharacter.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Blueprint/UserWidget.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/GASPTraversalComponent.h"
#include "Engine/OverlapResult.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARGA_Parkour.h"
#include "GAS/ARAttributeSet.h"
#include "GAS/ARGA_BarSwing.h"
#include "GAS/ARGA_HoldWall.h"
#include "GAS/ARGA_LedgeHang.h"
#include "GAS/ARGA_NarrowPath.h"
#include "GAS/ARGA_StunGun.h"
#include "GAS/ARGA_Throw.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARParkourProbe.h"
#include "InputActionValue.h"
#include "Character/ARCameraBoomComponent.h"
#include "Character/ARCharacterMovementComponent.h"
#include "Character/ARFirstPersonViewComponent.h"
#include "Character/ARGaspTraversalComponent.h"
#include "Character/ARLockOnComponent.h"
#include "Character/ARParkourIKComponent.h"
#include "UI/ARCrosshairWidget.h"
#include "UI/AREnergyBarWidget.h"
#include "UI/ARHealthBarWidget.h"
#include "Core/ARCamera.h"
#include "Core/ARLedgeHang.h"
#include "Core/ARMovement.h"
#include "Core/ARNarrowPathActor.h"
#include "Core/ARNoise.h"
#include "Core/ARParkour.h"
#include "DrawDebugHelpers.h"
#include "HAL/IConsoleManager.h"
#include "Perception/AISense_Hearing.h"
#include "Throw/ARThrowComponent.h"
#include "Throw/ARThrowStyle.h"
#include "Types/TagTypes.h"
#include "UObject/ConstructorHelpers.h"

static TAutoConsoleVariable<int32> CVarNoiseDebug(TEXT("ar.Noise.Debug"), 0, TEXT("1: draw every player noise as a sphere of its hearing radius for 2 s."));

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

	CameraBoom = CreateDefaultSubobject<UARCameraBoomComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 400.f;
	CameraBoom->bUsePawnControlRotation = true;
	// Without lag a sudden speed change of the body, like the start of a parkour move, jolts the whole view (parkour ADR-43).
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 10.f;
	CameraBoom->CameraLagMaxDistance = 100.f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;
	FirstPersonView = CreateDefaultSubobject<UARFirstPersonViewComponent>(TEXT("FirstPersonView"));
	// The eyes follow the head bone, and a body they are inside of is hidden: with still bones it would stay hidden.
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	ParkourIK = CreateDefaultSubobject<UARParkourIKComponent>(TEXT("ParkourIK"));
	GaspTraversal = CreateDefaultSubobject<UARGaspTraversalComponent>(TEXT("GaspTraversal"));
	LockOn = CreateDefaultSubobject<UARLockOnComponent>(TEXT("LockOn"));
	ThrowComponent = CreateDefaultSubobject<UARThrowComponent>(TEXT("Throw"));
	ThrowAbilityClass = UARGA_Throw::StaticClass();
	StunGunAbilityClass = UARGA_StunGun::StaticClass();
	LedgeHangAbilityClass = UARGA_LedgeHang::StaticClass();
	NarrowPathAbilityClass = UARGA_NarrowPath::StaticClass();
	static ConstructorHelpers::FObjectFinder<UInputAction> Fire(TEXT("/Game/Input/IA_Fire.IA_Fire"));
	FireAction = Fire.Object;
	static ConstructorHelpers::FObjectFinder<UInputAction> View(TEXT("/Game/Input/IA_View.IA_View"));
	ViewAction = View.Object;

	PistolMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PistolMesh"));
	PistolMeshComponent->SetupAttachment(GetMesh(), TEXT("weapon_r"));
	PistolMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PistolMeshComponent->SetGenerateOverlapEvents(false);
	PistolMeshComponent->SetHiddenInGame(true);
}

void AARPlayerCharacter::SetWalking(bool bWalk)
{
	bWalking = bWalk;
	UpdateGroundSpeed();
}

void AARPlayerCharacter::ARToggleWalk()
{
	SetWalking(!bWalking);
}

void AARPlayerCharacter::ARSprint(bool bSprint)
{
	bSprintHeld = bSprint;
	// A walk left on is easy to forget.
	bWalking &= !bSprint;
	if (bSprint && bIsCrouched && !IsSliding())
	{
		UnCrouch();
	}
	UpdateGroundSpeed();
}

bool AARPlayerCharacter::IsSprinting() const
{
	return bSprintHeld && !bIsCrouched && !LockOn->IsLockedOn() && !ThrowComponent->IsAiming() && !IsAimingGun()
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
		GaspTraversal->SyncState(PrevMovementMode == MOVE_Walking);
	}
	// A slide keeps the body on the floor: off an edge, into a traversal or dead (movement disabled), its stance, braking and cap go.
	const bool bEndedSlide = GetSlidePhase() != EARSlidePhase::None && !GetCharacterMovement()->IsMovingOnGround();
	if (bEndedSlide)
	{
		EndSlideStance();
	}
	bInJump = false;
	AirPressTime = TNumericLimits<double>::Lowest();
	if (GetCharacterMovement()->MovementMode == MOVE_Falling)
	{
		bFellFromHang = AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()) || AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_HoldWall.GetTag());
		FallStartZ = GetActorLocation().Z;
		LeftFloorTime = PrevMovementMode == MOVE_Walking ? GetWorld()->GetTimeSeconds() : TNumericLimits<double>::Lowest();
		if (!bEndedSlide && IsSliding())
		{
			GetMesh()->GetAnimInstance()->Montage_Stop(CrouchAnimCutBlendSeconds, SlideMontage);
		}
		else if (IsRolling())
		{
			StopAnimMontage();
		}
	}
}

void AARPlayerCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	const float FallHeight = FallStartZ - GetActorLocation().Z;
	ReportNoise(ARNoise::LandingRadius(FallHeight, LandingMinNoiseHeight, LandingMaxNoiseHeight, LandingMinNoiseRadius, LandingMaxNoiseRadius));
	if (FallHeight >= HardLandingMinHeight && TryLandingRoll())
	{
		return;
	}
	if (HardLandingMontage && FallHeight >= HardLandingMinHeight)
	{
		CancelGunAim();
		PlayAnimMontage(HardLandingMontage);
	}
	else if (FallHeight < HardLandingMinHeight && GetWorld()->TimeSince(AirPressTime) <= ARMovement::JumpBeforeLandingSeconds)
	{
		// The engine forgets a jump asked for before the body has changed to walking.
		GetWorldTimerManager().SetTimerForNextTick(this, &AARPlayerCharacter::OnJumpInput);
	}
}

bool AARPlayerCharacter::TryLandingRoll()
{
	const FVector Facing = GetActorForwardVector();
	const FVector Feet = GetMesh()->GetSocketLocation(TEXT("foot_l")) - GetMesh()->GetSocketLocation(TEXT("foot_r"));
	UAnimMontage* Roll = LandingRollMontages[FVector::DotProduct(Feet, Facing) >= 0.0 ? 0 : 1];
	if (!Roll || IsDead() || bIsCrouched || UsesAimView() || LockOn->IsLockedOn() || !ARMovement::RollsOnLanding(GetVelocity(), GetHeldPush(), Facing)
		|| !ARParkourProbe::ExitPathClear(*this, GetActorLocation(), Facing, ARMovement::RollRoomCm)
		|| PlayAnimMontage(Roll, ARParkour::RunThroughPlayRate(GetVelocity().Size2D(), ARMovement::RollClipSpeed)) <= 0.f)
	{
		return false;
	}
	AbilitySystemComponent->AddLooseGameplayTag(TAG_State_Parkouring.GetTag());
	FOnMontageBlendingOutStarted Done;
	Done.BindWeakLambda(this, [this](UAnimMontage*, bool) { AbilitySystemComponent->RemoveLooseGameplayTag(TAG_State_Parkouring.GetTag()); });
	GetMesh()->GetAnimInstance()->Montage_SetBlendingOutDelegate(Done, Roll);
	return true;
}

bool AARPlayerCharacter::IsRolling() const
{
	const UAnimMontage* Montage = GetCurrentMontage();
	return Montage && (Montage == LandingRollMontages[0] || Montage == LandingRollMontages[1]);
}

bool AARPlayerCharacter::IsBodyBusy() const
{
	const UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	return AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag())
		|| ThrowComponent->IsAiming()
		|| ThrowComponent->GetHeld()
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Throwing.GetTag())
		|| IsSliding()
		|| (HardLandingMontage && Anim && Anim->Montage_IsPlaying(HardLandingMontage));
}

bool AARPlayerCharacter::IsSliding() const
{
	// Active, not playing: the blend out already belongs to the crouch or the run that follows.
	const UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	return GetSlidePhase() == EARSlidePhase::Glide || (SlideMontage && Anim && Anim->Montage_IsActive(SlideMontage));
}

EARSlidePhase AARPlayerCharacter::GetSlidePhase() const
{
	const UARCharacterMovementComponent* Movement = Cast<UARCharacterMovementComponent>(GetCharacterMovement());
	return Movement ? Movement->GetSlidePhase() : EARSlidePhase::None;
}

void AARPlayerCharacter::BeginSlideStance()
{
	CastChecked<UARCharacterMovementComponent>(GetCharacterMovement())->SetSlidePhase(EARSlidePhase::Glide, SlideDeceleration);
	RefreshSlideStance();
}

void AARPlayerCharacter::BeginSlideGetUp()
{
	SlideGetUpEndTime = GetWorld()->GetTimeSeconds() + SlideGetUpSeconds;
	SlideGetUpStartSpeed = GetVelocity().Size2D();
	CastChecked<UARCharacterMovementComponent>(GetCharacterMovement())->SetSlidePhase(EARSlidePhase::GetUp, SlideStopDeceleration);
	// Now, not on the next movement update, so a held direction runs on from this frame. A low ceiling keeps the crouch.
	UnCrouch();
	GetCharacterMovement()->UnCrouch(false);
	// The movement component ticks before the actor: without the cap now, the next move would run uncapped.
	UpdateSlideGetUpCap();
	RefreshSlideStance();
}

void AARPlayerCharacter::EndSlideStance()
{
	UARCharacterMovementComponent* Movement = CastChecked<UARCharacterMovementComponent>(GetCharacterMovement());
	Movement->SetSlidePhase(EARSlidePhase::None);
	Movement->SetWalkSpeedCap(0.f);
	SetStanceMode(bIsCrouched ? StanceTags::Crouching : StanceTags::Standing);
}

void AARPlayerCharacter::UpdateSlideStance()
{
	const EARSlidePhase Phase = GetSlidePhase();
	if (Phase == EARSlidePhase::Glide)
	{
		if (GetVelocity().SizeSquared2D() <= FMath::Square(SlideGetUpSpeed))
		{
			BeginSlideGetUp();
		}
	}
	else if (Phase == EARSlidePhase::GetUp && GetWorld()->GetTimeSeconds() >= SlideGetUpEndTime)
	{
		EndSlideStance();
	}
	else if (Phase == EARSlidePhase::GetUp)
	{
		UpdateSlideGetUpCap();
	}
}

void AARPlayerCharacter::UpdateSlideGetUpCap()
{
	if (bIsCrouched)
	{
		return;
	}
	const float Elapsed = static_cast<float>(SlideGetUpSeconds - (SlideGetUpEndTime - GetWorld()->GetTimeSeconds()));
	CastChecked<UARCharacterMovementComponent>(GetCharacterMovement())->SetWalkSpeedCap(
		ARMovement::SlideGetUpSpeedCap(Elapsed, SlideGetUpStartSpeed, SlideGetUpHoldSeconds, SlideGetUpAcceleration));
}

void AARPlayerCharacter::RefreshSlideStance()
{
	const FGameplayTag& GetUpStance = bIsCrouched ? TAG_Stance_SlidingToCrouch.GetTag() : TAG_Stance_SlidingToStand.GetTag();
	SetStanceMode(GetSlidePhase() == EARSlidePhase::Glide ? TAG_Stance_Sliding.GetTag() : GetUpStance);
}

void AARPlayerCharacter::OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnStartCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	// See OnEndCrouch.
	GetMesh()->UpdateComponentToWorld();
	// The base class has just set the crouching stance.
	if (GetSlidePhase() != EARSlidePhase::None)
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
	// ACharacter sets the mesh offset without a transform update; out of a movement update (slide get-up in Tick) the mesh draws one frame stale.
	GetMesh()->UpdateComponentToWorld();
	// The base class has just set the standing stance.
	if (GetSlidePhase() != EARSlidePhase::None)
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
	UpdateBoomHeight();
	if (!GetWorldTimerManager().TimerExists(CrouchCameraTimer))
	{
		CrouchCameraTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AARPlayerCharacter::UpdateCrouchCamera);
	}
}

void AARPlayerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsDead() && GetMesh()->IsSimulatingPhysics())
	{
		// The camera hangs on the capsule, which the falling body has left.
		SetActorLocation(GetMesh()->GetBoneLocation(TEXT("pelvis")));
	}
	if (DropStop)
	{
		TryDropToHang();
	}
	UpdateSlideStance();
	UpdateFacing();
	UpdatePistolStance();
	UpdateAimCamera(DeltaSeconds);
	CatchInAir();
	UpdateHangCamera(DeltaSeconds);
	UpdateHangKeys(DeltaSeconds);
	UpdateVaultCamera(DeltaSeconds);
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
	// Through the throw too: orienting to movement right after the release spins a backpedalling body to face the camera.
	const bool bAiming = UsesAimView() || AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Throwing.GetTag());
	// Not in a slide: the body glides on where it was heading while the eyes look around.
	const bool bFirstPerson = FirstPersonView->IsFirstPerson() && !IsSliding();
	const bool bFaceCamera = LockOn->IsLockedOn() || bAiming || bFirstPerson;
	if (UsesGaspLocomotion())
	{
		// The rotation mode sets the movement flags and tells the anim instance to strafe. Only Aim turns the legs in place
		// when standing (UGASPAnimInstance::ShouldTurnInPlace); under Strafe they keep the old facing and the waist twists.
		// Aim also forbids the sprint, so a first-person sprint strafes.
		const bool bTurnsLegs = bAiming || (bFirstPerson && !(IsSprinting() && IsMoveInputHeld()));
		SetRotationMode(bTurnsLegs ? RotationTags::Aim : bFaceCamera ? RotationTags::Strafe : RotationTags::OrientToMovement);
		return;
	}
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = !bFaceCamera;
	Movement->bUseControllerDesiredRotation = bFaceCamera;
}

void AARPlayerCharacter::ARToggleView()
{
	FirstPersonView->Toggle();
}

void AARPlayerCharacter::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime, OutResult);
	FirstPersonView->Apply(OutResult, DeltaTime);
}

void AARPlayerCharacter::UpdateAimCamera(float DeltaSeconds)
{
	// The throw keeps the prop until its release frame: the view stays close through the windup and pulls back as it flies. The
	// reticle stays as long: the throw goes where it points at the release (GetReleaseTarget).
	const bool bAiming = UsesAimView();
	if (Crosshair)
	{
		Crosshair->SetReticle(GetReticle());
	}
	CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, bAiming ? AimArmLength : FollowArmLength,
		DeltaSeconds, AimCameraInterpSpeed);
	CameraBoom->SocketOffset = FMath::VInterpTo(CameraBoom->SocketOffset, bAiming ? AimSocketOffset : FollowSocketOffset,
		DeltaSeconds, AimCameraInterpSpeed);
	// Not switched off at once: the view would jump by the distance it trails.
	CameraBoom->CameraLagSpeed = FMath::FInterpTo(CameraBoom->CameraLagSpeed, bAiming ? AimCameraLagSpeed : FollowCameraLagSpeed,
		DeltaSeconds, AimCameraInterpSpeed);
}

void AARPlayerCharacter::UpdateHangCamera(float DeltaSeconds)
{
	// Without GASP locomotion nothing hangs, and the parkour ability moves the pivot itself.
	if (!UsesGaspLocomotion())
	{
		return;
	}
	const bool bHanging = AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Hanging.GetTag());
	const UARGA_NarrowPath* NarrowPath = AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_NarrowPath.GetTag()) ? FindAbility<UARGA_NarrowPath>() : nullptr;
	const bool bOnWall = bHanging || AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_HoldWall.GetTag());
	const FVector Back = bOnWall ? -GetActorForwardVector() : NarrowPath ? NarrowPath->GetAwayFromWall() : FVector::ZeroVector;
	const UARGA_LedgeHang* LedgeHang = bHanging ? FindAbility<UARGA_LedgeHang>() : nullptr;
	const FVector Up = LedgeHang ? FVector::UpVector * LedgeHang->GetViewRise() : FVector::ZeroVector;
	CameraBoom->TargetOffset = FMath::VInterpTo(CameraBoom->TargetOffset, FollowTargetOffset + Back * HangCameraBackCm + Up, DeltaSeconds, AimCameraInterpSpeed);

	const float FollowedYaw = NarrowPath ? NarrowPath->GetViewYaw() : LedgeHang ? LedgeHang->GetViewYaw() : GetActorRotation().Yaw;
	if ((!bHanging && !NarrowPath) || !Controller)
	{
		HangViewYawLeft = 0.f;
	}
	else
	{
		// The move key is relative to the view: without this a held key points away from the wall after a corner.
		const bool bFollows = NarrowPath ? bFollowedNarrowPath : LedgeHang->TurnsView();
		HangViewYawLeft += bFollows ? FMath::FindDeltaAngleDegrees(LastFollowedYaw, FollowedYaw) : 0.f;
		const float Turn = FMath::Clamp(HangViewYawLeft, -HangViewTurnSpeed * DeltaSeconds, HangViewTurnSpeed * DeltaSeconds);
		HangViewYawLeft -= Turn;
		Controller->SetControlRotation(GetControlRotation() + FRotator(0.f, Turn, 0.f));
	}
	LastFollowedYaw = FollowedYaw;
	bFollowedNarrowPath = NarrowPath != nullptr;
}

void AARPlayerCharacter::UpdateHangKeys(float DeltaSeconds)
{
	UARGA_LedgeHang* LedgeHang = AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()) ? FindAbility<UARGA_LedgeHang>() : nullptr;
	// Input comes every frame while a key is held.
	const bool bHeld = FMath::Abs(LastMoveInput.Y) > 0.2 && GetWorld()->GetTimeSeconds() - LastMoveInputTime < DeltaSeconds * 1.5;
	const bool bHanging = LedgeHang || AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_HoldWall.GetTag());
	bHangUpDownReady = bHanging && (bHangUpDownReady || !bHeld);

	if (HangDownWaitLeft > 0.f)
	{
		HangDownWaitLeft -= DeltaSeconds;
		if (HangDownWaitLeft <= 0.f && LedgeHang)
		{
			LedgeHang->Go(ARLedgeHang::EWay::Down);
		}
	}
}

void AARPlayerCharacter::BeginVaultCamera(UPrimitiveComponent& Wall, const FVector& Ledge, double LandingFloorZ)
{
	VaultedWall = &Wall;
	VaultedLedge = Ledge;
	bRaiseVaultCamera = Ledge.Z - LandingFloorZ >= VaultCameraRaiseWallCm;
}

void AARPlayerCharacter::UpdateVaultCamera(float DeltaSeconds)
{
	// Not IsValid: a wall destroyed meanwhile still has to give the collision test back.
	if (!VaultedWall.IsExplicitlyNull())
	{
		UPrimitiveComponent* Wall = VaultedWall.Get();
		const FRotator View = CameraBoom->GetTargetRotation();
		const FVector Trail = CameraBoom->PreviousDesiredLoc - CameraBoom->PreviousArmOrigin;
		const FVector Arm = Trail + View.RotateVector(CameraBoom->SocketOffset) - View.Vector() * CameraBoom->TargetArmLength;
		const FVector Pivot = CameraBoom->GetComponentLocation() + CameraBoom->TargetOffset;
		const FVector LowPivot = Pivot - FVector(0.f, 0.f, VaultCameraRaise);
		const FCollisionShape Probe = FCollisionShape::MakeSphere(CameraBoom->ProbeSize);

		// Measured without the raise: the raised camera sees over the wall, and lowering it then would drop it behind the wall again.
		// Measured wider than the boom's own probe: the trail is last frame's, so a wall the view only grazes could still catch the camera.
		const FCollisionShape WideProbe = FCollisionShape::MakeSphere(CameraBoom->ProbeSize * 2.f);
		FHitResult Hit;
		const bool bNear = FVector::DistSquared2D(GetActorLocation(), VaultedLedge) < FMath::Square(CameraBoom->TargetArmLength + CameraBoom->CameraLagMaxDistance);
		if (Wall && (IsDoingTraversal() || (bNear && Wall->SweepComponent(Hit, LowPivot, LowPivot + Arm, FQuat::Identity, WideProbe))))
		{
			// The boom cannot ignore a single component, so its own test is off only while nothing else is in the way.
			FCollisionQueryParams Params(SCENE_QUERY_STAT(ARVaultCamera), false, this);
			Params.AddIgnoredComponent(Wall);
			Params.AddIgnoredComponent(GaspTraversal->GetLintel());
			CameraBoom->bDoCollisionTest = GetWorld()->SweepSingleByChannel(Hit, Pivot, Pivot + Arm, FQuat::Identity, CameraBoom->ProbeChannel, Probe, Params);
		}
		else
		{
			VaultedWall.Reset();
			CameraBoom->bDoCollisionTest = true;
		}
	}
	const float Raise = FMath::FInterpTo(VaultCameraRaise, bRaiseVaultCamera && VaultedWall.IsValid() ? VaultCameraRaiseCm : 0.f, DeltaSeconds, VaultCameraInterpSpeed);
	if (Raise != VaultCameraRaise)
	{
		VaultCameraRaise = Raise;
		UpdateBoomHeight();
	}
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

	// The eyes are always that close to the own body and to an enemy in a fight, and both have to be seen. On its way there the camera passes through the back.
	const bool bAtEyes = FirstPersonView->IsAtEyes();
	const bool bHideSelf = !bAtEyes && ARCamera::ShouldHideBody(DistanceToBody(this), bSelfHiddenForCamera);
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
		if (bAtEyes || !Other || Other == this || StillHidden.Contains(Other))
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

void AARPlayerCharacter::UpdateBoomHeight()
{
	FVector Location = CameraBoom->GetRelativeLocation();
	Location.Z = CameraBoomBaseZ + CrouchCameraOffsetZ + VaultCameraRaise;
	CameraBoom->SetRelativeLocation(Location);
}

void AARPlayerCharacter::UpdateCrouchCamera()
{
	CrouchCameraOffsetZ = FMath::FInterpConstantTo(CrouchCameraOffsetZ, 0.f, GetWorld()->GetDeltaSeconds(), CrouchCameraSpeed);
	UpdateBoomHeight();
	if (!FMath::IsNearlyZero(CrouchCameraOffsetZ))
	{
		CrouchCameraTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AARPlayerCharacter::UpdateCrouchCamera);
	}
}

void AARPlayerCharacter::PlayCrouchTransition(bool bEnter)
{
	UAnimMontage* Montage = bEnter ? CrouchEnterMontage : CrouchExitMontage;
	if (Montage && !bSuppressCrouchTransition && ARMovement::ShouldPlayCrouchTransition(GetVelocity().Size2D(), IsBodyBusy() || IsAimingGun()))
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
	const bool bStill = bIsCrouched && Anim && !Anim->IsAnyMontagePlaying() && !IsMoveInputHeld() && !IsBodyBusy() && !IsAimingGun()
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

	UARCharacterMovementComponent* Movement = CastChecked<UARCharacterMovementComponent>(GetCharacterMovement());
	Movement->SetStanceSpeedCap(TAG_Stance_PistolAiming, PistolStanceSpeed);
	if (Movement->UsesGaspLocomotion())
	{
		// While the body gets up from a slide it moves by input again, at the speeds of the stance it gets up into.
		Movement->CopyMovementSettings(StanceTags::Crouching, TAG_Stance_SlidingToCrouch);
		Movement->CopyMovementSettings(StanceTags::Standing, TAG_Stance_SlidingToStand);
		Movement->CopyMovementSettings(StanceTags::Standing, TAG_Stance_PistolAiming);
	}

	CameraBoomBaseZ = CameraBoom->GetRelativeLocation().Z;
	FollowArmLength = CameraBoom->TargetArmLength;
	FollowSocketOffset = CameraBoom->SocketOffset;
	FollowTargetOffset = CameraBoom->TargetOffset;
	FollowCameraLagSpeed = CameraBoom->CameraLagSpeed;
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
	if (StunGunAbilityClass)
	{
		AbilitySystemComponent->GiveStartupAbility(StunGunAbilityClass);
	}
	if (LedgeHangAbilityClass)
	{
		AbilitySystemComponent->GiveStartupAbility(LedgeHangAbilityClass);
	}
	if (NarrowPathAbilityClass)
	{
		AbilitySystemComponent->GiveStartupAbility(NarrowPathAbilityClass);
	}
	if (HoldWallAbilityClass)
	{
		AbilitySystemComponent->GiveStartupAbility(HoldWallAbilityClass);
	}
	if (BarSwingAbilityClass)
	{
		AbilitySystemComponent->GiveStartupAbility(BarSwingAbilityClass);
	}

	if (ParkourIKAnimClass)
	{
		GetMesh()->SetOverridePostProcessAnimBP(ParkourIKAnimClass);
	}

	for (const FName Bone : HiddenBones)
	{
		GetMesh()->HideBoneByName(Bone, PBO_None);
	}
	for (const FName Slot : HiddenMaterialSlots)
	{
		const int32 Material = GetMesh()->GetMaterialIndex(Slot);
		for (int32 LOD = 0; Material != INDEX_NONE && LOD < GetMesh()->GetNumLODs(); ++LOD)
		{
			// INDEX_NONE as the section: hide by the material index itself, not through a section's LOD material remap.
			GetMesh()->ShowMaterialSection(Material, INDEX_NONE, false, LOD);
		}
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
		EnergyBar = CreateWidget<UAREnergyBarWidget>(PC, UAREnergyBarWidget::StaticClass());
		if (EnergyBar)
		{
			EnergyBar->BindToCharacter(this);
			EnergyBar->AddToViewport();
		}
		Crosshair = CreateWidget<UARCrosshairWidget>(PC, UARCrosshairWidget::StaticClass());
		if (Crosshair)
		{
			Crosshair->AddToViewport();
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
		if (FireAction)
		{
			EIC->BindAction(FireAction, ETriggerEvent::Started, this, &AARPlayerCharacter::OnFirePressed);
			EIC->BindAction(FireAction, ETriggerEvent::Completed, this, &AARPlayerCharacter::OnFireReleased);
			EIC->BindAction(FireAction, ETriggerEvent::Canceled, this, &AARPlayerCharacter::CancelGunAim);
		}
		if (CrouchAction)
		{
			EIC->BindAction(CrouchAction, ETriggerEvent::Started, this, &AARPlayerCharacter::ARCrouch);
		}
		if (WalkAction)
		{
			EIC->BindAction(WalkAction, ETriggerEvent::Started, this, &AARPlayerCharacter::ARToggleWalk);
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
		if (EquipPistolAction)
		{
			EIC->BindAction(EquipPistolAction, ETriggerEvent::Started, this, &AARPlayerCharacter::ARPistol);
		}
		if (ViewAction)
		{
			EIC->BindAction(ViewAction, ETriggerEvent::Started, this, &AARPlayerCharacter::ARToggleView);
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

	const FRotationMatrix Yaw(FRotator(0.f, GetControlRotation().Yaw, 0.f));
	const FVector Forward = Yaw.GetUnitAxis(EAxis::X);
	const FVector Right = Yaw.GetUnitAxis(EAxis::Y);
	const FVector Push = Forward * Y + Right * X;
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_NarrowPath.GetTag()))
	{
		FindAbility<UARGA_NarrowPath>()->Walk(Push);
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_BarSwing.GetTag()))
	{
		if (Y > FMath::Abs(X))
		{
			FindAbility<UARGA_BarSwing>()->SwingOn();
		}
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_HoldWall.GetTag()))
	{
		if (FindAbility<UARGA_HoldWall>()->Climb(FVector2D(X, Y), bHangUpDownReady))
		{
			bHangUpDownReady = false;
		}
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()))
	{
		UARGA_LedgeHang* LedgeHang = FindAbility<UARGA_LedgeHang>();
		if (LedgeHang->ClimbOn(Push, Y > FMath::Abs(X)))
		{
			bHangUpDownReady = false;
		}
		LedgeHang->Shimmy(Push);
		if (bHangUpDownReady && FMath::Abs(Y) > FMath::Max(FMath::Abs(X), 0.5f))
		{
			// With the view along the ledge, up and down are the keys that move sideways.
			const bool bSideways = ARLedgeHang::ShimmySide(Push, LedgeHang->GetHangRotation().Vector()) != 0;
			// Once a press: held on, down would let go of the hold below as well.
			bHangUpDownReady = false;
			if (!bSideways && Y < 0.f && LedgeHang->HasWallBehind())
			{
				HangDownWaitLeft = HangDownJumpSeconds;
			}
			else if (!bSideways)
			{
				LedgeHang->Go(Y > 0.f ? ARLedgeHang::EWay::Up : ARLedgeHang::EWay::Down);
			}
		}
		return;
	}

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

	if (TryNarrowPath(Push))
	{
		return;
	}
	AddMovementInput(Forward, Y);
	AddMovementInput(Right, X);
}

void AARPlayerCharacter::OnActionTagChanged(const FGameplayTag /*Tag*/, int32 /*Count*/)
{
	const bool bHide = AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag())
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag());
	if (bHide)
	{
		CancelGunAim();
	}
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
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()))
	{
		FindAbility<UARGA_LedgeHang>()->LetGo();
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_HoldWall.GetTag()))
	{
		FindAbility<UARGA_HoldWall>()->LetGo();
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_BarSwing.GetTag()))
	{
		FindAbility<UARGA_BarSwing>()->LetGo();
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_NarrowPath.GetTag()))
	{
		return;
	}
	const bool bWasCrouched = bIsCrouched;
	if (bWasCrouched && !StandUpNow())
	{
		return;
	}
	if (TryDropToHang())
	{
		return;
	}
	if (bWasCrouched)
	{
		PlayCrouchTransition(false);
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
			// The clip ends in a crouch; the slide still ends standing.
			FOnMontageBlendingOutStarted OnBlendOut = FOnMontageBlendingOutStarted::CreateWeakLambda(this, [this](UAnimMontage*, bool)
			{
				UnCrouch();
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
	if (!Ability || AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag())
		// Mid-throw the prop is still held; aiming again would play the hold over the throw montage and cancel the launch.
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Throwing.GetTag()))
	{
		return;
	}
	if (AttributeSet->GetEnergy() < Ability->GetEnergyCost())
	{
		// Only when a prop was there to pull: then the energy is what stopped it.
		if (EnergyBar && ThrowComponent->FindGrabTarget())
		{
			EnergyBar->FlashInsufficient();
		}
		return;
	}
	if (ThrowComponent->GrabTarget())
	{
		CancelGunAim();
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
	ThrowAt(Target, true);
}

void AARPlayerCharacter::OnAimCanceled()
{
	ThrowComponent->StopAim();
	ThrowComponent->DropHeld();
}

void AARPlayerCharacter::ARFire(bool bPress)
{
	if (bPress)
	{
		OnFirePressed();
	}
	else
	{
		OnFireReleased();
	}
}

bool AARPlayerCharacter::IsAimingGun() const
{
	return AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_GunAiming.GetTag());
}

bool AARPlayerCharacter::IsInPistolStance() const
{
	return GetStanceMode() == TAG_Stance_PistolAiming.GetTag();
}

void AARPlayerCharacter::UpdatePistolStance()
{
	const bool bWanted = bPistolStance && IsAimingGun() && !bIsCrouched && GetCharacterMovement()->IsMovingOnGround()
		&& GetSlidePhase() == EARSlidePhase::None && !IsBodyBusy();
	// The stance can also end elsewhere (a crouch or a slide sets its own), so the pistol follows it and not bWanted's changes.
	if (bWanted != IsInPistolStance())
	{
		SetStanceMode(bWanted ? TAG_Stance_PistolAiming.GetTag() : StanceTags::Standing.GetTag());
	}
	PistolMeshComponent->SetHiddenInGame(!bWanted);
}

void AARPlayerCharacter::PlayPistolRecoil()
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (PistolRecoilAnim && Anim && IsInPistolStance())
	{
		Anim->PlaySlotAnimationAsDynamicMontage(PistolRecoilAnim, TEXT("UpperBody"), 0.05f, 0.15f);
	}
}

bool AARPlayerCharacter::UsesAimView() const
{
	return ThrowComponent->IsAiming() || ThrowComponent->GetHeld() || IsAimingGun();
}

EARReticle AARPlayerCharacter::GetReticle() const
{
	if (!UsesAimView())
	{
		return FirstPersonView->IsFirstPerson() ? EARReticle::Dot : EARReticle::Hidden;
	}
	const UARGA_StunGun* Gun = IsAimingGun() ? FindAbility<UARGA_StunGun>() : nullptr;
	if (!Gun)
	{
		return EARReticle::Normal;
	}
	if (!Gun->IsCharged())
	{
		return EARReticle::Recharging;
	}
	switch (Gun->PredictShot())
	{
	case EARStunShot::KnockOut:
		return EARReticle::KnockOut;
	case EARStunShot::Stagger:
		return EARReticle::Normal;
	default:
		return EARReticle::NoTarget;
	}
}

FVector AARPlayerCharacter::GetMuzzleLocation() const
{
	const UStaticMesh* Pistol = PistolMeshComponent->GetStaticMesh();
	if (!Pistol || !IsInPistolStance())
	{
		return GetMesh()->GetSocketLocation(TEXT("weapon_r"));
	}
	// The pistol meshes have no muzzle socket: the front end of the slide, which points along X.
	const FBox Box = Pistol->GetBoundingBox();
	return PistolMeshComponent->GetComponentTransform().TransformPosition(FVector(Box.Max.X, Box.GetCenter().Y, Box.Max.Z * 0.85));
}

void AARPlayerCharacter::OnFirePressed()
{
	if (!IsBodyBusy() && AbilitySystemComponent->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_StunGun.GetTag())))
	{
		StopCrouchAnimations();
	}
}

void AARPlayerCharacter::OnFireReleased()
{
	if (UARGA_StunGun* Gun = FindAbility<UARGA_StunGun>())
	{
		Gun->ReleaseTrigger();
	}
}

void AARPlayerCharacter::CancelGunAim()
{
	const FGameplayTagContainer GunTags(TAG_Ability_StunGun.GetTag());
	AbilitySystemComponent->CancelAbilities(&GunTags);
}

template <typename T>
T* AARPlayerCharacter::FindAbility() const
{
	for (const FGameplayAbilitySpec& Spec : AbilitySystemComponent->GetActivatableAbilities())
	{
		if (T* Ability = Cast<T>(Spec.GetPrimaryInstance()))
		{
			return Ability;
		}
	}
	return nullptr;
}

void AARPlayerCharacter::OnDeath()
{
	OnAimCanceled();
}

void AARPlayerCharacter::ARThrowAt(float X, float Y, float Z)
{
	ThrowAt(FVector(X, Y, Z), false);
}

void AARPlayerCharacter::ThrowAt(const FVector& Target, bool bFollowsReticle)
{
	ThrowComponent->GrabTarget();
	ThrowComponent->SetPendingTarget(Target, bFollowsReticle);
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

void AARPlayerCharacter::ARThrowStyle(int32 Index)
{
	if (UARGA_Throw* Throw = FindAbility<UARGA_Throw>())
	{
		const FString Result = Throw->EquipStyle(Index) ? GetNameSafe(ThrowComponent->GetStyle()) : TEXT("mid-throw or no such style");
		UE_LOG(LogTemp, Log, TEXT("ARThrowStyle %d of %d: %s"), Index, Throw->GetStyleCount(), *Result);
	}
}

void AARPlayerCharacter::OnJumpInput()
{
	// A press comes before Move in the same frame: without this, a way pressed together with the jump would be missed.
	const APlayerController* PlayerController = GetController<APlayerController>();
	const UEnhancedPlayerInput* Input = PlayerController ? Cast<UEnhancedPlayerInput>(PlayerController->PlayerInput) : nullptr;
	const FVector2D Keys = Input && MoveAction ? Input->GetActionValue(MoveAction).Get<FVector2D>() : FVector2D::ZeroVector;
	if (!Keys.IsNearlyZero())
	{
		ARMoveInput(Keys.X, Keys.Y);
	}

	// An attack or a slide animates the whole body; a jump would cut it.
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag()) || IsSliding())
	{
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()))
	{
		UARGA_LedgeHang* LedgeHang = FindAbility<UARGA_LedgeHang>();
		HangDownWaitLeft = 0.f;
		LedgeHang->Go(GetHangWay(*LedgeHang));
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_HoldWall.GetTag()))
	{
		FindAbility<UARGA_HoldWall>()->Leap(IsMoveInputHeld() ? LastMoveInput : FVector2D(0.0, 1.0));
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_BarSwing.GetTag()))
	{
		FindAbility<UARGA_BarSwing>()->Leap();
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_NarrowPath.GetTag()))
	{
		return;
	}
	// The press waits for the move's end and goes to the next obstacle (ParkourBufferTick); a GASP move may become a jump off its top.
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()))
	{
		bJumpPressedDuringParkour = true;
		ParkourJumpPressTime = GetWorld()->GetTimeSeconds();
		bJumpPressedOnTop = !IsRolling() && GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight() >= GaspTraversal->GetLedgeZ() - 5.0;
		ParkourBufferEnd = ParkourJumpPressTime + ParkourBufferSeconds;
		StartParkourBuffer();
		return;
	}

	// A low ceiling keeps the crouch. Without an obstacle, standing up is all the press does.
	const bool bWasCrouched = bIsCrouched;
	if (bWasCrouched)
	{
		ClearParkourBuffer();
		if (!StandUpNow())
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
	if (bWasCrouched && !WaitsForTakeoff())
	{
		PlayCrouchTransition(false);
		return;
	}

	// A running character that pressed early keeps running: the press waits until it is at the distance the clip needs.
	if (ParkourBufferSeconds > 0.f && ShouldBufferParkour())
	{
		// This press replaces one left over from a move, so it is judged as a running press.
		bJumpPressedDuringParkour = false;
		ParkourJumpPressTime = GetWorld()->GetTimeSeconds();
		ParkourBufferEnd = ParkourJumpPressTime + ParkourBufferSeconds;
		StartParkourBuffer();
		return;
	}
	if (GetCharacterMovement()->IsFalling())
	{
		AirPressTime = GetWorld()->GetTimeSeconds();
	}
	CastChecked<UARCharacterMovementComponent>(GetCharacterMovement())->LeaveWedge();
	Jump();
}

ARLedgeHang::EWay AARPlayerCharacter::GetHangWay(const UARGA_LedgeHang& LedgeHang) const
{
	using ARLedgeHang::EWay;
	const FVector2D Keys = IsMoveInputHeld() ? LastMoveInput : FVector2D(0.0, 1.0);
	const FVector Push = FRotator(0.f, GetControlRotation().Yaw, 0.f).RotateVector(FVector(Keys.Y, Keys.X, 0.0));
	const FVector Inward = LedgeHang.GetHangRotation().Vector();
	if (const int32 Side = ARLedgeHang::ShimmySide(Push, Inward))
	{
		return Side > 0 ? EWay::Right : EWay::Left;
	}
	// A look around must not turn a climb into a fall: the view only counts with a wall to leap to.
	const bool bLooksAway = FVector::DotProduct(Push, Inward) < 0.0 && LedgeHang.HasWallBehind();
	return Keys.Y < 0.0 || bLooksAway ? EWay::Back : EWay::Up;
}

bool AARPlayerCharacter::TryParkour()
{
	if (UsesGaspLocomotion())
	{
		// GASP's own traversal as it is (Docs/features/parkour/decisions.md, ADR-16): the parkour ability is not used on this pawn.
		return TryHoldWall() || (!RunsToHoldWall() && (TryTraversal() || TryLedgeHang()));
	}
	return AbilitySystemComponent->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_Parkour.GetTag()));
}

bool AARPlayerCharacter::WaitsForTakeoff() const
{
	if (!GetCharacterMovement()->IsMovingOnGround() || !ARLedgeHang::PushesIn(GetHeldPush(), GetActorForwardVector()))
	{
		return false;
	}
	const FTraversalCheckInputs Check = GetTraversalCheckInputs();
	const FVector From = GetActorLocation() + Check.TraceOriginOffset;
	const FVector To = From + Check.TraceForwardDirection * Check.TraceForwardDistance + Check.TraceEndOffset;
	const double RunUp = ARParkourProbe::TakeoffRunUp(*this, From, To, Check.TraceRadius, Check.TraceHalfHeight);
	return RunUp > 0.0 && ARParkourProbe::FloorAhead(*this, RunUp)
		&& ARParkourProbe::TraversalEndFits(*this, From, To, Check.TraceRadius, Check.TraceHalfHeight)
		&& ARParkourProbe::TraversalRunwayFits(*this, From, To, Check.TraceRadius, Check.TraceHalfHeight);
}

bool AARPlayerCharacter::TryTraversal()
{
	if (WaitsForTakeoff())
	{
		return false;
	}
	FTraversalCheckInputs Check = GetTraversalCheckInputs();
	const auto SweepEnd = [this, &Check] { return GetActorLocation() + Check.TraceOriginOffset + Check.TraceForwardDirection * Check.TraceForwardDistance + Check.TraceEndOffset; };
	if (GetCharacterMovement()->IsFalling()
		&& !ARParkourProbe::MeetsObstacle(*this, GetActorLocation() + Check.TraceOriginOffset, SweepEnd(), Check.TraceRadius, Check.TraceHalfHeight))
	{
		// GASP's sweep in the air is made for a smaller body and rises on the way: a top just above these feet stays under it.
		// Not long before the body is there: a slow one would float the rest of the way.
		constexpr float CatchAheadSeconds = 0.15f;
		const float Ahead = GetCapsuleComponent()->GetScaledCapsuleRadius() - Check.TraceRadius + GetVelocity().Size2D() * CatchAheadSeconds;
		Check.TraceForwardDistance = FMath::Min(Check.TraceForwardDistance, Ahead);
		Check.TraceOriginOffset.Z = Check.TraceHalfHeight - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		Check.TraceEndOffset = FVector::ZeroVector;
	}
	const FVector From = GetActorLocation() + Check.TraceOriginOffset;
	const FVector To = SweepEnd();
	if (!ARParkourProbe::TraversalEndFits(*this, From, To, Check.TraceRadius, Check.TraceHalfHeight)
		|| (GetCharacterMovement()->IsFalling() && ARParkourProbe::FlightClearsTop(*this, From, To, Check.TraceRadius, Check.TraceHalfHeight)))
	{
		return false;
	}
	if (GetCharacterMovement()->IsMovingOnGround())
	{
		if (!ARParkourProbe::TraversalRunwayFits(*this, From, To, Check.TraceRadius, Check.TraceHalfHeight))
		{
			return false;
		}
		GaspTraversal->SetLintel(ARParkourProbe::FindWindowLintel(*this, From, To, Check.TraceRadius, Check.TraceHalfHeight));
	}
	const FTraversalResult Result = TraversalComponent->TryTraversalAction(Check);
	const bool bStarted = !Result.bTraversalCheckFailed && !Result.bMontageSelectionFailed;
	if (!bStarted)
	{
		GaspTraversal->SetLintel(nullptr);
	}
	return bStarted;
}

bool AARPlayerCharacter::TryLedgeHang()
{
	const UARGA_LedgeHang* LedgeHang = FindAbility<UARGA_LedgeHang>();
	return LedgeHang && !UsesAimView() && (!GetCharacterMovement()->IsFalling() || LedgeHang->IsInReachFrom(FallStartZ - GetCapsuleComponent()->GetScaledCapsuleHalfHeight()))
		&& AbilitySystemComponent->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_LedgeHang.GetTag()));
}

bool AARPlayerCharacter::TryHoldWall()
{
	return FindAbility<UARGA_HoldWall>() && !UsesAimView() && AbilitySystemComponent->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_HoldWall.GetTag()));
}

bool AARPlayerCharacter::RunsToHoldWall() const
{
	const UARGA_HoldWall* HoldWall = UsesAimView() ? nullptr : FindAbility<UARGA_HoldWall>();
	// However long the press has waited, not less than where a run up a wall starts: it would begin just before the hands reach the hold.
	const double WallRunDistance = GetVelocity().Size2D() >= ARMoveNeeds::WallRun.MinSpeed ? ARMoveNeeds::WallRun.MaxDistance : 0.0;
	return HoldWall && ARLedgeHang::PushesIn(GetHeldPush(), GetActorForwardVector()) && HoldWall->IsAhead(FMath::Max(RunUpLeft(), WallRunDistance));
}

bool AARPlayerCharacter::TryBarSwing()
{
	return FindAbility<UARGA_BarSwing>() && !UsesAimView() && !IsBodyBusy() && AbilitySystemComponent->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_BarSwing.GetTag()));
}

bool AARPlayerCharacter::StandUpNow()
{
	TGuardValue<bool> NoStandUpClip(bSuppressCrouchTransition, true);
	UnCrouch();
	GetCharacterMovement()->UnCrouch(false);
	return !bIsCrouched;
}

bool AARPlayerCharacter::TryDropToHang()
{
	UARGA_LedgeHang* LedgeHang = UsesGaspLocomotion() && !UsesAimView() && !IsSprinting() ? FindAbility<UARGA_LedgeHang>() : nullptr;
	// The press counts on when the key is let go while the body brakes.
	const FVector Held = GetCharacterMovement()->GetCurrentAcceleration();
	const FVector Push = DropStop && Held.IsNearlyZero() ? GetActorForwardVector() : Held;
	if (!LedgeHang)
	{
		DropStop.Reset();
		return false;
	}
	if (!LedgeHang->DropIn(Push, DropStop))
	{
		return DropStop.IsSet();
	}
	LockOn->Release();
	ClearParkourBuffer();
	// The view ends behind the hanging body. Half a turn goes the same way round as the body does.
	HangViewYawLeft = FMath::FindDeltaAngleDegrees(GetControlRotation().Yaw, LedgeHang->GetHangRotation().Yaw);
	HangViewYawLeft += HangViewYawLeft < -120.f ? 360.f : 0.f;
	return true;
}

void AARPlayerCharacter::SetNarrowPathInReach(AARNarrowPath& Path, bool bInReach)
{
	if (bInReach)
	{
		NarrowPathsInReach.AddUnique(&Path);
	}
	else
	{
		NarrowPathsInReach.Remove(&Path);
	}
}

bool AARPlayerCharacter::TryNarrowPath(const FVector& Push)
{
	UARGA_NarrowPath* NarrowPath = NarrowPathsInReach.IsEmpty() ? nullptr : FindAbility<UARGA_NarrowPath>();
	if (!NarrowPath || bIsCrouched || IsSprinting() || UsesAimView() || IsBodyBusy() || !GetCharacterMovement()->IsMovingOnGround())
	{
		return false;
	}
	TOptional<double> Left;
	for (const TWeakObjectPtr<AARNarrowPath>& Path : NarrowPathsInReach)
	{
		if (Path.IsValid() && NarrowPath->Enter(*Path, Push, Left))
		{
			LockOn->Release();
			ClearParkourBuffer();
			return true;
		}
	}
	if (Left)
	{
		// The clips start from a stand: a run into one would stop dead.
		CastChecked<UARCharacterMovementComponent>(GetCharacterMovement())->BrakeOver(*Left, ARNarrowPath::SlowestApproach);
	}
	return false;
}

void AARPlayerCharacter::OnJumped_Implementation()
{
	Super::OnJumped_Implementation();
	bInJump = true;
	AirPressTime = TNumericLimits<double>::Lowest();
	// Steering in mid-air cannot turn a standing or walking jump into a wall kick.
	bRunningJump = !bWalking && GetVelocity().Size2D() >= ARMoveNeeds::WallRun.MinSpeed;
	// Off an edge the body has already dropped a little.
	JumpFloorZ = FallStartZ - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	LiftJumpOverEdge();
	// Not only from the next tick on: in a long frame a run gets too near the wall to kick it.
	CatchInAir();
}

void AARPlayerCharacter::LiftJumpOverEdge()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	double Height = 0.0;
	double Seconds = 0.0;
	if (UsesGaspLocomotion() && ARParkourProbe::FindEdgeInFlight(*this, Height, Seconds))
	{
		Movement->Velocity.Z += ARMovement::JumpLift(Height, Seconds, Movement->Velocity.Z, -Movement->GetGravityZ());
	}
}

bool AARPlayerCharacter::CanJumpWhileFalling() const
{
	// A launch leaves the floor too, but upwards.
	return GetVelocity().Z <= 0.0 && GetWorld()->TimeSince(LeftFloorTime) <= ARMovement::JumpPastEdgeSeconds;
}

float AARPlayerCharacter::GetTraversalClipSpeed(float ObstacleHeight, float ObstacleDepth) const
{
	const float Speed = Super::GetTraversalClipSpeed(ObstacleHeight, ObstacleDepth);
	return UARGA_LedgeHang::TriesShortOfNeeds() && GetCharacterMovement()->IsMovingOnGround() ? ARMoveNeeds::GetClipSpeed(Speed, ObstacleHeight, ObstacleDepth) : Speed;
}

float AARPlayerCharacter::GetTraversalClipHeight(float ObstacleHeight, float ObstacleDepth) const
{
	// Not over a thin step: the jump goes over that by itself.
	const bool bOnto = ObstacleDepth > ARMoveNeeds::VaultMaxDepth;
	return bOnto && GetCharacterMovement()->IsFalling() ? ARMovement::CatchHeight(ObstacleHeight, GetVelocity().Z) : ObstacleHeight;
}

void AARPlayerCharacter::CatchInAir()
{
	if (!UsesGaspLocomotion() || !GetCharacterMovement()->IsFalling())
	{
		return;
	}
	if (TryBarSwing())
	{
		LockOn->Release();
		return;
	}
	const bool bSteersIntoIt = !UsesAimView() && !IsBodyBusy() && ARLedgeHang::PushesIn(GetHeldPush(), GetActorForwardVector());
	// Not while the body still rises: a ledge taken too early pulls it up the rest of the way.
	const bool bPressedEarly = GetVelocity().Z <= 0.0 && GetWorld()->TimeSince(AirPressTime) <= ParkourBufferSeconds && !IsBodyBusy();
	const bool bCaught = bInJump ? TryCatchInJump(bSteersIntoIt) : bSteersIntoIt && CatchesInFall() && TryParkour();
	if (bCaught || (bPressedEarly && TryParkour()))
	{
		LockOn->Release();
	}
}

bool AARPlayerCharacter::TryCatchInJump(bool bSteersIntoIt)
{
	UARGA_LedgeHang* LedgeHang = FindAbility<UARGA_LedgeHang>();
	return (bSteersIntoIt && TryHoldWall())
		|| (bRunningJump && LedgeHang && !UsesAimView() && LedgeHang->KickWall(JumpFloorZ))
		|| (LedgeHang && LedgeHang->CanCatchInJump(JumpFloorZ) && TryLedgeHang())
		|| (bSteersIntoIt && TryTraversal());
}

bool AARPlayerCharacter::CatchesInFall() const
{
	const double Fallen = FallStartZ - GetActorLocation().Z;
	return ARLedgeHang::CatchesInFall(-GetVelocity().Z, Fallen, bFellFromHang) && !ARParkourProbe::FloorBelow(*this, HardLandingMinHeight - Fallen);
}

FVector AARPlayerCharacter::GetHeldPush() const
{
	return IsMoveInputHeld() ? FRotator(0.f, GetControlRotation().Yaw, 0.f).RotateVector(FVector(LastMoveInput.Y, LastMoveInput.X, 0.0)) : FVector::ZeroVector;
}

bool AARPlayerCharacter::ShouldRunUp() const
{
	if (WaitsForTakeoff())
	{
		return true;
	}
	if (RunsToHoldWall())
	{
		return true;
	}
	if (const UARGA_BarSwing* BarSwing = UsesAimView() ? nullptr : FindAbility<UARGA_BarSwing>(); BarSwing && BarSwing->IsAhead(RunUpLeft()))
	{
		return true;
	}
	if (!GetCharacterMovement()->IsMovingOnGround() || !ARLedgeHang::PushesIn(GetHeldPush(), GetActorForwardVector()))
	{
		return false;
	}
	const UARGA_LedgeHang* LedgeHang = UsesAimView() ? nullptr : FindAbility<UARGA_LedgeHang>();
	const FTraversalCheckInputs Check = GetTraversalCheckInputs();
	const float TraversalReach = Check.TraceForwardDistance + Check.TraceRadius;
	const float Speed = GetVelocity().Size2D();
	const float MaxRunUp = FMath::Max(Speed, ARMoveNeeds::RunUpMinSpeed) * ARMoveNeeds::MaxRunUpSeconds;
	const float HangReach = LedgeHang ? LedgeHang->GetReach() + ARLedgeHang::CatchCarry(0.0, Speed, GetCharacterMovement()->JumpZVelocity, -GetCharacterMovement()->GetGravityZ()) : 0.f;
	if (LedgeHang && LedgeHang->WillMissWall(RunUpLeft(), WalkUpLeft()))
	{
		return true;
	}
	float Distance = 0.f;
	float Height = 0.f;
	const bool bTriesShort = UARGA_LedgeHang::TriesShortOfNeeds();
	const float LookAhead = FMath::Max(TraversalReach, HangReach) + MaxRunUp;
	const bool bLedgeAhead = ARParkourProbe::FindWallAhead(*this, LookAhead, Distance, Height) && Height <= ARMoveNeeds::WallRun.MaxHeight;
	if ((!bLedgeAhead && !(bTriesShort && ARParkourProbe::FindHoldAhead(*this, LookAhead, Distance, Height))) || Height < ARMoveNeeds::Vault.MinHeight)
	{
		return false;
	}
	// The traversal table climbs as high as the hands hold, for a body that moves.
	const double HighestClimb = bTriesShort ? ARMoveNeeds::Hang.MaxHeight : ARMoveNeeds::Climb.MaxHeight;
	float RunUp = Distance - TraversalReach;
	// Not before a gap: the body would jump later, over the edge.
	if (bTriesShort && ARParkourProbe::FloorAhead(*this, Distance - GetCapsuleComponent()->GetScaledCapsuleRadius()))
	{
		RunUp += ARMoveNeeds::RunUpMarginCm;
	}
	if (Height <= HighestClimb && RunUp > 0.f && RunUp <= MaxRunUp && ARParkourProbe::FloorAhead(*this, RunUp))
	{
		return true;
	}
	return Height > ARMoveNeeds::Climb.MaxHeight && LedgeHang && ShouldRunUpToHang(*LedgeHang, Distance, Height);
}

double AARPlayerCharacter::GetPressWaited() const
{
	return GetWorldTimerManager().IsTimerActive(ParkourBufferTimer) ? GetWorld()->GetTimeSeconds() - ParkourJumpPressTime : 0.0;
}

double AARPlayerCharacter::RunUpLeft() const
{
	return FMath::Max<double>(GetVelocity().Size2D(), ARMoveNeeds::RunUpMinSpeed) * (ARMoveNeeds::MaxRunUpSeconds - GetPressWaited());
}

double AARPlayerCharacter::WalkUpLeft() const
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const double Speed = FMath::Min<double>(Movement->GetMaxSpeed() * Movement->GetAnalogInputModifier(), ARMoveNeeds::RunUpMinSpeed);
	return Speed * (ARMoveNeeds::MaxTakeoffWaitSeconds - GetPressWaited());
}

bool AARPlayerCharacter::ShouldRunUpToHang(const UARGA_LedgeHang& LedgeHang, double Distance, double Height) const
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const double Speed = GetVelocity().Size2D();
	const double RunSpeed = FMath::Max<double>(Speed, ARMoveNeeds::RunUpMinSpeed);
	// What is only better, not needed, has to fit in what is left of the wait.
	const double Left = RunUpLeft();

	const double ToWallRun = Distance - ARMoveNeeds::WallRun.MaxDistance;
	if (LedgeHang.RunsUpWalls() && ARLedgeHang::IsWallRunHeight(Height, Speed) && ToWallRun > 0.0 && ToWallRun <= Left
		&& ARParkourProbe::FloorAhead(*this, Distance - ARLedgeHang::WallRunTakeoffDistance))
	{
		return true;
	}

	if (!LedgeHang.IsHeightInReach(Height, Speed))
	{
		return false;
	}
	const double ToGrab = Distance - LedgeHang.GetReach();
	const auto Carry = [&](double MaxFallSpeed) { return ARLedgeHang::CatchCarry(Height, Speed, Movement->JumpZVelocity, -Movement->GetGravityZ(), MaxFallSpeed); };
	const double Farthest = Carry(UE_BIG_NUMBER);
	if (Farthest < 0.0 || ToGrab - Farthest > RunSpeed * ARMoveNeeds::MaxRunUpSeconds)
	{
		return false;
	}
	// A body that is still speeding up gets to a ledge sooner on its feet than in a slow jump.
	const bool bSpeedsUp = Speed < 0.9 * Movement->GetMaxSpeed() * Movement->GetAnalogInputModifier();
	const double RunUp = ToGrab - (bSpeedsUp ? 0.0 : Farthest);
	if (RunUp > 0.0 && ARParkourProbe::FloorAhead(*this, RunUp))
	{
		return true;
	}
	const double ToEarlyCatch = ToGrab - Carry(ARLedgeHang::LateCatchFallSpeed);
	return ToEarlyCatch > 0.0 && ToEarlyCatch <= Left && ARParkourProbe::FloorAhead(*this, FMath::Min(ToEarlyCatch, Speed * ARLedgeHang::RunUpEdgeSeconds));
}

bool AARPlayerCharacter::ShouldBufferParkour() const
{
	if (UsesGaspLocomotion())
	{
		return ShouldRunUp();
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
	if (bParkouring && bJumpWanted && GaspTraversal->LeaveEarly())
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
		// Read before ClearParkourBuffer resets bJumpPressedDuringParkour.
		// GASP's run-up is short, and what stands at its end may still turn out too narrow to climb: that press jumps however long it waited.
		const double PressAge = UsesGaspLocomotion() ? 0.0 : Now - ParkourJumpPressTime;
		// The run-up may end just past an edge: that press still jumps there.
		const bool bLostPressJumps = ARParkour::JumpsAfterLostBuffer(bJumpPressedDuringParkour, PressAge, CanJump() && !IsSliding());
		ClearParkourBuffer();
		if (bJumpWanted || bLostPressJumps)
		{
			Jump();
		}
	}
	else if (UARGA_LedgeHang::TriesShortOfNeeds() || WaitsForTakeoff())
	{
		ParkourBufferEnd = FMath::Max(ParkourBufferEnd, ParkourJumpPressTime + ARMoveNeeds::MaxTakeoffWaitSeconds);
	}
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

void AARPlayerCharacter::ARPistol()
{
	CancelGunAim();
}
