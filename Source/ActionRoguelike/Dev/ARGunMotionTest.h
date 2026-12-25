// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ARGunMotionTest.generated.h"

class ACharacter;
class STextBlock;
class UAnimMontage;
class UAnimSequenceBase;
class UBlendSpace;
class USkeletalMeshComponent;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class EARGunMotion : uint8
{
	None,
	UpperBody,
	FullBody
};

/**
 * Test aid for L_GunMotion: shows the played character with a gun in two ways, to judge gun animation packs before buying one.
 * Keys 1, 2 and 3 pick the motion. The movement, the aim and the camera stay the game's own.
 */
UCLASS()
class AARGunMotionTest : public AActor
{
	GENERATED_BODY()

public:
	AARGunMotionTest();

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintCallable, Category = "Gun Motion")
	void SetMotion(EARGunMotion NewMotion);

protected:
	/** UpperBody: looped on the UpperBody slot over the character's own legs. */
	UPROPERTY(EditAnywhere, Category = "Gun Motion")
	TObjectPtr<UAnimSequenceBase> HoldAnim;

	/** FullBody: X is the direction (-180 to 180), Y the speed, with an idle at 0. */
	UPROPERTY(EditAnywhere, Category = "Gun Motion")
	TObjectPtr<UBlendSpace> FullBodyMove;

	/** Ground speed (cm/s) of FullBodyMove's walk clips. */
	UPROPERTY(EditAnywhere, Category = "Gun Motion", meta = (ClampMin = "1"))
	float WalkClipSpeed = 300.f;

	/** Body shown for FullBody in place of the character's mesh, which keeps animating hidden. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "Gun Motion")
	TObjectPtr<USkeletalMeshComponent> Twin;

private:
	bool FindPlayer();
	void LoopHold();
	void MoveTwin(float DeltaSeconds);

	TWeakObjectPtr<ACharacter> Player;
	TWeakObjectPtr<UStaticMeshComponent> Gun;
	TWeakObjectPtr<UAnimMontage> HoldMontage;
	EARGunMotion Motion = EARGunMotion::UpperBody;
	FVector LocalVelocity = FVector::ZeroVector;
	TSharedPtr<SWidget> Overlay;
	TSharedPtr<STextBlock> Label;
};
