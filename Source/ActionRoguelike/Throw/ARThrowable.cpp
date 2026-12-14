// Copyright Epic Games, Inc. All Rights Reserved.

#include "Throw/ARThrowable.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ARNoise.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARGE_Damage.h"
#include "GenericTeamAgentInterface.h"
#include "Perception/AISense_Hearing.h"
#include "UObject/ConstructorHelpers.h"

AARThrowable::AARThrowable()
{
	// Saved maps keep each placed prop's location on its root under the name "Trigger" (it was the pick-up trigger): renaming it moves them to the origin.
	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Trigger"));
	Collision->InitSphereRadius(5.f);
	Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Collision->SetNotifyRigidBodyCollision(true);
	Collision->OnComponentHit.AddDynamic(this, &AARThrowable::OnHit);
	RootComponent = Collision;

	// shortcut: an engine cylinder stands in for a bottle mesh; set a real one in a Blueprint subclass or on the placed actor.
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
	Movement->bAutoActivate = false;
}

bool AARThrowable::Grab(APawn* Holder)
{
	if (State != EState::Resting)
	{
		return false;
	}
	RestTransform = GetActorTransform();
	SetInstigator(Holder);
	State = EState::Held;
	return true;
}

void AARThrowable::Drop()
{
	if (State == EState::Held)
	{
		SetActorTransform(RestTransform);
		SetInstigator(nullptr);
		State = EState::Resting;
	}
}

float AARThrowable::GetCollisionRadius() const
{
	return Collision->GetScaledSphereRadius();
}

void AARThrowable::Launch(const FVector& Velocity)
{
	State = EState::Flying;
	Collision->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
	if (APawn* Thrower = GetInstigator())
	{
		Collision->IgnoreActorWhenMoving(Thrower, true);
	}
	Movement->Velocity = Velocity;
	Movement->Activate();
	// A prop that never lands (thrown off the map) still goes away.
	SetLifeSpan(10.f);
}

void AARThrowable::OnHit(UPrimitiveComponent* /*HitComponent*/, AActor* OtherActor, UPrimitiveComponent* /*OtherComp*/, FVector /*NormalImpulse*/, const FHitResult& Hit)
{
	if (State != EState::Flying)
	{
		return;
	}
	State = EState::Broken;

	APawn* Thrower = GetInstigator();
	// Enemy hearing only takes noises from the other team, so the noise is the thrower's.
	UAISense_Hearing::ReportNoiseEvent(this, Hit.ImpactPoint, ARNoise::LoudnessForRadius(NoiseRadius), Thrower);

	UAbilitySystemComponent* SourceASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Thrower);
	UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(OtherActor);
	if (Damage > 0.f && SourceASC && TargetASC && FGenericTeamId::GetAttitude(Thrower, OtherActor) == ETeamAttitude::Hostile)
	{
		FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(UARGE_Damage::StaticClass(), 1.f, SourceASC->MakeEffectContext());
		if (Spec.IsValid())
		{
			Spec.Data->SetSetByCallerMagnitude(TAG_Data_Damage.GetTag(), -Damage);
			SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
		}
	}
	Destroy();
}
