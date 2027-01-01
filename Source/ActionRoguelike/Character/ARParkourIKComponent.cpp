// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARParkourIKComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/PrimitiveComponent.h"
#include "Core/ARParkour.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"

namespace
{
	/** Pieces beside the ledge whose top and front face are this close to its own count as one wall with it (cm). */
	constexpr double SamePlaneCm = 2.0;
	/** How far to each side of the body pieces are looked for (cm): a run-up at an angle reaches the wall well beside where it started. */
	constexpr double SideReachCm = 300.0;
}

TOptional<float> FARUnfold::GetShare(const UAnimInstance* MainAnimInstance) const
{
	const UAnimMontage* Playing = Montage.Get();
	if (!MainAnimInstance || !Playing || End <= Start || !MainAnimInstance->Montage_IsPlaying(Playing))
	{
		return {};
	}
	const float Share = (MainAnimInstance->Montage_GetPosition(Playing) - Start) / (End - Start);
	return Share < 1.f ? TOptional<float>(Share) : TOptional<float>();
}

float FARFootPin::GetWeight(const UAnimInstance* MainAnimInstance) const
{
	const UAnimMontage* Playing = Montage.Get();
	if (!MainAnimInstance || !Playing || !MainAnimInstance->Montage_IsPlaying(Playing))
	{
		return 0.f;
	}
	const float At = MainAnimInstance->Montage_GetPosition(Playing);
	return At < End ? FMath::SmoothStep(Start, Contact, At) * (1.f - FMath::SmoothStep(Leaves, End, At)) : 0.f;
}

UARParkourIKComponent::UARParkourIKComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UARParkourIKComponent::SetHand(int32 Side, const FVector& WorldTarget, float InWindowStart, float InWindowEnd)
{
	if (Side == 0 || Side == 1)
	{
		Targets[Side] = WorldTarget;
		WindowStart[Side] = InWindowStart;
		WindowEnd[Side] = InWindowEnd;
	}
}

void UARParkourIKComponent::SetLedge(const UPrimitiveComponent* Top, const FVector& InInward)
{
	Ledge = Top;
	Inward = InInward.GetSafeNormal2D();
	WidenMin = WidenMax = FVector::ZeroVector;
	if (!Top || Inward.IsNearlyZero())
	{
		return;
	}

	const FBox Own = Top->Bounds.GetBox();
	const int32 Into = FMath::Abs(Inward.X) >= FMath::Abs(Inward.Y) ? 0 : 1;
	const int32 Along = 1 - Into;
	auto FrontOf = [this, Into](const FBox& Box) { return Inward[Into] > 0.0 ? Box.Min[Into] : Box.Max[Into]; };

	// A thin bar just inside the edge of the ledge.
	FVector Center = GetOwner()->GetActorLocation();
	Center[Into] = FrontOf(Own) + FMath::Sign(Inward[Into]) * (SamePlaneCm + 1.0);
	Center.Z = Own.Max.Z - (SamePlaneCm + 1.0);
	FVector Extent = FVector::OneVector;
	Extent[Along] = SideReachCm;
	TArray<FOverlapResult> Overlaps;
	GetWorld()->OverlapMultiByChannel(Overlaps, Center, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeBox(Extent), FCollisionQueryParams(SCENE_QUERY_STAT(ParkourLedgePieces), false, GetOwner()));
	for (const FOverlapResult& Overlap : Overlaps)
	{
		const FBox Piece = Overlap.GetComponent() ? Overlap.GetComponent()->Bounds.GetBox() : Own;
		if (FMath::Abs(Piece.Max.Z - Own.Max.Z) <= SamePlaneCm && FMath::Abs(FrontOf(Piece) - FrontOf(Own)) <= SamePlaneCm)
		{
			WidenMin[Along] = FMath::Min(WidenMin[Along], Piece.Min[Along] - Own.Min[Along]);
			WidenMax[Along] = FMath::Max(WidenMax[Along], Piece.Max[Along] - Own.Max[Along]);
		}
	}
}

FBox UARParkourIKComponent::GetLedgeBox() const
{
	const UPrimitiveComponent* Top = Ledge.Get();
	const FBox Own = Top ? Top->Bounds.GetBox() : FBox(ForceInit);
	return Top ? FBox(Own.Min + WidenMin, Own.Max + WidenMax) : Own;
}

void UARParkourIKComponent::Begin(UAnimMontage* InMontage, float InRamp, bool bInLedgeClearance)
{
	bLedgeClearance = bInLedgeClearance;
	Montage = InMontage;
	Ramp = InRamp;
	bActive = InMontage != nullptr;
}

void UARParkourIKComponent::End()
{
	bActive = false;
	bPullFeetToWall = true;
	MaxPushSpeed = 0.f;
	Ledge.Reset();
	WidenMin = WidenMax = FVector::ZeroVector;
	Inward = FVector::ZeroVector;
	Montage.Reset();
	for (int32 Side = 0; Side < 2; ++Side)
	{
		WindowStart[Side] = 0.f;
		WindowEnd[Side] = 0.f;
	}
}

bool UARParkourIKComponent::InFinalPhase(const UAnimInstance* MainAnimInstance, float WindowSeconds) const
{
	const UAnimMontage* PlayingMontage = Montage.Get();
	return bActive && MainAnimInstance && PlayingMontage && MainAnimInstance->Montage_IsPlaying(PlayingMontage)
		&& MainAnimInstance->Montage_GetPosition(PlayingMontage) >= PlayingMontage->GetPlayLength() - WindowSeconds;
}

void UARParkourIKComponent::GetHand(int32 Side, const UAnimInstance* MainAnimInstance, FVector& OutWorldTarget, float& OutWeight) const
{
	OutWeight = 0.f;
	OutWorldTarget = FVector::ZeroVector;

	UAnimMontage* PlayingMontage = Montage.Get();
	if (!bActive || (Side != 0 && Side != 1) || !MainAnimInstance || !PlayingMontage || !MainAnimInstance->Montage_IsPlaying(PlayingMontage))
	{
		return;
	}

	OutWorldTarget = Targets[Side];
	OutWeight = ARParkour::HandWeight(MainAnimInstance->Montage_GetPosition(PlayingMontage), WindowStart[Side], WindowEnd[Side], Ramp);
}
