// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARCatchWarp.h"

#include "Core/ARCatch.h"
#include "MotionWarpingAdapter.h"
#include "MotionWarpingComponent.h"

UARCatchWarp* UARCatchWarp::Add(UMotionWarpingComponent& Warping, const UAnimSequenceBase& Animation, float StartTime, float EndTime, FName TargetName,
	const FVector& Velocity, float Seconds)
{
	UARCatchWarp* Warp = NewObject<UARCatchWarp>(&Warping);
	Warp->Animation = &Animation;
	Warp->StartTime = StartTime;
	Warp->EndTime = EndTime;
	Warp->WarpTargetName = TargetName;
	Warp->bIgnoreZAxis = false;
	Warp->bWarpRotation = false;
	Warp->Velocity = Velocity;
	Warp->Seconds = Seconds;
	Warping.AddModifier(Warp);
	return Warp;
}

FTransform UARCatchWarp::ProcessRootMotion(const FTransform& InRootMotion, float DeltaSeconds)
{
	FTransform Warped = Super::ProcessRootMotion(InRootMotion, DeltaSeconds);
	const UMotionWarpingBaseAdapter* Body = GetOwnerAdapter();
	if (!Body)
	{
		return Warped;
	}
	const auto RootMotion = [this](float From, float To)
	{
		return UMotionWarpingUtilities::ExtractRootMotionFromAnimation(Animation.Get(), From, To).GetTranslation();
	};
	constexpr float EndSpeedSeconds = 1.f / 30.f;
	const FQuat ToWorld = Body->GetCurrentRotation() * Body->GetBaseVisualRotationOffset();
	const FVector EndVelocity = ToWorld.RotateVector(RootMotion(EndTime, EndTime + EndSpeedSeconds)) / EndSpeedSeconds;
	const FVector From = StartTransform.GetLocation();
	const FVector To = GetTargetLocation();
	const double Share = (CurrentPosition - ActualStartTime) / FMath::Max(EndTime - ActualStartTime, UE_KINDA_SMALL_NUMBER);
	const FVector Next = ARCatch::Position(From, ARCatch::Carried(To - From, Velocity, Seconds), To, EndVelocity, Seconds, Share);
	const FVector PastEnd = CurrentPosition > EndTime ? RootMotion(EndTime, CurrentPosition) : FVector::ZeroVector;
	Warped.SetTranslation(ToWorld.UnrotateVector(Next - Body->GetVisualRootLocation()) + PastEnd);
	return Warped;
}
