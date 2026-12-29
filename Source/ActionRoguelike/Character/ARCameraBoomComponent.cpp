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
}

void UARCameraBoomComponent::UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime)
{
	Super::UpdateDesiredArmLocation(bDoTrace, bDoLocationLag, bDoRotationLag, DeltaTime);
	if (!bDoTrace)
	{
		LastArm = FVector::ZeroVector;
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
	const double Target = FMath::Min(ClearLength, GetLengthForWallsAhead(Arm, DeltaTime));
	FMath::CriticallyDampedSmoothing(Length, LengthRate, Target, 0.0, DeltaTime, Target < Length ? EaseInSeconds : WallEaseOutSeconds);
	if (Length >= ClearLength)
	{
		Length = ClearLength;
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
	if (AngleAhead < UE_KINDA_SMALL_NUMBER)
	{
		return FullLength;
	}
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARCameraBoomAhead), false, GetOwner());
	const FCollisionShape Probe = FCollisionShape::MakeSphere(ProbeSize);
	double LengthAhead = FullLength;
	for (int32 Step = 1; Step <= LookAheadSteps; ++Step)
	{
		const double Share = static_cast<double>(Step) / LookAheadSteps;
		const FVector ArmAhead = FQuat(Axis, AngleAhead * Share).RotateVector(Arm);
		FHitResult Hit;
		if (GetWorld()->SweepSingleByChannel(Hit, PreviousArmOrigin, PreviousArmOrigin + ArmAhead, FQuat::Identity, ProbeChannel, Probe, Params))
		{
			// The farther ahead the wall, the less of the way: most turns stop before they reach it.
			LengthAhead = FMath::Min(LengthAhead, FMath::Lerp<double>(Hit.Distance, FullLength, Share));
		}
	}
	return LengthAhead;
}
