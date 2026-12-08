// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/ARGoalZone.h"

#include "Components/BoxComponent.h"
#include "Components/TextRenderComponent.h"
#include "Core/ARGameMode.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

AARGoalZone::AARGoalZone()
{
	PrimaryActorTick.bCanEverTick = false;

	Zone = CreateDefaultSubobject<UBoxComponent>(TEXT("Zone"));
	Zone->InitBoxExtent(FVector(200.f, 200.f, 150.f));
	Zone->SetCollisionProfileName(TEXT("Trigger"));
	RootComponent = Zone;

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Zone);
	Label->SetRelativeLocation(FVector(0.f, 0.f, 250.f));
	Label->SetText(FText::FromString(TEXT("EXIT")));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(80.f);
	Label->SetTextRenderColor(FColor(80, 255, 120));
}

bool AARGoalZone::TryClear(AActor* Actor)
{
	APawn* Pawn = Cast<APawn>(Actor);
	AARGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AARGameMode>() : nullptr;
	if (!Pawn || !Pawn->IsPlayerControlled() || !GameMode || GameMode->IsCleared())
	{
		return false;
	}
	GameMode->StageCleared(Pawn);
	return true;
}

void AARGoalZone::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);
	TryClear(OtherActor);
}
