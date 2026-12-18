// Copyright Epic Games, Inc. All Rights Reserved.

#include "Throw/ARThrowComponent.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Core/ARThrow.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Throw/ARThrowable.h"
#include "Throw/ARThrowStyle.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// The engine sphere is 100 cm across.
	constexpr float DotScale = 0.06f;
	constexpr float LandingScale = 0.25f;
}

UARThrowComponent::UARThrowComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Succeeded())
	{
		PreviewMesh = Sphere.Object;
	}
}

void UARThrowComponent::BeginPlay()
{
	Super::BeginPlay();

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

bool UARThrowComponent::GrabNearest()
{
	if (Held)
	{
		return true;
	}
	APawn* Pawn = Cast<APawn>(GetOwner());
	UWorld* World = GetWorld();
	if (!Pawn || !World)
	{
		return false;
	}

	const FVector Eye = Pawn->GetPawnViewLocation();
	AARThrowable* Best = nullptr;
	double BestDistSq = FMath::Square(static_cast<double>(PullRange));
	for (TActorIterator<AARThrowable> It(World); It; ++It)
	{
		const double DistSq = FVector::DistSquared(It->GetActorLocation(), Pawn->GetActorLocation());
		if (!It->IsResting() || DistSq > BestDistSq)
		{
			continue;
		}
		// Nothing is pulled through a wall.
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ARThrowPull), false, Pawn);
		Params.AddIgnoredActor(*It);
		if (!World->LineTraceTestByChannel(Eye, It->GetActorLocation(), ECC_Visibility, Params))
		{
			Best = *It;
			BestDistSq = DistSq;
		}
	}
	if (!Best || !Best->Grab(Pawn))
	{
		return false;
	}
	Held = Best;
	UpdateTickEnabled();
	return true;
}

void UARThrowComponent::DropHeld()
{
	if (Held)
	{
		Held->Drop();
		Held = nullptr;
		UpdateTickEnabled();
	}
}

void UARThrowComponent::StartAim()
{
	bAiming = true;
	UpdateTickEnabled();
}

void UARThrowComponent::StopAim()
{
	bAiming = false;
	UpdateTickEnabled();
	if (Preview)
	{
		Preview->ClearInstances();
	}
}

void UARThrowComponent::UpdateTickEnabled()
{
	SetComponentTickEnabled(bAiming || Held);
}

FVector UARThrowComponent::GetReleaseLocation() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorTransform().TransformPosition(GetStyle()->ReleaseOffset) : FVector::ZeroVector;
}

const UARThrowStyle* UARThrowComponent::GetStyle() const
{
	return Style ? Style.Get() : GetDefault<UARThrowStyle>();
}

FVector UARThrowComponent::GetLaunchVelocity(const FVector& Target) const
{
	const UWorld* World = GetWorld();
	return ARThrow::LaunchToward(GetReleaseLocation(), Target, ThrowSpeed, World ? World->GetGravityZ() : -980.0);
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
	return World->LineTraceSingleByChannel(Hit, ViewLocation, End, ECC_Visibility, Params) ? Hit.ImpactPoint : End;
}

AARThrowable* UARThrowComponent::Throw(const FVector& Target)
{
	AARThrowable* Thrown = Held;
	if (!Thrown)
	{
		return nullptr;
	}
	Held = nullptr;
	UpdateTickEnabled();
	// The previewed arc starts at the release point, wherever the pull has brought the prop by now.
	Thrown->SetActorLocation(GetReleaseLocation());
	Thrown->Launch(GetLaunchVelocity(Target));
	return Thrown;
}

void UARThrowComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (Held)
	{
		Held->SetActorLocation(FMath::VInterpTo(Held->GetActorLocation(), GetReleaseLocation(), DeltaTime, PullInterpSpeed));
	}
	if (bAiming)
	{
		UpdatePreview();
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
		const FVector Point = ARThrow::PointAt(Start, Velocity, World->GetGravityZ(), Index * PreviewStepSeconds);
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
