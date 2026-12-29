// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/ARNarrowPath.h"
#include "GameFramework/Actor.h"
#include "ARNarrowPathActor.generated.h"

class UBoxComponent;
class USplineComponent;

/**
 * Marks a ledge, gap or beam that the player crosses with UARGA_NarrowPath. Place the points of the line on the ground where the feet go: where the
 * narrow part starts, its corners, and where it ends. Corners are 90 degrees and at least 120 cm apart, and only a ledge has clips for them. The
 * ground at both ends has to reach 110 cm past a beam and 40 cm past the others.
 */
UCLASS()
class ACTIONROGUELIKE_API AARNarrowPath : public AActor
{
	GENERATED_BODY()

public:
	AARNarrowPath();

	double GetLength() const;

	/** The line Distance from its start; before the start and past the end it goes straight on. */
	FVector PointAt(double Distance) const;

	/** Horizontal, towards the end of the path. */
	FVector DirectionAt(double Distance) const;

	/** Horizontal, from the wall behind the body towards the line. */
	FVector AwayFromWallAt(double Distance) const;

	/** The wall behind the body is to the right of the direction Way. */
	bool IsWallOnRight(int32 Way) const { return bWallOnRight == (Way > 0); }

	/** The next corner from From in the direction Way. bOutInwards: another wall stands across the way there; otherwise the wall ends. */
	bool FindCorner(double From, int32 Way, double& OutCorner, bool& bOutInwards) const;

	UPROPERTY(EditAnywhere, Category = "Narrow Path")
	EARNarrowPathKind Kind = EARNarrowPathKind::Ledge;

	/** The wall behind the body is to the right of the line, seen from its start. In a gap this picks which of the two walls that is. */
	UPROPERTY(EditAnywhere, Category = "Narrow Path", meta = (EditCondition = "Kind != EARNarrowPathKind::Beam"))
	bool bWallOnRight = true;

	UPROPERTY(VisibleAnywhere, Category = "Narrow Path")
	TObjectPtr<USplineComponent> Line;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;
	virtual void NotifyActorEndOverlap(AActor* OtherActor) override;

	/** Around the start [0] and the end [1] of the line: a player inside knows this path. */
	UPROPERTY(VisibleAnywhere, Category = "Narrow Path")
	TObjectPtr<UBoxComponent> EndZones[2];
};
