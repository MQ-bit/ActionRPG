// Copyright Epic Games, Inc. All Rights Reserved.

#include "Throw/ARThrowComponent.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Core/ARThrow.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Throw/ARThrownBottle.h"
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

	BottleClass = AARThrownBottle::StaticClass();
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

bool UARThrowComponent::AddThrowable()
{
	if (Count >= MaxCount)
	{
		return false;
	}
	++Count;
	return true;
}

void UARThrowComponent::StartAim()
{
	bAiming = true;
	SetComponentTickEnabled(true);
}

void UARThrowComponent::StopAim()
{
	bAiming = false;
	SetComponentTickEnabled(false);
	if (Preview)
	{
		Preview->ClearInstances();
	}
}

FVector UARThrowComponent::GetReleaseLocation() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorLocation() + FVector(0.f, 0.f, ReleaseHeight) : FVector::ZeroVector;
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

AARThrownBottle* UARThrowComponent::Throw(const FVector& Target)
{
	UWorld* World = GetWorld();
	if (Count <= 0 || !World || !BottleClass)
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.Owner = GetOwner();
	Params.Instigator = Cast<APawn>(GetOwner());
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AARThrownBottle* Bottle = World->SpawnActor<AARThrownBottle>(BottleClass, GetReleaseLocation(), FRotator::ZeroRotator, Params);
	if (!Bottle)
	{
		return nullptr;
	}
	Bottle->Launch(GetLaunchVelocity(Target));
	--Count;
	return Bottle;
}

void UARThrowComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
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

	// The bottle's flight sweeps its sphere against WorldDynamic-blocking geometry (BlockAllDynamic); the preview sweeps the same.
	const AARThrownBottle* Bottle = BottleClass ? BottleClass->GetDefaultObject<AARThrownBottle>() : nullptr;
	const FCollisionShape Shape = FCollisionShape::MakeSphere(Bottle ? Bottle->GetCollisionRadius() : 5.f);

	Preview->ClearInstances();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ARThrowPreview), false, GetOwner());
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
