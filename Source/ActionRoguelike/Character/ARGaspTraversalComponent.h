// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/ARTraversalClip.h"
#include "Components/ActorComponent.h"
#include "UObject/ObjectKey.h"
#include "ARGaspTraversalComponent.generated.h"

class AARPlayerCharacter;
class UAnimInstance;
class UAnimMontage;
class UMotionWarpingComponent;
class UPrimitiveComponent;
class UARParkourIKComponent;

/** Adapts moves selected and played by UGASPTraversalComponent to the player's tags, noise, IK and warp targets (ADR-22–24). */
UCLASS(ClassGroup = (Parkour))
class ACTIONROGUELIKE_API UARGaspTraversalComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UARGaspTraversalComponent();

	/**
	 * Call when the movement mode changes: the plugin sets its traversal flag before it changes the mode at a move's start and end.
	 * bFromGround: the mode before the change was walking.
	 */
	void SyncState(bool bFromGround);

	/** Height of the front ledge of the running (or last) move, read at its start before any warp target is moved. */
	double GetLedgeZ() const { return LedgeZ; }

	/** The wall over a window the body goes through lower than its capsule: neither the traversal's checks nor the capsule see it until the move ends. */
	void SetLintel(UPrimitiveComponent* NewLintel);
	const UPrimitiveComponent* GetLintel() const { return Lintel.Get(); }

	/** Stops the traversal only inside a MontageBlendOut notify window (ADR-21). */
	bool LeaveEarly();

	/** Runs only while a sprint eases into a move or a body in the air is on its way to a ledge. */
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Read once per montage: the pose is sampled through the whole clip. */
	const FARTraversalClip& GetClip(UAnimMontage* Montage);
	/** The traversal component keeps the obstacle it found to itself: it is traced again, just inside the front edge. */
	UPrimitiveComponent* FindObstacle() const;
	void BeginIK(UAnimMontage* Montage, const FARTraversalClip& Clip, UPrimitiveComponent* Obstacle);
	/** Settles a clip made for a higher ledge on this one when the floor stops its FrontLedge warp from lowering the body (ADR-23, ADR-64). */
	void WarpRiseOntoLedge(UAnimMontage* Montage, const FARTraversalClip& Clip);
	/** Lifts the body before the hands reach a ledge much higher than the clip's, so they land on top of it instead of in its face (ADR-24). */
	void WarpReachOntoLedge(UAnimMontage* Montage, const FARTraversalClip& Clip);
	/** A body in the air goes to the ledge from its own speed, and the clip slows down until it is there (ADR-78). False: the clip starts outside its warp window. */
	bool CatchLedge(UAnimMontage* Montage, const FARTraversalClip& Clip);
	void UpdateCatchRate();
	/** The reach warp waits for the clip's own FrontLedge warp: added after it, it overrides it where they overlap. */
	UFUNCTION()
	void AddPendingReachWarp(UMotionWarpingComponent* WarpingComponent);

	/** A sprint keeps its speed into the move and eases to the clip's own (ADR-47). */
	void BeginSprintEase(UAnimMontage* Montage, const FARTraversalClip& Clip);
	void UpdateSprintEase();
	void UpdatePlayRate();

	double FloorZ() const;
	UAnimInstance* GetAnimInstance() const;

	AARPlayerCharacter* GetPlayer() const;

	UPROPERTY()
	TObjectPtr<UMotionWarpingComponent> Warping;
	UPROPERTY()
	TObjectPtr<UARParkourIKComponent> ParkourIK;

	TMap<TObjectKey<UAnimMontage>, FARTraversalClip> Clips;
	TWeakObjectPtr<UPrimitiveComponent> Lintel;
	TWeakObjectPtr<UAnimMontage> PendingReachMontage;
	float PendingReachEnd = 0.f;
	FName PendingReachBone;
	bool bPendingReachRiseOnly = false;
	TWeakObjectPtr<UAnimMontage> CatchMontage;
	float CatchEnd = 0.f;
	float CatchRate = 1.f;
	TWeakObjectPtr<UAnimMontage> EaseMontage;
	float EaseEntrySpeed = 0.f;
	float EaseClipSpeed = 0.f;
	double EaseStartTime = 0.0;
	bool bTagged = false;
	uint64 StartFrame = 0;
	float StartZ = 0.f;
	double LedgeZ = TNumericLimits<double>::Max();
};
