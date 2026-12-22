// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/AREnemyCharacter.h"

#include "AI/AREnemyAIController.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/ARPatrol.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "UI/ARAlertMarkerWidget.h"
#include "UI/ARHealthBarWidget.h"
#include "UI/ARLockOnMarkerWidget.h"

AAREnemyCharacter::AAREnemyCharacter()
{
	TeamId = ARTeam::Enemy;

	// Hits, sight and the bottle all use the capsule; mesh bodies only cost a per-frame bone sync (~1 ms at 60 enemies, Docs/perf-log).
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	AIControllerClass = AAREnemyAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);
	// An enemy walking behind the player would snap the camera boom in to the player's back.
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	// The pawn follows the controller's desired rotation (the move direction while walking, the focus target while
	// standing). Orient-to-movement would never turn a standing pawn, so BTTask_RotateToFaceBBEntry would wait forever.
	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->bUseControllerDesiredRotation = true;
	GetCharacterMovement()->RotationRate = FRotator(0.f, 360.f, 0.f);
	GetCharacterMovement()->MaxWalkSpeed = 300.f;

	HealthBarComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("HealthBar"));
	HealthBarComponent->SetupAttachment(RootComponent);
	HealthBarComponent->SetRelativeLocation(FVector(0.f, 0.f, 120.f));
	HealthBarComponent->SetWidgetSpace(EWidgetSpace::Screen);
	HealthBarComponent->SetDrawSize(FVector2D(100.f, 10.f));

	LockOnMarkerComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("LockOnMarker"));
	LockOnMarkerComponent->SetupAttachment(RootComponent);
	LockOnMarkerComponent->SetRelativeLocation(FVector(0.f, 0.f, 160.f));
	LockOnMarkerComponent->SetWidgetClass(UARLockOnMarkerWidget::StaticClass());
	LockOnMarkerComponent->SetWidgetSpace(EWidgetSpace::Screen);
	LockOnMarkerComponent->SetDrawSize(FVector2D(40.f, 40.f));
	LockOnMarkerComponent->SetVisibility(false);

	AlertMarkerComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("AlertMarker"));
	AlertMarkerComponent->SetupAttachment(RootComponent);
	// Anchored with the health bar and grown upward (bottom pivot) so the two never overlap at any distance.
	AlertMarkerComponent->SetRelativeLocation(FVector(0.f, 0.f, 120.f));
	AlertMarkerComponent->SetPivot(FVector2D(0.5f, 1.f));
	AlertMarkerComponent->SetWidgetClass(UARAlertMarkerWidget::StaticClass());
	AlertMarkerComponent->SetWidgetSpace(EWidgetSpace::Screen);
	AlertMarkerComponent->SetDrawSize(FVector2D(60.f, 52.f));
	AlertMarkerComponent->SetVisibility(false);
}

void AAREnemyCharacter::SetLockedOn(bool bLocked)
{
	bLockedOn = bLocked;
	LockOnMarkerComponent->SetVisibility(bLocked);
	// Locked on means fighting: the lock-on marker takes the spot above the head.
	AlertMarkerComponent->SetVisibility(AlertMarker.bVisible && !bLocked);
}

void AAREnemyCharacter::SetAlertDisplay(ARAlert::EState State, float Gauge)
{
	AlertMarker = IsDead() ? ARAlert::FMarker() : ARAlert::MarkerFor(State, Gauge);
	AlertMarkerComponent->SetVisibility(AlertMarker.bVisible && !bLockedOn);
	if (UARAlertMarkerWidget* Widget = Cast<UARAlertMarkerWidget>(AlertMarkerComponent->GetUserWidgetObject()))
	{
		Widget->SetMarker(AlertMarker);
	}
}

bool AAREnemyCharacter::IsAlertMarkerShown() const
{
	return AlertMarkerComponent->IsVisible();
}

bool AAREnemyCharacter::AdvancePatrol(FVector& OutPoint, FVector& OutLookAt)
{
	PatrolIndex = ARPatrol::NextIndex(PatrolWorldPoints, PatrolIndex, GetActorLocation());
	if (PatrolIndex == INDEX_NONE)
	{
		return false;
	}
	OutPoint = PatrolWorldPoints[PatrolIndex];
	OutLookAt = ARPatrol::LookAt(PatrolWorldPoints, PatrolIndex, HomeForward);
	return true;
}

void AAREnemyCharacter::SetPatrolWorldPoints(const TArray<FVector>& Points)
{
	PatrolWorldPoints = Points;
	PatrolIndex = INDEX_NONE;
}

void AAREnemyCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	for (USkeletalMesh* FollowerMesh : FollowerMeshes)
	{
		if (!FollowerMesh)
		{
			continue;
		}
		USkeletalMeshComponent* Follower = NewObject<USkeletalMeshComponent>(this);
		// The editor reruns construction on every property change; this flag lets it remove the previous followers first.
		Follower->CreationMethod = EComponentCreationMethod::UserConstructionScript;
		Follower->SetSkeletalMeshAsset(FollowerMesh);
		Follower->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Follower->bUseBoundsFromLeaderPoseComponent = true;
		Follower->SetupAttachment(GetMesh());
		Follower->SetLeaderPoseComponent(GetMesh());
		Follower->RegisterComponent();
	}
}

void AAREnemyCharacter::BeginPlay()
{
	Super::BeginPlay();

	// The edit widgets are relative to where the enemy was placed; the patrol must not move with it.
	HomeForward = GetActorForwardVector().GetSafeNormal2D();
	PatrolWorldPoints.Reset(PatrolPoints.Num());
	for (const FVector& Local : PatrolPoints)
	{
		PatrolWorldPoints.Add(GetActorTransform().TransformPosition(Local));
	}

	// The widget exists only if the Blueprint set a widget class on the component.
	HealthBarComponent->InitWidget();
	LockOnMarkerComponent->InitWidget();
	AlertMarkerComponent->InitWidget();
	if (UARHealthBarWidget* HealthBar = Cast<UARHealthBarWidget>(HealthBarComponent->GetUserWidgetObject()))
	{
		HealthBar->BindToCharacter(this);
	}
}

void AAREnemyCharacter::OnDeath()
{
	HealthBarComponent->SetVisibility(false);
	SetLockedOn(false);
	SetAlertDisplay(ARAlert::EState::Unaware, 0.f);

	if (DeathLifeSpan > 0.f)
	{
		SetLifeSpan(DeathLifeSpan);
	}

	// The death clips only start the fall and end on the feet: physics has to finish it, or the body blends back to idle.
	FTimerHandle RagdollTimer;
	GetWorldTimerManager().SetTimer(RagdollTimer, this, &AAREnemyCharacter::StartRagdoll, DeathRagdollDelay);
}

void AAREnemyCharacter::StartRagdoll()
{
	if (!GetMesh()->GetPhysicsAsset())
	{
		return;
	}
	GetMesh()->SetCollisionProfileName(TEXT("Ragdoll"));
	// No queries: a corpse must not stop the camera, thrown props or parkour traces.
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	GetMesh()->SetSimulatePhysics(true);
}
