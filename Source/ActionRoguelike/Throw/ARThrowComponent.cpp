// Copyright Epic Games, Inc. All Rights Reserved.

#include "Throw/ARThrowComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/ARThrow.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "Throw/ARThrowable.h"
#include "Throw/ARThrowShakes.h"
#include "Throw/ARThrowStyle.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// The engine sphere is 100 cm across.
	constexpr float DotScale = 0.06f;
	constexpr float LandingScale = 0.25f;

	UAnimInstance* FindAnimInstance(const AActor* Owner)
	{
		const ACharacter* Character = Cast<ACharacter>(Owner);
		return Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	}
}

UARThrowComponent::UARThrowComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	ReleaseShake = UARThrowReleaseShake::StaticClass();

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Succeeded())
	{
		PreviewMesh = Sphere.Object;
	}
	static ConstructorHelpers::FObjectFinder<USoundBase> Pull(TEXT("/Game/Audio/Throw/S_Throw_Pull.S_Throw_Pull"));
	static ConstructorHelpers::FObjectFinder<USoundBase> HoldLoop(TEXT("/Game/Audio/Throw/S_Throw_HoldLoop.S_Throw_HoldLoop"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Launch(TEXT("/Game/Audio/Throw/S_Throw_Launch.S_Throw_Launch"));
	PullSound = Pull.Object;
	HoldLoopSound = HoldLoop.Object;
	LaunchSound = Launch.Object;
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> Aura(TEXT("/Game/VFX/Throw/NS_Throw_HoldAura.NS_Throw_HoldAura"));
	HoldEffect = Aura.Object;
}

void UARThrowComponent::BeginPlay()
{
	Super::BeginPlay();

	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(HighlightTimer, this, &UARThrowComponent::UpdateHighlight, HighlightIntervalSeconds, true);
	}
	AActor* Owner = GetOwner();
	if (!Owner || !PreviewMesh)
	{
		return;
	}
	// World-space dots: the arc must not move with the owner's rotation.
	Preview = NewObject<UInstancedStaticMeshComponent>(Owner, TEXT("ThrowPreview"));
	Preview->SetStaticMesh(PreviewMesh);
	Preview->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Preview->SetCastShadow(false);
	Preview->SetUsingAbsoluteLocation(true);
	Preview->SetUsingAbsoluteRotation(true);
	Preview->SetUsingAbsoluteScale(true);
	Preview->SetupAttachment(Owner->GetRootComponent());
	Preview->RegisterComponent();
	Preview->SetWorldTransform(FTransform::Identity);
}

void UARThrowComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HighlightTimer);
	}
	SetHighlighted(nullptr);
	Super::EndPlay(EndPlayReason);
}

AARThrowable* UARThrowComponent::FindGrabTarget() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	UWorld* World = GetWorld();
	if (!Pawn || !World)
	{
		return nullptr;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	if (const AController* Controller = Pawn->GetController())
	{
		Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
	}
	else
	{
		Pawn->GetActorEyesViewPoint(ViewLocation, ViewRotation);
	}
	const FVector Eye = Pawn->GetPawnViewLocation();
	const double RangeSq = FMath::Square(static_cast<double>(PullRange));
	AARThrowable* Best = nullptr;
	double BestScore = TNumericLimits<double>::Max();
	for (TActorIterator<AARThrowable> It(World); It; ++It)
	{
		if (!It->IsResting() || FVector::DistSquared(It->GetActorLocation(), Pawn->GetActorLocation()) > RangeSq)
		{
			continue;
		}
		const double Score = ARThrow::GrabScore(ViewLocation, ViewRotation.Vector(), Pawn->GetActorLocation(), It->GetActorLocation(), GrabDegreesPerMeter);
		if (Score >= BestScore)
		{
			continue;
		}
		// Nothing is pulled through a wall.
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ARThrowPull), false, Pawn);
		Params.AddIgnoredActor(*It);
		if (!World->LineTraceTestByChannel(Eye, It->GetActorLocation(), ECC_Visibility, Params))
		{
			Best = *It;
			BestScore = Score;
		}
	}
	return Best;
}

void UARThrowComponent::UpdateHighlight()
{
	SetHighlighted(Held || bAiming ? nullptr : FindGrabTarget());
}

void UARThrowComponent::SetHighlighted(AARThrowable* Prop)
{
	if (Highlighted.Get() == Prop)
	{
		return;
	}
	if (AARThrowable* Old = Highlighted.Get())
	{
		Old->SetHighlighted(false);
	}
	Highlighted = Prop;
	if (Prop)
	{
		Prop->SetHighlighted(true);
	}
}

bool UARThrowComponent::GrabTarget()
{
	if (Held)
	{
		return true;
	}
	APawn* Pawn = Cast<APawn>(GetOwner());
	AARThrowable* Best = FindGrabTarget();
	if (!Pawn || !Best || !Best->Grab(Pawn))
	{
		return false;
	}
	SetHighlighted(nullptr);
	Held = Best;
	PullFrom = Best->GetActorLocation();
	PullSeconds = 0.f;
	PullRate = 1.f;
	PullDuration = FMath::Clamp(static_cast<float>(FVector::Dist(PullFrom, Pawn->GetActorLocation())) / PullSpeed, MinPullSeconds, MaxPullSeconds);
	HoverSeconds = 0.f;
	HeldSeconds = 0.f;
	HeldRestRotation = Best->GetActorRotation();
	WindupSeconds = -1.f;
	UGameplayStatics::PlaySoundAtLocation(this, PullSound, PullFrom, 1.f, FMath::FRandRange(0.92f, 1.08f));
	if (HoldLoopSound)
	{
		HoldAudio = UGameplayStatics::SpawnSoundAttached(HoldLoopSound, Best->GetRootComponent());
		if (HoldAudio)
		{
			HoldAudio->FadeIn(0.6f, HoldLoopVolume);
		}
	}
	HoldFx = UNiagaraFunctionLibrary::SpawnSystemAttached(HoldEffect, Best->GetRootComponent(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
		EAttachLocation::KeepRelativeOffset, true);
	UpdateTickEnabled();
	return true;
}

void UARThrowComponent::BeginWindup(float SecondsToRelease)
{
	if (Held && SecondsToRelease > 0.f)
	{
		WindupFrom = Held->GetActorLocation();
		WindupSeconds = 0.f;
		WindupDuration = SecondsToRelease;
		// Released mid-pull: the rest of the pull speeds up, at most twice (faster reads as a jump), and the throw leaves from
		// wherever the prop then is (Throw).
		const float PullLeft = PullDuration - PullSeconds;
		PullRate = FMath::Clamp(PullLeft / (SecondsToRelease * 0.8f), 1.f, 2.f);
	}
}

void UARThrowComponent::UpdateHeld(float DeltaTime)
{
	const FVector Hover = GetHoverLocation();
	HeldSeconds += DeltaTime;
	// A throw begun mid-pull lets the pull finish its path, sped up (BeginWindup) to end at the release point in time.
	if (PullSeconds < PullDuration)
	{
		PullSeconds = FMath::Min(PullSeconds + DeltaTime * PullRate, PullDuration);
		Held->SetActorLocation(ARThrow::PullPoint(PullFrom, Hover, PullSeconds / PullDuration, PullLiftCm, PullOvershootCm));
		// A windup begun mid-pull starts from where the pull ends, not from where the prop was when it began.
		WindupFrom = Held->GetActorLocation();
	}
	else if (WindupSeconds >= 0.f)
	{
		WindupSeconds += DeltaTime;
		const double T = WindupSeconds / WindupDuration;
		const AActor* Owner = GetOwner();
		const FVector Back = Owner ? -Owner->GetActorForwardVector() * (WindupPullCm * ARThrow::WindupPull(T)) : FVector::ZeroVector;
		// From wherever the hover left it, caught up by the time it is fully back.
		const double Catch = FMath::SmoothStep(0.0, 1.0, FMath::Min(T / ARThrow::WindupBackShare, 1.0));
		Held->SetActorLocation(FMath::Lerp(WindupFrom, Hover + Back, Catch));
	}
	else
	{
		HoverSeconds += DeltaTime;
		// The drift fades in, so the prop does not jump off the point the pull left it on.
		const double FadeIn = FMath::Min(HoverSeconds / 0.5, 1.0);
		const FVector Target = Hover + ARThrow::HoverDrift(HoverSeconds, HoverDriftCm) * FadeIn;
		Held->SetActorLocation(FMath::VInterpTo(Held->GetActorLocation(), Target, DeltaTime, PullInterpSpeed));
	}
	const double Tau = 2.0 * UE_DOUBLE_PI;
	Held->SetActorRotation(HeldRestRotation + FRotator(HoverTiltDegrees * FMath::Sin(HeldSeconds * 0.37 * Tau),
		HoverSpinDegreesPerSecond * HeldSeconds, HoverTiltDegrees * FMath::Sin(HeldSeconds * 0.29 * Tau + 0.8)));
}

void UARThrowComponent::StopHoldEffects()
{
	if (HoldAudio)
	{
		HoldAudio->FadeOut(0.15f, 0.f);
		HoldAudio = nullptr;
	}
	if (HoldFx)
	{
		// Lets the live wisps fade out instead of popping.
		HoldFx->Deactivate();
		HoldFx = nullptr;
	}
}
void UARThrowComponent::DropHeld()
{
	if (Held)
	{
		StopHoldEffects();
		Held->Drop();
		Held = nullptr;
		UpdateTickEnabled();
	}
}

void UARThrowComponent::StartAim()
{
	bAiming = true;
	UpdateTickEnabled();
	const AActor* Owner = GetOwner();
	bStandingHold = GetStyle()->HoldStandingMontage && IsStandingStill(Owner, StandingMaxSpeed);
	StandingHoldYaw = Owner ? Owner->GetActorRotation().Yaw : 0.0;
	PlayHold(GetHoldMontage(GetStyle()->HoldStartMontage != nullptr));
}

UAnimMontage* UARThrowComponent::GetHoldMontage(bool bStart) const
{
	const UARThrowStyle* Current = GetStyle();
	if (bStart)
	{
		return bStandingHold && Current->HoldStartStandingMontage ? Current->HoldStartStandingMontage.Get() : Current->HoldStartMontage.Get();
	}
	return bStandingHold ? Current->HoldStandingMontage.Get() : Current->HoldMontage.Get();
}

bool UARThrowComponent::IsStandingStill(const AActor* Owner, float MaxSpeed)
{
	const ACharacter* Character = Cast<ACharacter>(Owner);
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	return Movement && Movement->IsMovingOnGround() && !Character->bIsCrouched && Movement->GetCurrentAcceleration().IsNearlyZero()
		&& Movement->Velocity.SizeSquared2D() <= FMath::Square(MaxSpeed);
}

void UARThrowComponent::PlayHold(UAnimMontage* Montage, float Position)
{
	UAnimInstance* Anim = FindAnimInstance(GetOwner());
	// A hand-over starts mid-clip with no blend in, and leaves the outgoing montage alone: stopping the group again would cut its
	// blend out to this blend in (FAnimMontageInstance::Stop shortens a running blend out).
	const float Played = !Anim || !Montage ? 0.f
		: Position > 0.f ? Anim->Montage_PlayWithBlendSettings(Montage, FMontageBlendSettings(0.f), 1.f, EMontagePlayReturnType::MontageLength, Position, false)
		: Anim->Montage_Play(Montage);
	if (Played <= 0.f)
	{
		return;
	}
	PlayingHold = Montage;
	if (Montage == GetStyle()->HoldMontage || Montage == GetStyle()->HoldStandingMontage)
	{
		const FName Section = Montage->GetSectionName(0);
		Anim->Montage_SetNextSection(Section, Section, Montage);
		return;
	}
	FOnMontageBlendingOutStarted StartEnding = FOnMontageBlendingOutStarted::CreateUObject(this, &UARThrowComponent::OnHoldStartBlendingOut);
	Anim->Montage_SetBlendingOutDelegate(StartEnding, Montage);
}

void UARThrowComponent::OnHoldStartBlendingOut(UAnimMontage* Montage, bool bInterrupted)
{
	// Interrupted means the aim ended or a throw took the slot: the hold must not come back.
	if (!bInterrupted && bAiming && Montage == PlayingHold)
	{
		PlayHold(GetHoldMontage(false));
	}
}

void UARThrowComponent::UpdateStandingHold()
{
	const AActor* Owner = GetOwner();
	if (!Owner || ARThrow::KeepsStandingPose(IsStandingStill(Owner, StandingMaxSpeed), StandingHoldYaw, Owner->GetActorRotation().Yaw,
		StandingTurnToleranceDegrees))
	{
		return;
	}
	bStandingHold = false;
	UAnimInstance* Anim = FindAnimInstance(Owner);
	UAnimMontage* Standing = PlayingHold;
	if (Anim && Standing && !Anim->Montage_IsActive(Standing))
	{
		// Something else (an attack) took the slot: the hold must not come back over it.
		PlayingHold = nullptr;
		return;
	}
	UAnimMontage* UpperBody = GetStyle()->GetUpperBodyFor(Standing);
	// An upper-body start still playing needs nothing: the loop after it reads bStandingHold.
	if (!Anim || !UpperBody)
	{
		return;
	}
	const float Position = Anim->Montage_GetPosition(Standing);
	PlayingHold = nullptr;
	Anim->Montage_Stop(LegsBlendOutSeconds, Standing);
	PlayHold(UpperBody, FMath::Max(Position, KINDA_SMALL_NUMBER));
}

void UARThrowComponent::StopAim()
{
	if (bAiming)
	{
		bLastAimStanding = bStandingHold;
	}
	bAiming = false;
	bStandingHold = false;
	UpdateTickEnabled();
	if (Preview)
	{
		Preview->ClearInstances();
	}
	if (PlayingHold)
	{
		if (UAnimInstance* Anim = FindAnimInstance(GetOwner()))
		{
			Anim->Montage_Stop(PlayingHold->GetDefaultBlendOutTime(), PlayingHold);
		}
		PlayingHold = nullptr;
	}
}

void UARThrowComponent::UpdateTickEnabled()
{
	SetComponentTickEnabled(bAiming || Held);
}

FVector UARThrowComponent::OffsetInReach(const FVector& Offset) const
{
	const AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();
	if (!Owner)
	{
		return FVector::ZeroVector;
	}
	const FVector Point = Owner->GetActorTransform().TransformPosition(Offset + FVector(Held ? Held->GetCollisionRadius() : 0.f, 0.f, 0.f));
	// A held prop has no collision: a far hold point would otherwise park it inside a wall and launch it from there.
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ARThrowReach), false, Owner);
	Params.AddIgnoredActor(Held);
	const FCollisionShape Shape = FCollisionShape::MakeSphere(Held ? Held->GetCollisionRadius() : 5.f);
	return World && World->SweepSingleByChannel(Hit, Owner->GetActorLocation(), Point, FQuat::Identity, ECC_WorldDynamic, Shape, Params)
		? Hit.Location : Point;
}

FVector UARThrowComponent::GetReleaseLocation() const
{
	return OffsetInReach(GetStyle()->ReleaseOffset);
}

FVector UARThrowComponent::GetHoverLocation() const
{
	return bAiming ? OffsetInReach(GetStyle()->HoldOffset) : GetReleaseLocation();
}

const UARThrowStyle* UARThrowComponent::GetStyle() const
{
	return Style ? Style.Get() : GetDefault<UARThrowStyle>();
}

FVector UARThrowComponent::GetLaunchVelocity(const FVector& Target) const
{
	const UWorld* World = GetWorld();
	return ARThrow::LaunchToward(GetReleaseLocation(), Target, ThrowSpeed, (World ? World->GetGravityZ() : -980.0) * FlightGravityScale);
}

FVector UARThrowComponent::GetAimTarget() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	const UWorld* World = GetWorld();
	if (!Controller || !World)
	{
		return GetReleaseLocation() + (GetOwner() ? GetOwner()->GetActorForwardVector() : FVector::ForwardVector) * AimTraceDistance;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector End = ViewLocation + ViewRotation.Vector() * AimTraceDistance;

	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ARThrowAim), false, GetOwner());
	Params.AddIgnoredActor(Held);
	if (!World->LineTraceSingleByChannel(Hit, ViewLocation, End, ECC_Visibility, Params))
	{
		return End;
	}
	// The prop's flight sphere touches a surface while its centre is still one radius off it: aim the centre there, so the side
	// of the prop, not a point short of it, meets the spot under the reticle.
	return Hit.ImpactPoint + Hit.ImpactNormal * (Held ? Held->GetCollisionRadius() : 0.f);
}

AARThrowable* UARThrowComponent::Throw(const FVector& Target)
{
	AARThrowable* Thrown = Held;
	if (!Thrown)
	{
		return nullptr;
	}
	// From where the prop is: a throw released mid-pull leaves from there instead of jumping to the hand. Normally the windup has
	// brought it to the release point by now.
	const FVector Start = Thrown->GetActorLocation();
	const UWorld* World = GetWorld();
	const FVector Velocity = ARThrow::LaunchToward(Start, Target, ThrowSpeed, (World ? World->GetGravityZ() : -980.0) * FlightGravityScale);
	Held = nullptr;
	WindupSeconds = -1.f;
	UpdateTickEnabled();
	Thrown->Launch(Velocity, FlightGravityScale);
	StopHoldEffects();
	UGameplayStatics::PlaySoundAtLocation(this, LaunchSound, Start, 1.f, FMath::FRandRange(0.92f, 1.08f));
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr; Controller && ReleaseShake)
	{
		Controller->ClientStartCameraShake(ReleaseShake);
	}
	return Thrown;
}

void UARThrowComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (Held)
	{
		UpdateHeld(DeltaTime);
	}
	if (bAiming)
	{
		UpdatePreview();
		if (bStandingHold)
		{
			UpdateStandingHold();
		}
	}
}

void UARThrowComponent::UpdatePreview()
{
	const UWorld* World = GetWorld();
	if (!Preview || !World)
	{
		return;
	}

	const FVector Start = GetReleaseLocation();
	const FVector Velocity = GetLaunchVelocity(GetAimTarget());
	const int32 Steps = FMath::CeilToInt(PreviewSeconds / PreviewStepSeconds);

	// The prop's flight sweeps its sphere against WorldDynamic-blocking geometry (BlockAllDynamic); the preview sweeps the same.
	const FCollisionShape Shape = FCollisionShape::MakeSphere(Held ? Held->GetCollisionRadius() : 5.f);

	Preview->ClearInstances();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ARThrowPreview), false, GetOwner());
	Params.AddIgnoredActor(Held);
	FVector Prev = Start;
	for (int32 Index = 1; Index <= Steps; ++Index)
	{
		const FVector Point = ARThrow::PointAt(Start, Velocity, World->GetGravityZ() * FlightGravityScale, Index * PreviewStepSeconds);
		FHitResult Hit;
		if (World->SweepSingleByChannel(Hit, Prev, Point, FQuat::Identity, ECC_WorldDynamic, Shape, Params))
		{
			Preview->AddInstance(FTransform(FQuat::Identity, Hit.ImpactPoint, FVector(LandingScale)), true);
			return;
		}
		Preview->AddInstance(FTransform(FQuat::Identity, Point, FVector(DotScale)), true);
		Prev = Point;
	}
}
