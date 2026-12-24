// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Core/ARAlert.h"
#include "Core/ARNoise.h"
#include "AREnemyAIController.generated.h"

struct FAIStimulus;

/** Blackboard key names written by the controller. The behavior tree assets must define keys with these names. */
namespace ARBlackboard
{
	/** The player being hunted (Object). Set only when the alert gauge is full. */
	inline const FName TargetActor = TEXT("TargetActor");
	/** A spot to walk to and look at (Vector): a heard noise or where the player was glimpsed. Cleared by the tree when it has looked. */
	inline const FName InvestigateLocation = TEXT("InvestigateLocation");
	/** Where the hunted player was last seen (Vector). The tree searches around it, then clears it. */
	inline const FName LastKnownLocation = TEXT("LastKnownLocation");
	/** The next spot of a search (Vector), written by BTTask_ARFindSearchPoint. */
	inline const FName SearchPoint = TEXT("SearchPoint");
	/** The patrol point being walked to (Vector), written by BTTask_ARNextPatrolPoint. */
	inline const FName PatrolLocation = TEXT("PatrolLocation");
	/** Where to face at that point (Vector). */
	inline const FName PatrolLookAt = TEXT("PatrolLookAt");
}

namespace ARAI
{
	/** Sight stimulus max age (perception memory). The hunt itself ends at once when sight is lost: the enemy searches instead. */
	inline constexpr float TargetMemorySeconds = 5.f;
	/** How long a heard noise can still be replaced only by a stronger one (loudness - distance), see ARNoise::PickNoiseToInvestigate. */
	inline constexpr float NoiseMemorySeconds = 5.f;
}

/**
 * Runs the behavior tree set on the possessed AAREnemyCharacter and drives its alert (rules in Core/ARAlert.h):
 * a seen player fills the alert gauge and is investigated, a full gauge starts the hunt (TargetActor), losing sight of the hunted
 * player starts a search around where it was last seen. Heard noises are investigated (or move the search), and so is a knocked out
 * ally in sight when there is no trace of the player. Hostile means a different team, see ARTeam.
 */
UCLASS()
class ACTIONROGUELIKE_API AAREnemyAIController : public AAIController
{
	GENERATED_BODY()

public:
	AAREnemyAIController();

	/**
	 * A hostile noise of RadiusCm was heard at Location. Ignored while hunting; moves the search while searching; otherwise it becomes
	 * the spot to investigate unless the current one (still waiting, younger than ARAI::NoiseMemorySeconds) is stronger. Public for tests.
	 */
	void HandleHeardNoise(const FVector& Location, float RadiusCm);

	/** Sight of Actor began (bSensed) or ended at Location. Public for tests; perception calls it. */
	void HandleSight(AActor* Actor, bool bSensed, const FVector& Location);

	/** Damaged by an attacker at FromLocation (damage sense): unless hunting, it searches there with a full alert gauge. Public for tests. */
	void HandleDamaged(const FVector& FromLocation);

	/** Advances the alert gauge by Dt and applies the result (target, spot to investigate, speed). Runs on a timer; public for tests. */
	void UpdateAlert(float Dt);

	/** The noise picked last by HandleHeardNoise; false if none was picked yet. */
	bool GetLastHeardNoise(ARNoise::FARNoiseEvent& OutNoise) const;

	/** A shot from Location would surprise the pawn, see ARAlert::CanSurprise. */
	bool CanBeSurprisedFrom(const FVector& Location) const;

	float GetAlertGauge() const { return AlertGauge; }
	ARAlert::EState GetAlertState() const { return AlertState; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnPossess(APawn* InPawn) override;

	UFUNCTION()
	void OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	void AlertTimerTick();

	/** The pawn is knocked out: it neither sees nor hears, and its alert stands still. */
	bool IsUnconscious() const;

	/** The unconscious pawn is what allies may find, so nothing is checked while everyone is on their feet. */
	void ShowBodyToAllies();

	/** Investigates the knocked out Fallen if this enemy sees it and has no trace of the player to follow. */
	bool NoticeBody(const APawn& Fallen);

	/** Shows the state on the enemy's marker, only when it changed (gauge in 1% steps) so the widget is not rebuilt every tick. */
	void ShowAlert(ARAlert::EState State, float Gauge);

	/** Location on the nav mesh near Location (within 5 m), or Location itself: MoveTo fails on a point off the nav mesh. */
	FVector ToNavigable(const FVector& Location) const;

	UPROPERTY(EditDefaultsOnly, Category = "Alert")
	FARAlertTuning AlertTuning;

	/** Walk speed (cm/s) while unaware, suspicious or searching. */
	UPROPERTY(EditDefaultsOnly, Category = "Alert", meta = (ClampMin = "0"))
	float CalmSpeed = 200.f;

	/** Run speed (cm/s) while hunting. */
	UPROPERTY(EditDefaultsOnly, Category = "Alert", meta = (ClampMin = "0"))
	float AlertedSpeed = 450.f;

	/** A glimpsed player farther than this (cm) from the current spot to investigate moves the spot (closer moves would restart the look). */
	UPROPERTY(EditDefaultsOnly, Category = "Alert", meta = (ClampMin = "0"))
	float InvestigateUpdateDistance = 150.f;

	static constexpr float AlertTickSeconds = 0.1f;

	TWeakObjectPtr<AActor> SeenActor;
	float AlertGauge = 0.f;
	float SecondsUnseen = 0.f;
	ARAlert::EState AlertState = ARAlert::EState::Unaware;

	/** What the enemy's marker last showed. */
	ARAlert::EState ShownState = ARAlert::EState::Unaware;
	float ShownGauge = 0.f;
	FTimerHandle AlertTimer;

	ARNoise::FARNoiseEvent LastHeardNoise;
	bool bHasHeardNoise = false;
	/** The spot to investigate came from LastHeardNoise (not from a glimpse), so a new noise must beat that noise to replace it. */
	bool bInvestigatingNoise = false;

	/** Allies that have found the pawn during this knockout: each comes once. */
	TSet<TWeakObjectPtr<AAREnemyAIController>> FoundBy;

	/** World time of the last HandleDamaged; for HitNoiseIgnoreSeconds after it a noise does not move the search. */
	double DamagedTime = -1.0e9;
	static constexpr double HitNoiseIgnoreSeconds = 0.5;
};
