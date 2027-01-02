// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/ARGameplayAbility.h"
#include "Misc/PackageName.h"
#include "ARGA_ClipMove.generated.h"

class ACharacter;
class UAbilityTask_PlayMontageAndWait;
class UAnimMontage;
class UAnimSequenceBase;

/** An ability made of clips played one after another, each warped to where it has to end. Without a clip (they are git-ignored) or an anim instance the capsule moves there on its own. */
UCLASS(Abstract)
class ACTIONROGUELIKE_API UARGA_ClipMove : public UARGameplayAbility
{
	GENERATED_BODY()

protected:
	/** The clip, or null when it is not on this machine. */
	template <typename AssetType = UAnimSequenceBase>
	static AssetType* LoadClip(const FString& Package)
	{
		// Checked first: the clips are git-ignored, and a missing one must not log an error in a fresh clone.
		return FPackageName::DoesPackageExist(Package) ? LoadObject<AssetType>(nullptr, *Package) : nullptr;
	}

	/** The clip or the move without one has ended. */
	virtual void OnMoveDone() {}

	/** Something cut the clip or blocked the way: ends the ability. */
	virtual void OnMoveBroken();

	/** Plays Clip from StartTime; returns null when it cannot play. OnMoveDone comes BlendOutTrigger (s) before its end. Needed when a clip follows: by default this one is gone up to a frame too soon, and the pose behind both shows. */
	UAnimMontage* PlayClip(UAnimSequenceBase* Clip, float StartTime = 0.f, float BlendIn = 0.2f, float BlendOutTrigger = -1.f, float Rate = 1.f, EMontageBlendMode BlendInMode = EMontageBlendMode::Standard);

	/** Plays Clip again and again until the next one. */
	void PlayLoop(UAnimSequenceBase* Clip, float BlendIn = 0.2f);

	/** How far (s) the clip that plays is; unset without one. */
	TOptional<float> GetClipTime() const;

	/** After Seconds the clip that plays now goes on at Rate. */
	void PlayOnAt(float Rate, float Seconds);

	/** Bends the root motion of Montage so that the feet are at Feet, facing Facing, at EndTime. Windows that follow each other need their own TargetName. */
	void WarpFeetTo(FName TargetName, const FVector& Feet, const FVector& Facing, UAnimMontage* Montage, float StartTime, float EndTime);

	void MoveWithoutClip(const FVector& Center, const FVector& Facing);

	/** Every frame a move key is held: to which side it leads, 0 for none. */
	void NotePush(int32 Side);

	/** How long (s) the side of the last NotePush has been held; 0 once it is not. */
	double GetPushedSeconds() const;

	ACharacter* GetCharacter() const;

	static constexpr float BlendSeconds = 0.2f;

	/** How long (s) a key is held at a gap before the body gets ready to leap over it: shorter, and a tap there or a leap pressed at once would twitch. */
	static constexpr float ReadyAfterSeconds = 0.15f;

	/** One hand hangs free, ready for a leap. Called as long as it does: the clip after that takes its time to bring it back up, unless it is one that starts so. */
	void KeepHandFree();
	void StartWithFreeHand() { HandBackTime = 0.0; }

	int32 PushSide = 0;
	double PushStartTime = 0.0;

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_PlayMontageAndWait> ClipTask;

private:
	UFUNCTION()
	void HandleClipDone();

	UFUNCTION()
	void HandleClipBroken();

	double LastPushTime = 0.0;
	/** When (world s) a hand that was free holds on again. */
	double HandBackTime = 0.0;
};
