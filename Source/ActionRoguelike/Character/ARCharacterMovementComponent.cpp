// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARCharacterMovementComponent.h"

#include "Components/CapsuleComponent.h"
#include "Core/ARMovement.h"
#include "Core/ARParkour.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<bool> CVarWallPushFilter(TEXT("ar.Movement.WallPushFilter"), true,
		TEXT("Takes the push into a touched wall out of the GASP pawn's input (0 = off, for A/B measurements)."));
	TAutoConsoleVariable<bool> CVarWallApproachBrake(TEXT("ar.Movement.WallApproachBrake"), true,
		TEXT("Slows the GASP pawn running straight at a wall so it stops at it (0 = off, for A/B measurements)."));
}

UARCharacterMovementComponent::UARCharacterMovementComponent()
{
	// The GASP constructor retunes these (acceleration 800, braking 1500, friction 5, ...). A Blueprint stores only what differs from
	// the defaults, so every value left alone there would silently become the GASP one: put the engine defaults back.
	const UCharacterMovementComponent* Engine = GetDefault<UCharacterMovementComponent>();
	bRunPhysicsWithNoController = Engine->bRunPhysicsWithNoController;
	bNetworkAlwaysReplicateTransformUpdateTimestamp = Engine->bNetworkAlwaysReplicateTransformUpdateTimestamp;
	RotationRate = Engine->RotationRate;
	BrakingFrictionFactor = Engine->BrakingFrictionFactor;
	BrakingFriction = Engine->BrakingFriction;
	BrakingDecelerationWalking = Engine->BrakingDecelerationWalking;
	GroundFriction = Engine->GroundFriction;
	MinAnalogWalkSpeed = Engine->MinAnalogWalkSpeed;
	MaxWalkSpeed = Engine->MaxWalkSpeed;
	MaxAcceleration = Engine->MaxAcceleration;
	PerchRadiusThreshold = Engine->PerchRadiusThreshold;
	bUseFlatBaseForFloorChecks = Engine->bUseFlatBaseForFloorChecks;
	bUseSeparateBrakingFriction = Engine->bUseSeparateBrakingFriction;
	// Not the engine default: a crouched character stopped at a ledge, perched with half its body over the drop.
	bCanWalkOffLedgesWhenCrouching = true;
	NavAgentProps.bCanCrouch = Engine->GetNavAgentPropertiesRef().bCanCrouch;
	NavMovementProperties.bUseAccelerationForPaths = Engine->UseAccelerationForPathFollowing();
	SetCrouchedHalfHeight(Engine->GetCrouchedHalfHeight());
}

float UARCharacterMovementComponent::GetMaxSpeed() const
{
	float Speed = Super::GetMaxSpeed();
	if (IsMovingOnGround())
	{
		Speed = WalkSpeedCap > 0.f ? FMath::Min(Speed, WalkSpeedCap) : Speed;
		Speed = CappedStance.IsValid() && StanceMode == CappedStance ? FMath::Min(Speed, StanceSpeedCap) : Speed;
		Speed = WallApproachCap >= 0.f ? FMath::Min(Speed, WallApproachCap) : Speed;
		Speed = BrakeCap >= 0.f ? FMath::Min(Speed, BrakeCap) : Speed;
	}
	return Speed;
}

void UARCharacterMovementComponent::BrakeOver(float LeftCm, float EndSpeed)
{
	BrakeCap = FMath::Max(EndSpeed, ARMovement::StopSpeedCap(LeftCm, ARMovement::WallStopDeceleration));
	// Set directly, as in UpdateWallApproachCap: the engine's over-speed braking has its own strength.
	Velocity = Velocity.GetClampedToMaxSize2D(BrakeCap);
}

void UARCharacterMovementComponent::UpdateWallApproachCap()
{
	WallApproachCap = -1.f;
	const FVector Velocity2D(Velocity.X, Velocity.Y, 0.0);
	const float Speed = Velocity2D.Size();
	const bool bSliding = SlidePhase != EARSlidePhase::None;
	if (!CVarWallApproachBrake.GetValueOnGameThread() || Speed < 1.f || (!bSliding && Acceleration.IsNearlyZero()) || !CharacterOwner)
	{
		return;
	}
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	// Along the input, not the velocity: braking turns the velocity along the wall, and a search along it would lose the wall.
	// A slide glides on without input, so it follows its velocity.
	const FVector Direction = bSliding ? Velocity2D / Speed : Acceleration.GetSafeNormal2D();
	const float Decel = FMath::Max(ARMovement::WallStopDeceleration, FMath::Square(Super::GetMaxSpeed()) / (2.f * ARParkour::TallMantleMinWallDistance));
	const float Reach = Radius + (bSliding ? ARMovement::SlideFootReachCm : 0.f) + Speed * Speed / (2.f * ARMovement::WallStopDeceleration)
		+ ARMovement::WallStopMarginCm + 10.f;
	const FVector Center = UpdatedComponent->GetComponentLocation();
	// The capsule's own channel and ignore list: only what would stop the capsule counts as a wall.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ARWallApproach), false, CharacterOwner);
	FCollisionResponseParams Response;
	InitCollisionParams(Params, Response);
	const ECollisionChannel Channel = UpdatedComponent->GetCollisionObjectType();
	auto Trace = [&](float Z, FHitResult& Hit)
	{
		const FVector Start(Center.X, Center.Y, Z);
		return GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Direction * Reach, Channel, Params, Response) && FMath::Abs(Hit.ImpactNormal.Z) < 0.3f;
	};
	FHitResult Wall;
	if (!Trace(Center.Z + 0.4f * Capsule->GetScaledCapsuleHalfHeight(), Wall))
	{
		return;
	}
	const FVector Normal = Wall.ImpactNormal.GetSafeNormal2D();
	if (bSliding)
	{
		// The legs reach ahead of the capsule: braking for the capsule would run them into the wall and stop the body dead there.
		const float Closing = static_cast<float>(-FVector::DotProduct(Velocity2D, Normal));
		const float ClosingCap = ARMovement::SlideWallSpeedCap(static_cast<float>(FVector::DotProduct(Center - Wall.ImpactPoint, Normal)) - Radius);
		if (Closing > ClosingCap)
		{
			Velocity += Normal * (Closing - ClosingCap);
		}
		return;
	}
	// Only a push the wall filter keeps ends at the wall; a slanting one slides along it.
	if (FVector::DotProduct(Acceleration, Normal) >= 0.0 || !ARMovement::WithoutPushIntoWall(Acceleration, Normal).Equals(Acceleration))
	{
		return;
	}
	FHitResult Above;
	const float FloorZ = Center.Z - Capsule->GetScaledCapsuleHalfHeight();
	const bool bClimbable = !Trace(FloorZ + ARMoveNeeds::Climb.MaxHeight + 5.f, Above);
	const float Gap = static_cast<float>(FVector::DotProduct(Center - Wall.ImpactPoint, Normal)) - Radius;
	if (Gap <= ARMovement::WallStopMarginCm + 1.f)
	{
		// Arrived: a kept push ends braced at the wall. What is left of the run along it would slide the stop pose sideways, and the
		// locomotion warping turns the legs after that slide.
		WallApproachCap = 0.f;
		Velocity.X = 0.0;
		Velocity.Y = 0.0;
		return;
	}
	// Only the speed into the wall brakes: a slanting run keeps its speed along the wall.
	const float ClosingCap = ARMovement::StopSpeedCap(Gap, bClimbable ? Decel : ARMovement::WallStopDeceleration);
	const float Closing = static_cast<float>(-FVector::DotProduct(Velocity2D, Normal));
	const float AlongSquared = FMath::Max(Speed * Speed - Closing * Closing, 0.f);
	WallApproachCap = FMath::Sqrt(FMath::Square(ClosingCap) + AlongSquared);
	if (Closing > ClosingCap)
	{
		// The engine's over-speed braking has its own strength: the profile is kept by setting the speed itself.
		Velocity += Normal * (Closing - ClosingCap);
	}
}

void UARCharacterMovementComponent::SetSlidePhase(EARSlidePhase Phase, float DecelerationCmPerSecondSquared)
{
	const bool bHadSlideBraking = SlideDeceleration > 0.f;
	SlidePhase = Phase;
	SlideDeceleration = Phase == EARSlidePhase::None ? 0.f : FMath::Max(0.f, DecelerationCmPerSecondSquared);
	const bool bUseSlideBraking = SlideDeceleration > 0.f;
	if (bUseSlideBraking == bHadSlideBraking)
	{
		return;
	}
	if (bUseSlideBraking)
	{
		bSeparateBrakingFrictionBeforeSlide = bUseSeparateBrakingFriction;
		BrakingFrictionBeforeSlide = BrakingFriction;
	}
	// Ground friction brakes in proportion to the speed and would stop the glide within a few steps.
	bUseSeparateBrakingFriction = bUseSlideBraking || bSeparateBrakingFrictionBeforeSlide;
	BrakingFriction = bUseSlideBraking ? 0.f : BrakingFrictionBeforeSlide;
}

bool UARCharacterMovementComponent::IsWedged() const
{
	return IsFalling() && WedgedSeconds >= ARMovement::WedgedMinSeconds;
}

void UARCharacterMovementComponent::LeaveWedge()
{
	if (IsWedged())
	{
		// The engine lets no falling body jump.
		SetMovementMode(MOVE_Walking);
		bLeavesWedge = true;
	}
}

FVector UARCharacterMovementComponent::GetAirControl(float DeltaTime, float TickAirControl, const FVector& FallAcceleration)
{
	return Super::GetAirControl(DeltaTime, bLeavesWedge ? 1.f : TickAirControl, FallAcceleration);
}

void UARCharacterMovementComponent::CopyMovementSettings(const FGameplayTag& FromStance, const FGameplayTag& ToStance)
{
	if (const FGaitSettings* Settings = MovementSettings.Find(FromStance))
	{
		SetMovementSettings(ToStance, FGaitSettings(*Settings));
	}
}

float UARCharacterMovementComponent::GetMaxBrakingDeceleration() const
{
	return SlideDeceleration > 0.f ? SlideDeceleration : Super::GetMaxBrakingDeceleration();
}

FVector UARCharacterMovementComponent::ConstrainInputAcceleration(const FVector& InputAcceleration) const
{
	const FVector Input = Super::ConstrainInputAcceleration(InputAcceleration);
	if (!bGaspLocomotion || !CVarWallPushFilter.GetValueOnGameThread() || !IsMovingOnGround() || Input.IsNearlyZero() || !UpdatedComponent || !CharacterOwner)
	{
		return Input;
	}
	// The capsule stops at a wall but a held push keeps motion matching on a run that goes nowhere, and the body turns and leans into it.
	constexpr float ContactCm = 5.f;
	const FVector Start = UpdatedComponent->GetComponentLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ARWallContact), false, CharacterOwner);
	FCollisionResponseParams ResponseParams;
	InitCollisionParams(Params, ResponseParams);
	FHitResult Hit;
	const bool bHit = GetWorld()->SweepSingleByChannel(Hit, Start, Start + Input.GetSafeNormal2D() * ContactCm, UpdatedComponent->GetComponentQuat(),
		UpdatedComponent->GetCollisionObjectType(), GetPawnCapsuleCollisionShape(SHRINK_None), Params, ResponseParams);
	const float StepTop = Start.Z - CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + MaxStepHeight;
	if (!bHit || Hit.bStartPenetrating || IsWalkable(Hit) || Hit.ImpactPoint.Z <= StepTop)
	{
		return Input;
	}
	// Standing at the wall, a push near straight in braces on it: the camera-relative input would otherwise turn the body along the wall
	// at every small camera turn (GASP turns the capsule to the input at once).
	if (Velocity.Size2D() < ARMovement::BraceMaxSpeed)
	{
		const FVector Braced = ARMovement::BraceIntoWall(Input, Hit.Normal);
		if (!Braced.Equals(Input))
		{
			return Braced;
		}
	}
	return ARMovement::WithoutPushIntoWall(Input, Hit.Normal);
}

// With GASP locomotion off each override skips the GASP level on purpose: that level overwrites RotationRate (mode change), MaxWalkSpeed
// (every walking step) and the rotation flags.

void UARCharacterMovementComponent::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
	bLeavesWedge &= IsFalling();
	if (bGaspLocomotion)
	{
		Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
		return;
	}
	UCharacterMovementComponent::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
}

void UARCharacterMovementComponent::PhysWalking(float DeltaTime, int32 Iterations)
{
	if (bGaspLocomotion)
	{
		UpdateWallApproachCap();
		Super::PhysWalking(DeltaTime, Iterations);
	}
	else
	{
		UCharacterMovementComponent::PhysWalking(DeltaTime, Iterations);
	}
	BrakeCap = -1.f;
}

void UARCharacterMovementComponent::PhysNavWalking(float DeltaTime, int32 Iterations)
{
	if (bGaspLocomotion)
	{
		Super::PhysNavWalking(DeltaTime, Iterations);
		return;
	}
	UCharacterMovementComponent::PhysNavWalking(DeltaTime, Iterations);
}

void UARCharacterMovementComponent::PhysFalling(float DeltaTime, int32 Iterations)
{
	Super::PhysFalling(DeltaTime, Iterations);
	// By the height alone: the engine pushes a stuck body along the gap.
	const double Height = UpdatedComponent->GetComponentLocation().Z;
	const bool bHeld = FMath::Abs(Height - WedgedHeight) <= ARMovement::WedgedMaxDropCm;
	WedgedSeconds = bHeld ? WedgedSeconds + DeltaTime : 0.f;
	WedgedHeight = bHeld ? WedgedHeight : Height;
}

void UARCharacterMovementComponent::UpdateRotationMode()
{
	if (bGaspLocomotion)
	{
		Super::UpdateRotationMode();
	}
}
