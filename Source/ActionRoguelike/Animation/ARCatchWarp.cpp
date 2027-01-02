// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARCatchWarp.h"

#include "Core/ARCatch.h"
#include "MotionWarpingAdapter.h"
#include "MotionWarpingComponent.h"

UARCatchWarp* UARCatchWarp::Add(UMotionWarpingComponent& Warping, const UAnimSequenceBase& Animation, float StartTime, float EndTime, FName TargetName,
	const FVector& Velocity, float Seconds)
{
	UARCatchWarp* Warp = NewObject<UARCatchWarp>(&Warping);
	Warp->Velocity = Velocity;
	Warp->Seconds = Seconds;
	Warp->Warp(Warping, Animation, StartTime, EndTime, TargetName);
	return Warp;
}

void UARCatchWarp::Warp(UMotionWarpingComponent& Warping, const UAnimSequenceBase& InAnimation, float InStartTime, float InEndTime, FName TargetName)
{
	Animation = &InAnimation;
	StartTime = InStartTime;
	EndTime = InEndTime;
	WarpTargetName = TargetName;
	bIgnoreZAxis = false;
	bWarpRotation = false;
	Warping.AddModifier(this);
}

FVector UARCatchWarp::GetPosition(const FVector& From, const FVector& To, const FVector& EndVelocity, double Share) const
{
	return ARCatch::Position(From, ARCatch::Carried(To - From, Velocity, Seconds), To, EndVelocity, Seconds, Share);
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
	if (CurrentPosition <= ActualStartTime)
	{
		// This frame still belongs to the clip before: without its motion the body would stop.
		StartTransform.AddToTranslation(ToWorld.RotateVector(Warped.GetTranslation()));
		return Warped;
	}
	const FVector EndVelocity = ToWorld.RotateVector(RootMotion(EndTime, EndTime + EndSpeedSeconds)) / EndSpeedSeconds;
	const double Share = (CurrentPosition - ActualStartTime) / FMath::Max(EndTime - ActualStartTime, UE_KINDA_SMALL_NUMBER);
	const FVector Next = GetPosition(StartTransform.GetLocation(), GetTargetLocation(), EndVelocity, Share);
	const FVector PastEnd = CurrentPosition > EndTime ? RootMotion(EndTime, CurrentPosition) : FVector::ZeroVector;
	Warped.SetTranslation(ToWorld.UnrotateVector(Next - Body->GetVisualRootLocation()) + PastEnd);
	return Warped;
}

void UARWallKickWarp::Add(UMotionWarpingComponent& Warping, const UAnimSequenceBase& Animation, float StartTime, float EndTime, FName TargetName, const ARWallKick::FPath& Path)
{
	UARWallKickWarp* Warp = NewObject<UARWallKickWarp>(&Warping);
	Warp->Path = Path;
	Warp->Warp(Warping, Animation, StartTime, EndTime, TargetName);
}

FVector UARWallKickWarp::GetPosition(const FVector& From, const FVector& To, const FVector& EndVelocity, double Share) const
{
	return ARWallKick::Position(Path, FMath::Clamp(Share, 0.0, 1.0) * Path.Seconds);
}
