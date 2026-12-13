// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARPlayerCharacter.h"

#include "Animation/AnimInstance.h"
#include "Blueprint/UserWidget.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARGA_Parkour.h"
#include "GAS/ARGA_Throw.h"
#include "GAS/ARGameplayTags.h"
#include "InputActionValue.h"
#include "MotionWarpingComponent.h"
#include "Character/ARLockOnComponent.h"
#include "Character/ARParkourIKComponent.h"
#include "UI/ARHealthBarWidget.h"
#include "Core/ARMovement.h"
#include "Core/ARNoise.h"
#include "DrawDebugHelpers.h"
#include "HAL/IConsoleManager.h"
#include "Perception/AISense_Hearing.h"
#include "Throw/ARThrowComponent.h"

static TAutoConsoleVariable<int32> CVarNoiseDebug(TEXT("ar.Noise.Debug"), 0, TEXT("1: draw every player noise as a sphere of its hearing radius for 2 s."));

AARPlayerCharacter::AARPlayerCharacter()
{
	TeamId = ARTeam::Player;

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

	MotionWarping = CreateDefaultSubobject<UMotionWarpingComponent>(TEXT("MotionWarping"));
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
	if (bSprint && bIsCrouched)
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

void AARPlayerCharacter::UpdateGroundSpeed()
{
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
	if (GetCharacterMovement()->MovementMode == MOVE_Falling)
	{
		FallStartZ = GetActorLocation().Z;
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

void AARPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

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
}

bool AARPlayerCharacter::IsMoveInputHeld() const
{
	return GetWorld() && LastMoveInput.SizeSquared() > 0.04 && GetWorld()->GetTimeSeconds() - LastMoveInputTime < 0.15;
}

void AARPlayerCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D Raw = Value.Get<FVector2D>();
	ARMoveInput(Raw.X, Raw.Y);
	// Lock-on, attacks and aiming start and stop without an input of their own here: re-check the sprint while moving.
	UpdateGroundSpeed();

	// Attack, parkour and hard-landing clips animate the whole body, so moving during them looks like sliding.
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag())
		|| (HardLandingMontage && GetMesh()->GetAnimInstance() && GetMesh()->GetAnimInstance()->Montage_IsPlaying(HardLandingMontage)))
	{
		return;
	}

	const FVector2D Input = Value.Get<FVector2D>();
	const FRotator YawRotation(0.f, GetControlRotation().Yaw, 0.f);

	AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X), Input.Y);
	AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y), Input.X);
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
		Crouch();
	}
}

void AARPlayerCharacter::OnAttackInput()
{
	// The attack clip is a standing swing: stand up for it. shortcut: the swing starts while the capsule grows; add a crouched attack clip if it looks wrong.
	if (bIsCrouched)
	{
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
	if (ThrowComponent->GetCount() > 0
		&& !AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		&& !AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()))
	{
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
}

void AARPlayerCharacter::ARThrowAt(float X, float Y, float Z)
{
	const FVector Target(X, Y, Z);
	ThrowComponent->SetPendingTarget(Target);
	if (AbilitySystemComponent->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_Throw.GetTag())))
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
	// The attack montage animates the whole body; a jump would cut it. A running vault or mantle is not interrupted either.
	if (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()))
	{
		return;
	}

	// Crouched: jump only stands up. Parkour is probed with the standing capsule, so it never starts crouched.
	if (bIsCrouched)
	{
		UnCrouch();
		ClearParkourBuffer();
		return;
	}

	// An obstacle in reach means parkour; otherwise it is a plain jump.
	if (TryParkour())
	{
		// Parkour turns the body itself, so the lock-on steps aside (the component also lets go when it sees the parkour tag).
		LockOn->Release();
		ClearParkourBuffer();
		return;
	}

	// A running character that pressed early keeps running: the press waits until it is at the distance the clip needs.
	if (ParkourBufferSeconds > 0.f && ShouldBufferParkour())
	{
		ParkourBufferEnd = GetWorld()->GetTimeSeconds() + ParkourBufferSeconds;
		GetWorldTimerManager().SetTimer(ParkourBufferTimer, this, &AARPlayerCharacter::ParkourBufferTick, 1.f / 120.f, true);
		return;
	}
	Jump();
}

bool AARPlayerCharacter::TryParkour()
{
	return AbilitySystemComponent->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_Parkour.GetTag()));
}

bool AARPlayerCharacter::ShouldBufferParkour() const
{
	for (const FGameplayAbilitySpec& Spec : AbilitySystemComponent->GetActivatableAbilities())
	{
		if (const UARGA_Parkour* Parkour = Cast<UARGA_Parkour>(Spec.GetPrimaryInstance()))
		{
			return Parkour->ShouldBufferJump();
		}
	}
	return false;
}

void AARPlayerCharacter::ParkourBufferTick()
{
	// Done when the time is up, something else took over, the parkour started, or there is nothing left to wait for (the wall
	// is gone or the character stopped: a standing character is walked up to the wall by the ability itself).
	if (GetWorld()->GetTimeSeconds() > ParkourBufferEnd
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Attacking.GetTag())
		|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag())
		|| TryParkour() || !ShouldBufferParkour())
	{
		ClearParkourBuffer();
	}
}

void AARPlayerCharacter::ClearParkourBuffer()
{
	GetWorldTimerManager().ClearTimer(ParkourBufferTimer);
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
