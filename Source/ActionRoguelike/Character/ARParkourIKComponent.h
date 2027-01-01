// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/ARFootStands.h"
#include "ARParkourIKComponent.generated.h"

class UAnimInstance;
class UAnimMontage;
class UPrimitiveComponent;

/** The way of a body in the air to a hang, in which it unfolds: from Start to End of the montage (s), which takes Seconds. */
struct FARUnfold
{
	TWeakObjectPtr<UAnimMontage> Montage;
	float Start = 0.f;
	float End = 0.f;
	float Seconds = 0.f;
	float Weight = 0.f;

	/** How much of the way is done, unset before and after it. */
	TOptional<float> GetShare(const UAnimInstance* MainAnimInstance) const;
};

/** A foot that stays on one point of a wall while the body moves on: it gets there from Start to Contact of the montage (s) and leaves at End. */
struct FARFootPin
{
	TWeakObjectPtr<UAnimMontage> Montage;
	float Start = 0.f;
	float Contact = 0.f;
	float End = 0.f;
	/** 0 = left foot, 1 = right foot. */
	int32 Side = 0;
	/** Where the ball of the foot is (world). */
	FVector Point = FVector::ZeroVector;

	float GetWeight(const UAnimInstance* MainAnimInstance) const;
};

/** The places a foot goes to during a montage, one after another. */
struct FARFootWay
{
	TWeakObjectPtr<UAnimMontage> Montage;
	TArray<FARFootStand> Stands;
};

/**
 * Parkour IK targets for the length of a parkour montage: the hands' places on the ledge edge and the ledge itself for the feet.
 * Filled by the parkour ability or the GASP traversal; the post-process anim instance (UARParkourIKAnimInstance) reads them. A hand
 * is only pulled to its target while the montage plays inside that hand's window.
 */
UCLASS(ClassGroup = (Parkour), meta = (BlueprintSpawnableComponent))
class ACTIONROGUELIKE_API UARParkourIKComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UARParkourIKComponent();

	/** Side 0 = left hand, 1 = right hand. A window with End <= Start leaves that hand alone. Montage times in seconds. */
	void SetHand(int32 Side, const FVector& WorldTarget, float WindowStart, float WindowEnd);

	/** Which montage the windows refer to, and the ramp in and out of each window (s). */
	void Begin(UAnimMontage* InMontage, float InRamp, bool bInLedgeClearance = false);
	bool UsesLedgeClearance() const { return bActive && bLedgeClearance; }

	void End();

	/** The top the mantle ends on: the feet are kept above its surface (see UARParkourIKAnimInstance). */
	void SetLedge(const UPrimitiveComponent* Top, const FVector& InInward = FVector::ZeroVector);
	const UPrimitiveComponent* GetLedge() const { return Ledge.Get(); }

	/** World bounds of the ledge, widened along the wall by the pieces beside it that carry on its top and front face; invalid without a ledge. */
	FBox GetLedgeBox() const;

	/** The horizontal direction into the obstacle (its front face looks the other way); zero when unknown. */
	const FVector& GetInward() const { return Inward; }

	bool IsActive() const { return bActive; }

	/** Off: the feet are only kept out of the wall, not pulled against it while a hand holds the ledge (clips that place the feet themselves). Reset by End(). */
	void SetPullFeetToWall(bool bPull) { bPullFeetToWall = bPull; }
	bool PullsFeetToWall() const { return bPullFeetToWall; }

	/** Limits how fast the body, the limbs and the feet are pushed out of the ledge (cm/s); 0 leaves each its own speed, a foot in the wall comes out at once. Reset by End(). */
	void SetMaxPushSpeed(float CmPerSecond) { MaxPushSpeed = CmPerSecond; }
	float GetMaxPushSpeed() const { return MaxPushSpeed; }

	/** Independent of Begin and End: a grab needs none of the ledge's targets. */
	void SetUnfold(const FARUnfold& InUnfold) { Unfold = InUnfold; }
	const FARUnfold& GetUnfold() const { return Unfold; }

	/** Independent of Begin and End too. */
	void SetFootPin(const FARFootPin& InFootPin) { FootPin = InFootPin; }
	const FARFootPin& GetFootPin() const { return FootPin; }

	/** Side 0 = left foot, 1 = right foot. Independent of Begin and End too. */
	void SetFootWay(int32 Side, FARFootWay Way) { FootWays[Side] = MoveTemp(Way); }
	const FARFootWay& GetFootWay(int32 Side) const { return FootWays[Side]; }

	/** True while the montage plays within its last WindowSeconds (not in its blend-out: it no longer counts as playing): the feet may be planted on the ledge then. */
	bool InFinalPhase(const UAnimInstance* MainAnimInstance, float WindowSeconds) const;

	/** World target and IK weight (0..1) of a hand right now, read from the montage position of MainAnimInstance. */
	void GetHand(int32 Side, const UAnimInstance* MainAnimInstance, FVector& OutWorldTarget, float& OutWeight) const;

private:
	bool bActive = false;
	bool bLedgeClearance = false;
	bool bPullFeetToWall = true;
	float MaxPushSpeed = 0.f;
	TWeakObjectPtr<const UPrimitiveComponent> Ledge;
	/** What GetLedgeBox adds to the ledge's own bounds (cm). */
	FVector WidenMin = FVector::ZeroVector;
	FVector WidenMax = FVector::ZeroVector;
	FVector Inward = FVector::ZeroVector;
	TWeakObjectPtr<UAnimMontage> Montage;
	FARUnfold Unfold;
	FARFootPin FootPin;
	FARFootWay FootWays[2];
	float Ramp = 0.15f;
	FVector Targets[2] = {FVector::ZeroVector, FVector::ZeroVector};
	float WindowStart[2] = {0.f, 0.f};
	float WindowEnd[2] = {0.f, 0.f};
};
