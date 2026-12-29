// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/ARNarrowPathActor.h"

#include "Character/ARPlayerCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/SplineComponent.h"

AARNarrowPath::AARNarrowPath()
{
	PrimaryActorTick.bCanEverTick = false;

	Line = CreateDefaultSubobject<USplineComponent>(TEXT("Line"));
	RootComponent = Line;
	const FName Names[] = {TEXT("StartZone"), TEXT("EndZone")};
	for (int32 End = 0; End < 2; ++End)
	{
		EndZones[End] = CreateDefaultSubobject<UBoxComponent>(Names[End]);
		EndZones[End]->SetupAttachment(Line);
		EndZones[End]->InitBoxExtent(FVector(60.f, 60.f, 50.f));
		EndZones[End]->SetCollisionProfileName(TEXT("Trigger"));
	}
}

void AARNarrowPath::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	const int32 Last = Line->GetNumberOfSplinePoints() - 1;
	for (int32 Point = 0; Point <= Last; ++Point)
	{
		Line->SetSplinePointType(Point, ESplinePointType::Linear, false);
	}
	Line->UpdateSpline();
	for (int32 End = 0; End < 2; ++End)
	{
		EndZones[End]->SetRelativeLocation(Line->GetLocationAtSplinePoint(End * Last, ESplineCoordinateSpace::Local) + FVector(0.0, 0.0, EndZones[End]->GetUnscaledBoxExtent().Z));
	}
}

double AARNarrowPath::GetLength() const
{
	return Line->GetSplineLength();
}

FVector AARNarrowPath::PointAt(double Distance) const
{
	const double OnLine = FMath::Clamp(Distance, 0.0, GetLength());
	return Line->GetLocationAtDistanceAlongSpline(OnLine, ESplineCoordinateSpace::World) + DirectionAt(OnLine) * (Distance - OnLine);
}

FVector AARNarrowPath::DirectionAt(double Distance) const
{
	// Not at the last point itself: a spline has no straight piece there to take the direction of.
	return Line->GetDirectionAtDistanceAlongSpline(FMath::Clamp(Distance, 1.0, GetLength() - 1.0), ESplineCoordinateSpace::World).GetSafeNormal2D();
}

FVector AARNarrowPath::AwayFromWallAt(double Distance) const
{
	return FVector::CrossProduct(FVector::UpVector, DirectionAt(Distance)) * (bWallOnRight ? -1.0 : 1.0);
}

bool AARNarrowPath::FindCorner(double From, int32 Way, double& OutCorner, bool& bOutInwards) const
{
	const int32 Last = Line->GetNumberOfSplinePoints() - 1;
	for (int32 Point = Way > 0 ? 1 : Last - 1; Point > 0 && Point < Last; Point += Way)
	{
		OutCorner = Line->GetDistanceAlongSplineAtSplinePoint(Point);
		if ((OutCorner - From) * Way > 1.0)
		{
			const bool bTurnsRight = FVector::CrossProduct(DirectionAt(OutCorner - Way * 5.0), DirectionAt(OutCorner + Way * 5.0)).Z > 0.0;
			bOutInwards = bTurnsRight != IsWallOnRight(Way);
			return true;
		}
	}
	return false;
}

void AARNarrowPath::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);
	if (AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(OtherActor))
	{
		Player->SetNarrowPathInReach(*this, true);
	}
}

void AARNarrowPath::NotifyActorEndOverlap(AActor* OtherActor)
{
	Super::NotifyActorEndOverlap(OtherActor);
	if (AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(OtherActor))
	{
		Player->SetNarrowPathInReach(*this, false);
	}
}
