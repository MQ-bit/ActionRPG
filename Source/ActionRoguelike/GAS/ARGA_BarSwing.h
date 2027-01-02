// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/ARBarSwing.h"
#include "GAS/ARGA_ClipMove.h"
#include "GAS/ARParkourProbe.h"
#include "ARGA_BarSwing.generated.h"

/** The clips of a swing, each of which starts in the pose that the one before it ends in. */
USTRUCT()
struct FARBarClips
{
	GENERATED_BODY()

	/** From a jump to the bar and down under it. */
	UPROPERTY(EditAnywhere, Category = "Bar Swing")
	TObjectPtr<UAnimSequenceBase> Catch;

	/** Straight up to the bar. */
	UPROPERTY(EditAnywhere, Category = "Bar Swing")
	TObjectPtr<UAnimSequenceBase> CatchStill;

	/** From under the bar on until the hands open. */
	UPROPERTY(EditAnywhere, Category = "Bar Swing")
	TObjectPtr<UAnimSequenceBase> Release;

	/** From under the bar back and forth until the body hangs still. */
	UPROPERTY(EditAnywhere, Category = "Bar Swing")
	TObjectPtr<UAnimSequenceBase> Settle;

	/** Loops while the body hangs. */
	UPROPERTY(EditAnywhere, Category = "Bar Swing")
	TObjectPtr<UAnimSequenceBase> Hang;

	/** From the hang back and forth once until the hands open. */
	UPROPERTY(EditAnywhere, Category = "Bar Swing")
	TObjectPtr<UAnimSequenceBase> SwingOff;

	/** The pose of the flight, without root motion. */
	UPROPERTY(EditAnywhere, Category = "Bar Swing")
	TObjectPtr<UAnimSequenceBase> Flight;
};

/**
 * Catches a bar (ARBarSwing::BarTag) that a jump flies to, swings under it and flies on while up is held, or else hangs from it until up or jump is pressed.
 * Its clips are set in a Blueprint; without them the capsule moves alone.
 */
UCLASS()
class ACTIONROGUELIKE_API UARGA_BarSwing : public UARGA_ClipMove
{
	GENERATED_BODY()

public:
	UARGA_BarSwing();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** Every frame up is held: on over the bar. */
	void SwingOn();

	/** The same for one press, which waits until the swing lets it. */
	void Leap();

	void LetGo();

	/** A jump from here would miss every bar, and one after at most RunUp (cm) more on this floor would not. */
	bool IsAhead(double RunUp) const;

protected:
	virtual void OnMoveDone() override;

	/** With the left foot ahead [0], and the same mirrored [1]. */
	UPROPERTY(EditDefaultsOnly, Category = "Bar Swing")
	FARBarClips Clips[2];

private:
	enum class EPhase : uint8
	{
		None,
		CatchingSwing,
		CatchingStill,
		Settling,
		Hanging,
		Releasing
	};

	/** The bar that a body from Feet on at Velocity (world) gets to first, and how. */
	bool FindBar(const ACharacter& Character, const FVector& Feet, const FVector& Velocity, FARSwingBar& OutBar, ARBarSwing::FCatch& OutCatch) const;
	/** A bar that is to be caught right now. */
	bool FindCatch(const ACharacter& Character, FARSwingBar& OutBar, ARBarSwing::FCatch& OutCatch) const;
	FVector At(const FVector2D& Place) const;
	FVector CenterAt(const FVector2D& Place) const;
	FVector2D Seen(const FVector& Way) const;
	void Hang();
	void StartRelease(UAnimSequenceBase* Clip, float StartTime);
	/** From StartTime to EndTime (s in Montage, which play in Seconds) the body goes to Feet: off at its own speed, there at the clip's. */
	void CarryTo(const FVector2D& Feet, UAnimMontage* Montage, float StartTime, float EndTime, float Seconds);
	/** Plays Clip, which has the feet at EndFeet when the next one takes over. Its blend brings the body to where the clip has it, or the hands would slide on the bar. */
	bool PlayOnBar(UAnimSequenceBase* Clip, float StartTime, float BlendIn, const FVector2D& EndFeet);
	/** How far Clip moves the body from one time to another. */
	FVector2D Travel(const UAnimSequenceBase& Clip, float From, float To) const;
	/** Where SwingOff has the body about where it is now, and about as fast. Unset while the swing is far from any such place. */
	TOptional<float> PickSwingStart() const;
	void Release();
	FVector2D GetReleaseVelocity() const;

	UFUNCTION()
	void HandleLanded(const FHitResult& Hit);

	FARSwingBar Bar;
	EPhase Phase = EPhase::None;
	/** Which of Clips plays. */
	int32 Side = 0;
	bool bPressed = false;
	/** Since when (world s) the hands are off Bar: it is not caught again at once. */
	double OffBarTime = -UE_BIG_NUMBER;
	TWeakObjectPtr<UAnimMontage> FlightMontage;
};
