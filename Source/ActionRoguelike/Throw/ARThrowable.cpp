// Copyright Epic Games, Inc. All Rights Reserved.

#include "Throw/ARThrowable.h"

#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Throw/ARThrowComponent.h"
#include "UObject/ConstructorHelpers.h"

AARThrowable::AARThrowable()
{
	Trigger = CreateDefaultSubobject<USphereComponent>(TEXT("Trigger"));
	Trigger->InitSphereRadius(60.f);
	Trigger->SetCollisionObjectType(ECC_WorldDynamic);
	Trigger->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Trigger->SetCollisionResponseToAllChannels(ECR_Ignore);
	Trigger->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	Trigger->SetGenerateOverlapEvents(true);
	RootComponent = Trigger;

	// shortcut: an engine cylinder stands in for a bottle mesh; set a real one in a Blueprint subclass.
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Trigger);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetRelativeScale3D(FVector(0.08f, 0.08f, 0.25f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cylinder.Succeeded())
	{
		Mesh->SetStaticMesh(Cylinder.Object);
	}
}

bool AARThrowable::TryPickUp(AActor* Picker)
{
	UARThrowComponent* Carrier = Picker ? Picker->FindComponentByClass<UARThrowComponent>() : nullptr;
	if (!Carrier || !Carrier->AddThrowable())
	{
		return false;
	}
	Destroy();
	return true;
}

void AARThrowable::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);
	// shortcut: a full carrier standing on the bottle has to step off and back on after throwing; poll overlaps if that feels wrong.
	TryPickUp(OtherActor);
}
