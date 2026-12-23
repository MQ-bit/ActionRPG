// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/ARGameplayAbility.h"
#include "GAS/ARParkourProbe.h"
#include "ARGA_LedgeHang.generated.h"

class UAbilityTask_PlayMontageAndWait;
class UAnimMontage;
class UAnimSequenceBase;

/**
 * Jumps to a ledge too high to climb in one move and hangs from it with the toes on the wall, until ClimbUp or LetGo. Active the whole
 * time and holds State.Hanging and State.Parkouring, so everything a parkour move blocks stays blocked. Without the clips (git-ignored)
 * or an anim instance the capsule moves along the same way without an animation.
 */
UCLASS()
class ACTIONROGUELIKE_API UARGA_LedgeHang : public UARGameplayAbility
{
	GENERATED_BODY()

public:
	UARGA_LedgeHang();

	/** Also needs a ledge in reach. */
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** Climbs onto the ledge. Ignored until the body hangs, and while something stands where it would end. */
	void ClimbUp();

	/** Drops from the ledge. Ignored until the body hangs. */
	void LetGo();

protected:
	/** Distance (cm) to the wall from which a ledge can be grabbed. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float Reach = 120.f;

	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> GrabAnim;

	/** Loops while hanging. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> HangAnim;

	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang")
	TObjectPtr<UAnimSequenceBase> ClimbAnim;

	/** Time (s) in GrabAnim at which the hands are on the ledge and the body has stopped rising. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float GrabContactTime = 0.73f;

	/** Time (s) in GrabAnim at which the feet push off. A moving body starts here: the crouch before it would stop the run dead. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float GrabTakeoffTime = 0.4f;

	/** A body in the air starts GrabAnim here (s): the feet are off the floor. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float GrabStartInAir = 0.5f;

	/** Speed (cm/s) away from the wall when the hang ends without a climb: the hanging capsule overlaps the wall. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float ReleaseSpeed = 120.f;

private:
	enum class EPhase : uint8
	{
		None,
		Grabbing,
		Hanging,
		Climbing
	};

	UFUNCTION()
	void OnMoveDone();

	UFUNCTION()
	void OnMoveBroken();

	void Grab();
	void Hang();
	/** Keeps the legs out of the wall and the hands on the edge while Montage lifts the body. */
	void BeginClimbIK(UAnimMontage* Montage);
	void FinishClimb();

	/** Plays Clip from StartTime; returns null when it cannot play. */
	UAnimMontage* PlayClip(UAnimSequenceBase* Clip, float StartTime = 0.f);
	/** Bends the root motion of Montage so that the feet are at Feet, facing the wall, at EndTime. */
	void WarpFeetTo(const FVector& Feet, UAnimMontage* Montage, float StartTime, float EndTime);
	void MoveWithoutClip(const FVector& Center);

	ACharacter* GetCharacter() const;

	FARHangLedge Ledge;
	EPhase Phase = EPhase::None;

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_PlayMontageAndWait> ClipTask;
};
