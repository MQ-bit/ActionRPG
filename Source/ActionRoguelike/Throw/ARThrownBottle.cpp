// Copyright Epic Games, Inc. All Rights Reserved.

#include "Throw/ARThrownBottle.h"

#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ARNoise.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Perception/AISense_Hearing.h"
#include "UObject/ConstructorHelpers.h"

AARThrownBottle::AARThrownBottle()
{
	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(5.f);
	Collision->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
	Collision->SetNotifyRigidBodyCollision(true);
	Collision->OnComponentHit.AddDynamic(this, &AARThrownBottle::OnHit);
	RootComponent = Collision;

	// shortcut: an engine cylinder stands in for a bottle mesh; set a real one in a Blueprint subclass.
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Collision);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetRelativeScale3D(FVector(0.08f, 0.08f, 0.25f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cylinder.Succeeded())
	{
		Mesh->SetStaticMesh(Cylinder.Object);
	}

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->UpdatedComponent = Collision;
	Movement->InitialSpeed = 0.f;
	Movement->bRotationFollowsVelocity = true;
	Movement->bShouldBounce = false;

	// A bottle that never lands (thrown off the map) still goes away.
	InitialLifeSpan = 10.f;
}

float AARThrownBottle::GetCollisionRadius() const
{
	return Collision->GetScaledSphereRadius();
}

void AARThrownBottle::Launch(const FVector& Velocity)
{
	if (APawn* Thrower = GetInstigator())
	{
		Collision->IgnoreActorWhenMoving(Thrower, true);
	}
	Movement->Velocity = Velocity;
}

void AARThrownBottle::OnHit(UPrimitiveComponent* /*HitComponent*/, AActor* /*OtherActor*/, UPrimitiveComponent* /*OtherComp*/, FVector /*NormalImpulse*/, const FHitResult& Hit)
{
	if (bBroken)
	{
		return;
	}
	bBroken = true;
	// Enemy hearing only takes noises from the other team, so the noise is the thrower's.
	UAISense_Hearing::ReportNoiseEvent(this, Hit.ImpactPoint, ARNoise::LoudnessForRadius(NoiseRadius), GetInstigator());
	Destroy();
}
