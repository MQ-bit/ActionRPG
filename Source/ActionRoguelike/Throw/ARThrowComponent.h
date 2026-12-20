// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ARThrowComponent.generated.h"

class AARThrowable;
class UAnimMontage;
class UAudioComponent;
class UARThrowStyle;
class UCameraShakeBase;
class UInstancedStaticMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class USoundBase;
class UStaticMesh;

/**
 * Pulls a nearby AARThrowable to the owner's hand, aims it and launches it. While aiming it draws the arc to the point under the camera
 * as a row of small spheres. It ticks only while it holds a prop or aims. The launch uses ARThrow::LaunchToward from GetReleaseLocation,
 * so the preview and the launched prop share one path. The launch itself runs in UARGA_Throw, which reads the target from GetPendingTarget.
 */
UCLASS(ClassGroup = (AR), meta = (BlueprintSpawnableComponent))
class ACTIONROGUELIKE_API UARThrowComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UARThrowComponent();

	/** Takes FindGrabTarget's throwable; it then flies to the hand. False when there is none. */
	bool GrabTarget();

	/**
	 * The resting throwable a pull would take now: within PullRange, in the owner's sight, best by ARThrow::GrabScore from the view (the
	 * camera for a player), so the one nearest the screen centre. Null when there is none. While nothing is held or aimed, it is highlighted.
	 */
	AARThrowable* FindGrabTarget() const;

	/** A held throwable goes back to where it lay. */
	void DropHeld();

	AARThrowable* GetHeld() const { return Held; }

	/**
	 * Aiming also plays the equipped style's hold: HoldStartMontage once, then HoldMontage looping until StopAim. An aim begun standing
	 * still uses the style's full-body (standing) hold montages where it has them; a move, or a turn past StandingTurnToleranceDegrees,
	 * hands the hold over to its upper-body montage at the same position and blends the legs back to the locomotion.
	 */
	void StartAim();
	void StopAim();
	bool IsAiming() const { return bAiming; }
	/** False while (or after) an aim is on the upper-body hold (it moved or turned): a throw then must not snap the legs back to the stance. */
	bool ThrowMayStand() const { return bAiming ? bStandingHold : bLastAimStanding; }

	/**
	 * Where the held prop's centre should fly so its side meets the point under the camera's center: that point lifted off the
	 * surface by the prop's flight radius (a trace of AimTraceDistance), or the trace end when it hits nothing.
	 */
	FVector GetAimTarget() const;

	/** Where a prop leaves the owner: the style's ReleaseOffset in the owner's frame, pulled back short of anything in between. */
	FVector GetReleaseLocation() const;

	/** Where a held prop hovers: at the style's HoldOffset while aiming, else (during the throw) at the release location. */
	FVector GetHoverLocation() const;

	/** The equipped way to throw (UARGA_Throw equips its first style), or the class defaults while none is. Never null. */
	const UARThrowStyle* GetStyle() const;
	void SetStyle(const UARThrowStyle* NewStyle) { Style = NewStyle; }
	FVector GetLaunchVelocity(const FVector& Target) const;

	/** bFollowsReticle: a throw released from an aim, which goes where the reticle points when the prop leaves (GetReleaseTarget). */
	void SetPendingTarget(const FVector& Target, bool bFollowsReticle = false)
	{
		PendingTarget = Target;
		bPendingFollowsReticle = bFollowsReticle;
	}
	const FVector& GetPendingTarget() const { return PendingTarget; }
	/** Where the throw goes as the prop leaves: the reticle's point now for an aimed throw (the view may turn during the windup), else the pending target. */
	FVector GetReleaseTarget() const { return bPendingFollowsReticle ? GetAimTarget() : PendingTarget; }

	/** On the ground, not crouched, no move input and slower than MaxSpeed (cm/s). */
	static bool IsStandingStill(const AActor* Owner, float MaxSpeed);

	/** Launches the held throwable at Target from GetReleaseLocation. Null when nothing is held. */
	AARThrowable* Throw(const FVector& Target);

	/** A throw has started: over SecondsToRelease the held prop draws back WindupPullCm towards the body, then is thrown forward to the release point. */
	void BeginWindup(float SecondsToRelease);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	void UpdatePreview();
	void UpdateHighlight();
	void SetHighlighted(AARThrowable* Prop);
	void UpdateTickEnabled();
	/** Moves the held prop: the pull, then the hover (drift and slow spin), or the wind-up of a throw. */
	void UpdateHeld(float DeltaTime);
	/**
	 * Offset in the owner's frame, pushed forward by the held prop's radius so a bulky prop clears the hands, or where a sphere the held
	 * prop's size, swept to it from the owner, first touches the world.
	 */
	FVector OffsetInReach(const FVector& Offset) const;
	void PlayHold(UAnimMontage* Montage, float Position = 0.f);
	/** The hold montage to play next: the start or the loop, standing while bStandingHold. */
	UAnimMontage* GetHoldMontage(bool bStart) const;
	void UpdateStandingHold();
	void OnHoldStartBlendingOut(UAnimMontage* Montage, bool bInterrupted);
	void StopHoldEffects();

	/** How far (cm) from the owner a throwable can be pulled. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float PullRange = 1200.f;

	/** Choosing what to pull (ARThrow::GrabScore): each meter of distance counts as this many degrees off the screen centre. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float GrabDegreesPerMeter = 3.f;

	/** How often (s) the highlight moves to the current FindGrabTarget. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.02"))
	float HighlightIntervalSeconds = 0.1f;

	/** How fast a held throwable follows its hover point once the pull is over (FMath::VInterpTo speed). */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.1"))
	float PullInterpSpeed = 12.f;

	/** Pull duration: the distance at PullSpeed (cm/s), kept within MinPullSeconds..MaxPullSeconds. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel", meta = (ClampMin = "1"))
	float PullSpeed = 1000.f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel", meta = (ClampMin = "0.05"))
	float MinPullSeconds = 0.65f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel", meta = (ClampMin = "0.05"))
	float MaxPullSeconds = 1.0f;

	/** How high a pulled prop rises off the ground before it flies to the hand, and how far it passes the hand before settling (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel", meta = (ClampMin = "0"))
	float PullLiftCm = 40.f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel", meta = (ClampMin = "0"))
	float PullOvershootCm = 8.f;

	/** Drift of a held prop around its hover point (cm per axis), its spin (deg/s) and tilt (deg). */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel", meta = (ClampMin = "0"))
	float HoverDriftCm = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel")
	float HoverSpinDegreesPerSecond = 35.f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel", meta = (ClampMin = "0"))
	float HoverTiltDegrees = 6.f;

	/** How far (cm) a throw draws the prop back towards the body before throwing it forward. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel", meta = (ClampMin = "0"))
	float WindupPullCm = 18.f;

	/** Played on the thrower's camera as the prop leaves. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel")
	TSubclassOf<UCameraShakeBase> ReleaseShake;

	/** Played where a pull starts, looped on the prop while it is held (at HoldLoopVolume, faded in and out), and where it is launched. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Sound")
	TObjectPtr<USoundBase> PullSound;

	UPROPERTY(EditDefaultsOnly, Category = "Throw|Sound")
	TObjectPtr<USoundBase> HoldLoopSound;

	UPROPERTY(EditDefaultsOnly, Category = "Throw|Sound", meta = (ClampMin = "0"))
	float HoldLoopVolume = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw|Sound")
	TObjectPtr<USoundBase> LaunchSound;

	/** Effect attached to a held prop until it is thrown or dropped. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Feel")
	TObjectPtr<UNiagaraSystem> HoldEffect;

	/** Launch speed (cm/s). Under FlightGravityScale > 0 the path is the lower arc through the target at this speed. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "1"))
	float ThrowSpeed = 6000.f;

	/**
	 * World gravity's share on a thrown prop in flight. 0: it flies like a bullet, on the straight line from the hand to the point
	 * under the reticle; above 0, a lob that arcs over that line.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0", ClampMax = "1"))
	float FlightGravityScale = 0.f;

	/** How far the reticle's point is looked for (cm); a throw at open sky flies at the point this far out. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float AimTraceDistance = 10000.f;

	/** Above this speed (cm/s) an aim does not count as standing still. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Standing", meta = (ClampMin = "0"))
	float StandingMaxSpeed = 10.f;

	/** Turn (deg) from the aim's start yaw that ends a standing hold; kept at or under the aim turn-in-place threshold. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Standing", meta = (ClampMin = "0"))
	float StandingTurnToleranceDegrees = 15.f;

	/** Seconds the legs take to blend back to the locomotion when a standing hold hands over. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Standing", meta = (ClampMin = "0"))
	float LegsBlendOutSeconds = 0.25f;

	/** Mesh of the arc dots and the landing marker (engine sphere by default). */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Preview")
	TObjectPtr<UStaticMesh> PreviewMesh;

	/** How far ahead the preview looks (s) and its step between dots (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Throw|Preview", meta = (ClampMin = "0.1"))
	float PreviewSeconds = 2.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw|Preview", meta = (ClampMin = "0.01"))
	float PreviewStepSeconds = 0.05f;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Preview;

	UPROPERTY(Transient)
	TObjectPtr<AARThrowable> Held;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> HoldAudio;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> HoldFx;

	UPROPERTY(Transient)
	TObjectPtr<const UARThrowStyle> Style;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> PlayingHold;

	TWeakObjectPtr<AARThrowable> Highlighted;
	FTimerHandle HighlightTimer;

	bool bAiming = false;
	bool bStandingHold = false;
	bool bLastAimStanding = true;
	double StandingHoldYaw = 0.0;
	FVector PendingTarget = FVector::ZeroVector;
	bool bPendingFollowsReticle = false;

	/** The held prop's motion: pull progress, time since the pull ended, time since the grab (spin) and the throw's wind-up (-1: none). */
	FVector PullFrom = FVector::ZeroVector;
	float PullSeconds = 0.f;
	float PullDuration = 0.f;
	/** How fast the pull runs; above 1 when a throw is released before the pull is done. */
	float PullRate = 1.f;
	float HoverSeconds = 0.f;
	float HeldSeconds = 0.f;
	FRotator HeldRestRotation = FRotator::ZeroRotator;
	FVector WindupFrom = FVector::ZeroVector;
	float WindupSeconds = -1.f;
	float WindupDuration = 0.f;
};
