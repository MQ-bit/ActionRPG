// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Character/ARCharacterBase.h"
#include "Core/ARAlert.h"
#include "AREnemyCharacter.generated.h"

class UBehaviorTree;
class USkeletalMesh;
class UWidgetComponent;

/**
 * Basic enemy: team Enemy, AI controller, behavior tree set in a data-only Blueprint.
 * Without a behavior tree it just stands there (used as the training dummy).
 */
UCLASS()
class ACTIONROGUELIKE_API AAREnemyCharacter : public AARCharacterBase
{
	GENERATED_BODY()

public:
	AAREnemyCharacter();

	UBehaviorTree* GetBehaviorTree() const { return BehaviorTree; }

	/** Shows or hides the lock-on marker above the head. */
	void SetLockedOn(bool bLocked);
	bool IsLockedOn() const { return bLockedOn; }

	/** Shows the alert state and gauge above the head; hidden while unaware with an empty gauge, while locked on, and after death. */
	void SetAlertDisplay(ARAlert::EState State, float Gauge);
	const ARAlert::FMarker& GetAlertMarker() const { return AlertMarker; }
	bool IsAlertMarkerShown() const;

	/** Picks the next patrol point (see ARPatrol::NextIndex) and where to face there. False without patrol points. */
	bool AdvancePatrol(FVector& OutPoint, FVector& OutLookAt);

	/** Patrol points in world space; empty for an enemy that stands still. */
	const TArray<FVector>& GetPatrolWorldPoints() const { return PatrolWorldPoints; }

	/** Sets the patrol in world space (tests and level scripts; the editor uses PatrolPoints). */
	void SetPatrolWorldPoints(const TArray<FVector>& Points);

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void OnDeath() override;

	/** Health bar above the head. Without a widget class (set in the data-only Blueprint) it shows nothing. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UI")
	TObjectPtr<UWidgetComponent> HealthBarComponent;

	/** Lock-on marker above the head, hidden until locked. The widget is UARLockOnMarkerWidget (built in code). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UI")
	TObjectPtr<UWidgetComponent> LockOnMarkerComponent;

	/** '?' / '!' and the alert gauge above the head. The widget is UARAlertMarkerWidget (built in code). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UI")
	TObjectPtr<UWidgetComponent> AlertMarkerComponent;

	bool bLockedOn = false;
	ARAlert::FMarker AlertMarker;

	UPROPERTY(EditDefaultsOnly, Category = "AI")
	TObjectPtr<UBehaviorTree> BehaviorTree;

	/** Patrol points relative to the placed enemy, walked in order and looped. One point is a guard post (faces the placed direction). None: stands still. */
	UPROPERTY(EditInstanceOnly, Category = "AI|Patrol", meta = (MakeEditWidget))
	TArray<FVector> PatrolPoints;

	TArray<FVector> PatrolWorldPoints;
	FVector HomeForward = FVector::ForwardVector;
	int32 PatrolIndex = INDEX_NONE;

	/** Clothes and gear drawn over the body mesh; each one follows the body's pose by bone name. Set in the data-only Blueprint. */
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TArray<TObjectPtr<USkeletalMesh>> FollowerMeshes;

	/** Seconds until the body is removed after death. 0 keeps it. */
	UPROPERTY(EditDefaultsOnly, Category = "Death", meta = (ClampMin = "0"))
	float DeathLifeSpan = 4.f;

	/** Seconds of DeathMontage before physics takes over. Later, the clip bends the spine past the joint limits and the body springs up. */
	UPROPERTY(EditDefaultsOnly, Category = "Death", meta = (ClampMin = "0.01"))
	float DeathRagdollDelay = 0.2f;

private:
	void StartRagdoll();
};
