// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARCameraBoomComponent.h"

#include "Engine/World.h"

namespace
{
	/** A flick of the view would otherwise react to walls far from where it ends. */
	constexpr double MaxLookAheadDegrees = 45.0;
	constexpr int32 LookAheadSteps = 12;
	/** Hides the steps of the look-ahead. */
	constexpr float EaseInSeconds = 0.03f;
	/** A pillar closer to the camera than this (cm) would fill the view. */
	constexpr double MinThinObstacleDistance = 50.0;
	/** A walking body gets over steps and slopes. */
	constexpr double StepUpHeight = 45.0;
}

void UARCameraBoomComponent::UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime)
{
	Super::UpdateDesiredArmLocation(bDoTrace, bDoLocationLag, bDoRotationLag, DeltaTime);
	if (!bDoTrace)
	{
		LastArm = FVector::ZeroVector;
		BlockedSeconds = 0.f;
		bBehindThinObstacle = false;
	}
}

FVector UARCameraBoomComponent::BlendLocations(const FVector& DesiredArmLocation, const FVector& TraceHitLocation, bool bHitSomething, float DeltaTime)
{
	// Already this frame's origin: the engine updates it before the trace.
	const FVector Origin = PreviousArmOrigin;
	const FVector Arm = DesiredArmLocation - Origin;
	const double FullLength = Arm.Size();
	const double ClearLength = bHitSomething ? FVector::Dist(TraceHitLocation, Origin) : FullLength;

	// Only what a wall takes away is eased: an arm that grows by itself, like after aiming, is not held back.
	Length = LastArm.IsZero() ? FullLength : FMath::Min(Length + FMath::Max(FullLength - LastArm.Size(), 0.0), FullLength);
	const bool bThinObstacle = bHitSomething && IsThinObstacle(Origin, Arm);
	BlockedSeconds = bHitSomething ? BlockedSeconds + DeltaTime : 0.f;
	bBehindThinObstacle = bThinObstacle || (bBehindThinObstacle && bHitSomething && Length > ClearLength);

	const double AllowedLength = bThinObstacle && BlockedSeconds <= ThinObstacleSeconds ? FullLength : ClearLength;
	const double Target = FMath::Min(AllowedLength, GetLengthForWallsAhead(Arm, DeltaTime));
	FMath::CriticallyDampedSmoothing(Length, LengthRate, Target, 0.0, DeltaTime, Target < Length ? EaseInSeconds : WallEaseOutSeconds);
	const double MaxLength = bBehindThinObstacle ? FullLength : ClearLength;
	if (Length >= MaxLength)
	{
		Length = MaxLength;
		LengthRate = 0.0;
	}
	LastArm = Arm;
	LastView = PreviousDesiredRot.Quaternion();
	return Length < FullLength ? Origin + Arm.GetSafeNormal() * Length : DesiredArmLocation;
}

double UARCameraBoomComponent::GetLengthForWallsAhead(const FVector& Arm, float DeltaTime) const
{
	const double FullLength = Arm.Size();
	if (LastArm.IsZero() || DeltaTime <= 0.f)
	{
		return FullLength;
	}
	// Not the turn of the arm itself: the camera lag tilts it when the body speeds up or drops, and that ends by itself.
	FQuat Turn = PreviousDesiredRot.Quaternion() * LastView.Inverse();
	Turn.EnforceShortestArcWith(FQuat::Identity);
	FVector Axis;
	double Angle;
	Turn.ToAxisAndAngle(Axis, Angle);
	const double AngleAhead = FMath::Min(Angle / DeltaTime * WallLookAheadSeconds, FMath::DegreesToRadians(MaxLookAheadDegrees));
	const FVector MoveAhead = GetOwner() ? GetOwner()->GetVelocity() * WallLookAheadSeconds : FVector::ZeroVector;
	if (AngleAhead < UE_KINDA_SMALL_NUMBER && MoveAhead.IsNearlyZero(1.0))
	{
		return FullLength;
	}
	const double MoveShare = GetFreeShare(MoveAhead);
	double LengthAhead = FullLength;
	for (int32 Step = 1; Step <= LookAheadSteps; ++Step)
	{
		const double Share = static_cast<double>(Step) / LookAheadSteps;
		const FVector OriginAhead = PreviousArmOrigin + MoveAhead * FMath::Min(Share, MoveShare);
		const FVector ArmAhead = FQuat(Axis, AngleAhead * Share).RotateVector(Arm);
		FHitResult Hit;
		if (SweepProbe(OriginAhead, OriginAhead + ArmAhead, Hit) && !IsThinObstacle(OriginAhead, ArmAhead))
		{
			// The farther ahead the wall, the less of the way: most turns stop before they reach it.
			LengthAhead = FMath::Min(LengthAhead, FMath::Lerp<double>(Hit.Distance, FullLength, Share));
		}
	}
	return LengthAhead;
}

double UARCameraBoomComponent::GetFreeShare(const FVector& Way) const
{
	if (Way.IsNearlyZero(1.0))
	{
		return 1.0;
	}
	// The whole body, not the probe: a falling one would seem to sink into the floor, and an arm from down there hits everything.
	const FCollisionShape Body = FCollisionShape::MakeCapsule(GetOwner()->GetSimpleCollisionRadius(), GetOwner()->GetSimpleCollisionHalfHeight());
	const FVector Start = GetOwner()->GetActorLocation() + FVector(0.0, 0.0, Way.Z < -1.0 ? 0.0 : StepUpHeight);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARCameraBoomBody), false, GetOwner());
	FHitResult Hit;
	return GetWorld()->SweepSingleByChannel(Hit, Start, Start + Way, FQuat::Identity, ECC_Pawn, Body, Params) ? Hit.Time : 1.0;
}

bool UARCameraBoomComponent::IsThinObstacle(const FVector& Origin, const FVector& Arm) const
{
	if (ThinObstacleWidth <= 0.f)
	{
		return false;
	}
	// Moved sideways, not turned: a turned arm would miss wide things close to the body.
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Arm).GetSafeNormal() * (ThinObstacleWidth + ProbeSize * 2.f);
	FHitResult Hit;
	return !SweepProbe(Origin + Side, Origin + Side + Arm, Hit) && !SweepProbe(Origin - Side, Origin - Side + Arm, Hit)
		&& !SweepProbe(Origin + Arm, Origin + Arm - Arm.GetSafeNormal() * MinThinObstacleDistance, Hit);
}

bool UARCameraBoomComponent::SweepProbe(const FVector& Start, const FVector& End, FHitResult& Hit) const
{
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARCameraBoom), false, GetOwner());
	return GetWorld()->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, ProbeChannel, FCollisionShape::MakeSphere(ProbeSize), Params);
}
