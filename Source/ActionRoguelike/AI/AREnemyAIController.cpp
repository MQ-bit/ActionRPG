// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/AREnemyAIController.h"

#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Character/AREnemyCharacter.h"
#include "Core/ARGameMode.h"
#include "GenericTeamAgentInterface.h"
#include "ActionRoguelike.h"
#include "NavigationSystem.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISenseConfig_Damage.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Damage.h"
#include "Perception/AISense_Hearing.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

static TAutoConsoleVariable<int32> CVarAlertDebug(TEXT("ar.Alert.Debug"), 0, TEXT("1: show each enemy's alert state and gauge above its head."));

namespace
{
	/** Height (cm) above the floor at which a lying body is looked for: low cover hides it. */
	constexpr double LyingBodyHeight = 30.0;
}

AAREnemyAIController::AAREnemyAIController()
{
	SetPerceptionComponent(*CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception")));

	UAISenseConfig_Sight* Sight = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("SightConfig"));
	Sight->SightRadius = 1500.f;
	Sight->LoseSightRadius = 1800.f;
	Sight->PeripheralVisionAngleDegrees = 100.f;
	Sight->DetectionByAffiliation.bDetectEnemies = true;
	Sight->DetectionByAffiliation.bDetectNeutrals = false;
	Sight->DetectionByAffiliation.bDetectFriendlies = false;
	Sight->SetMaxAge(ARAI::TargetMemorySeconds);

	// The noise itself sets how far it carries (ARNoise::LoudnessForRadius); HearingRange is only the upper bound.
	UAISenseConfig_Hearing* Hearing = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("HearingConfig"));
	Hearing->HearingRange = ARNoise::HearingRangeCm;
	Hearing->DetectionByAffiliation.bDetectEnemies = true;
	Hearing->DetectionByAffiliation.bDetectNeutrals = false;
	Hearing->DetectionByAffiliation.bDetectFriendlies = false;
	Hearing->SetMaxAge(ARAI::NoiseMemorySeconds);

	GetPerceptionComponent()->ConfigureSense(*Sight);
	GetPerceptionComponent()->ConfigureSense(*Hearing);
	GetPerceptionComponent()->ConfigureSense(*CreateDefaultSubobject<UAISenseConfig_Damage>(TEXT("DamageConfig")));
	GetPerceptionComponent()->SetDominantSense(Sight->GetSenseImplementation());
}


void AAREnemyAIController::BeginPlay()
{
	Super::BeginPlay();

	GetPerceptionComponent()->OnTargetPerceptionUpdated.AddDynamic(this, &AAREnemyAIController::OnTargetPerceptionUpdated);
}

void AAREnemyAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(AlertTimer);
	Super::EndPlay(EndPlayReason);
}

void AAREnemyAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	// Perception decides who is an enemy from the controller's team, which follows the pawn.
	if (const IGenericTeamAgentInterface* TeamAgent = Cast<IGenericTeamAgentInterface>(InPawn))
	{
		SetGenericTeamId(TeamAgent->GetGenericTeamId());
		GetPerceptionComponent()->RequestStimuliListenerUpdate();
	}

	if (const AAREnemyCharacter* Enemy = Cast<AAREnemyCharacter>(InPawn))
	{
		if (UBehaviorTree* Tree = Enemy->GetBehaviorTree())
		{
			RunBehaviorTree(Tree);
		}
	}

	if (ACharacter* EnemyCharacter = Cast<ACharacter>(InPawn))
	{
		EnemyCharacter->GetCharacterMovement()->MaxWalkSpeed = CalmSpeed;
	}
	GetWorldTimerManager().SetTimer(AlertTimer, this, &AAREnemyAIController::AlertTimerTick, AlertTickSeconds, true);
}

void AAREnemyAIController::OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (!Actor)
	{
		return;
	}

	const TSubclassOf<UAISense> Sense = UAIPerceptionSystem::GetSenseClassForStimulus(this, Stimulus);
	if (Sense == UAISense_Hearing::StaticClass())
	{
		if (Stimulus.WasSuccessfullySensed())
		{
			HandleHeardNoise(Stimulus.StimulusLocation, ARNoise::RadiusForLoudness(Stimulus.Strength));
		}
		return;
	}
	if (Sense == UAISense_Damage::StaticClass())
	{
		if (Stimulus.WasSuccessfullySensed())
		{
			HandleDamaged(Stimulus.StimulusLocation);
		}
		return;
	}
	HandleSight(Actor, Stimulus.WasSuccessfullySensed(), Stimulus.StimulusLocation);
}

void AAREnemyAIController::HandleSight(AActor* Actor, bool bSensed, const FVector& Location)
{
	if (!Actor)
	{
		return;
	}
	if (bSensed)
	{
		SeenActor = Actor;
		SecondsUnseen = 0.f;
		return;
	}
	if (SeenActor.Get() != Actor)
	{
		return;
	}
	SeenActor.Reset();

	// The hunted player got away: search where it was last seen instead of following its live position.
	UBlackboardComponent* BlackboardComp = GetBlackboardComponent();
	if (BlackboardComp && BlackboardComp->GetValueAsObject(ARBlackboard::TargetActor) == Actor)
	{
		BlackboardComp->ClearValue(ARBlackboard::TargetActor);
		BlackboardComp->SetValueAsVector(ARBlackboard::LastKnownLocation, ToNavigable(Location));
	}
}

void AAREnemyAIController::AlertTimerTick()
{
	UpdateAlert(AlertTickSeconds);
}

void AAREnemyAIController::UpdateAlert(float Dt)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(AREnemyAI_UpdateAlert);
	const APawn* ControlledPawn = GetPawn();
	UBlackboardComponent* BlackboardComp = GetBlackboardComponent();
	if (!ControlledPawn || !BlackboardComp)
	{
		return;
	}
	if (IsUnconscious())
	{
		ShowAlert(ARAlert::EState::Unaware, 0.f);
		ShowBodyToAllies();
		return;
	}
	FoundBy.Reset();

	AActor* Seen = SeenActor.Get();
	const bool bSearching = BlackboardComp->IsVectorValueSet(ARBlackboard::LastKnownLocation);
	float FillRate = 0.f;
	if (Seen)
	{
		const FVector ToSeen = Seen->GetActorLocation() - ControlledPawn->GetActorLocation();
		const FVector Forward = ControlledPawn->GetActorForwardVector().GetSafeNormal2D();
		const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Forward, ToSeen.GetSafeNormal2D()), -1.f, 1.f)));
		const ACharacter* SeenCharacter = Cast<ACharacter>(Seen);
		const float Stealth = SeenCharacter && SeenCharacter->bIsCrouched ? AlertTuning.CrouchedStealth : 1.f;
		FillRate = ARAlert::FillPerSecond(ToSeen.Size(), Angle, Stealth, AlertTuning);
	}
	else
	{
		SecondsUnseen += Dt;
	}
	AlertGauge = ARAlert::StepGauge(AlertGauge, Seen != nullptr, FillRate, SecondsUnseen, bSearching, Dt, AlertTuning);

	if (Seen && !BlackboardComp->GetValueAsObject(ARBlackboard::TargetActor))
	{
		if (AlertGauge >= 1.f)
		{
			BlackboardComp->SetValueAsObject(ARBlackboard::TargetActor, Seen);
			BlackboardComp->ClearValue(ARBlackboard::InvestigateLocation);
			BlackboardComp->ClearValue(ARBlackboard::LastKnownLocation);
		}
		else
		{
			// Not sure yet: walk toward the glimpse (or move the search there). Small moves are ignored, each change restarts the look.
			const FName Key = bSearching ? ARBlackboard::LastKnownLocation : ARBlackboard::InvestigateLocation;
			const FVector Spot = Seen->GetActorLocation();
			if (!BlackboardComp->IsVectorValueSet(Key) || FVector::Dist(BlackboardComp->GetValueAsVector(Key), Spot) > InvestigateUpdateDistance)
			{
				BlackboardComp->SetValueAsVector(Key, ToNavigable(Spot));
				// The spot is a glimpse now, not the last noise: a new noise must not be compared against that old one.
				bInvestigatingNoise = bSearching && bInvestigatingNoise;
			}
		}
	}

	const ARAlert::EState NewState = ARAlert::DeriveState(BlackboardComp->GetValueAsObject(ARBlackboard::TargetActor) != nullptr,
		BlackboardComp->IsVectorValueSet(ARBlackboard::LastKnownLocation), BlackboardComp->IsVectorValueSet(ARBlackboard::InvestigateLocation), AlertGauge);
	if (NewState != AlertState)
	{
		UE_LOG(LogAR, Verbose, TEXT("[Alert] %s: %s -> %s (gauge %.2f)"), *GetNameSafe(ControlledPawn), ARAlert::StateName(AlertState), ARAlert::StateName(NewState), AlertGauge);
		if (NewState == ARAlert::EState::Alerted)
		{
			if (AARGameMode* GameMode = GetWorld()->GetAuthGameMode<AARGameMode>())
			{
				GameMode->NotifySpotted();
			}
		}
		AlertState = NewState;
		if (const ACharacter* EnemyCharacter = Cast<ACharacter>(ControlledPawn))
		{
			EnemyCharacter->GetCharacterMovement()->MaxWalkSpeed = AlertState == ARAlert::EState::Alerted ? AlertedSpeed : CalmSpeed;
		}
	}

	ShowAlert(AlertState, AlertGauge);

	if (CVarAlertDebug.GetValueOnGameThread() != 0)
	{
		DrawDebugString(GetWorld(), ControlledPawn->GetActorLocation() + FVector(0.f, 0.f, 120.f),
			FString::Printf(TEXT("%s %.2f"), ARAlert::StateName(AlertState), AlertGauge), nullptr, FColor::Orange, AlertTickSeconds * 1.5f);
	}
}

void AAREnemyAIController::ShowBodyToAllies()
{
	for (TActorIterator<AAREnemyAIController> It(GetWorld()); It; ++It)
	{
		if (*It != this && !FoundBy.Contains(*It) && It->NoticeBody(*GetPawn()))
		{
			FoundBy.Add(*It);
		}
	}
}

bool AAREnemyAIController::NoticeBody(const APawn& Fallen)
{
	const APawn* Self = GetPawn();
	UBlackboardComponent* BlackboardComp = GetBlackboardComponent();
	if (!Self || !BlackboardComp || IsUnconscious() || GetTeamAttitudeTowards(Fallen) != ETeamAttitude::Friendly)
	{
		return false;
	}
	if (SeenActor.IsValid() || BlackboardComp->GetValueAsObject(ARBlackboard::TargetActor)
		|| BlackboardComp->IsVectorValueSet(ARBlackboard::LastKnownLocation) || BlackboardComp->IsVectorValueSet(ARBlackboard::InvestigateLocation))
	{
		return false;
	}

	const FVector Body = Fallen.GetActorLocation() - FVector(0.0, 0.0, Fallen.GetSimpleCollisionHalfHeight() - LyingBodyHeight);
	const FVector ToBody = Body - Self->GetActorLocation();
	if (ToBody.Size() > AlertTuning.FarDistance || !ARAlert::InSightCone(Self->GetActorForwardVector(), ToBody, AlertTuning))
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ARNoticeBody), false, Self);
	Params.AddIgnoredActor(&Fallen);
	if (GetWorld()->LineTraceTestByChannel(Self->GetPawnViewLocation(), Body, ECC_Visibility, Params))
	{
		return false;
	}

	bInvestigatingNoise = false;
	BlackboardComp->SetValueAsVector(ARBlackboard::InvestigateLocation, ToNavigable(Body));
	UE_LOG(LogAR, Verbose, TEXT("[Alert] %s found %s knocked out"), *GetNameSafe(Self), *GetNameSafe(&Fallen));
	return true;
}

void AAREnemyAIController::ShowAlert(ARAlert::EState State, float Gauge)
{
	if (State == ShownState && FMath::Abs(Gauge - ShownGauge) < 0.01f)
	{
		return;
	}
	ShownState = State;
	ShownGauge = Gauge;
	if (AAREnemyCharacter* Enemy = Cast<AAREnemyCharacter>(GetPawn()))
	{
		Enemy->SetAlertDisplay(State, Gauge);
	}
}

bool AAREnemyAIController::IsUnconscious() const
{
	const AARCharacterBase* Body = Cast<AARCharacterBase>(GetPawn());
	return Body && Body->IsKnockedOut();
}

bool AAREnemyAIController::CanBeSurprisedFrom(const FVector& Location) const
{
	const APawn* Body = GetPawn();
	// Not AlertState: the timer updates it up to AlertTickSeconds after the hunt began or ended.
	const bool bHunting = GetBlackboardComponent() && GetBlackboardComponent()->GetValueAsObject(ARBlackboard::TargetActor);
	return Body && ARAlert::CanSurprise(bHunting, Body->GetActorForwardVector(), Location - Body->GetActorLocation(), AlertTuning);
}

FVector AAREnemyAIController::ToNavigable(const FVector& Location) const
{
	FNavLocation OnNav;
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (Nav && Nav->ProjectPointToNavigation(Location, OnNav, FVector(500.f, 500.f, 500.f)))
	{
		return OnNav.Location;
	}
	return Location;
}

void AAREnemyAIController::HandleHeardNoise(const FVector& Location, float RadiusCm)
{
	UBlackboardComponent* BlackboardComp = GetBlackboardComponent();
	if (BlackboardComp && BlackboardComp->GetValueAsObject(ARBlackboard::TargetActor))
	{
		return;
	}

	const UWorld* World = GetWorld();
	const APawn* ControlledPawn = GetPawn();
	if (!World || !ControlledPawn || IsUnconscious())
	{
		return;
	}

	// Searching: the noise is a better lead than the old spot, search there.
	if (BlackboardComp && BlackboardComp->IsVectorValueSet(ARBlackboard::LastKnownLocation))
	{
		// The hit's own impact noise arrives in the same perception update and must not pull the search off the attacker.
		if (World->GetTimeSeconds() - DamagedTime < HitNoiseIgnoreSeconds)
		{
			return;
		}
		BlackboardComp->SetValueAsVector(ARBlackboard::LastKnownLocation, ToNavigable(Location));
		return;
	}

	ARNoise::FARNoiseEvent Heard;
	Heard.Location = Location;
	Heard.Loudness = RadiusCm;
	Heard.Time = World->GetTimeSeconds();

	// A noise still waiting to be investigated is replaced only by a stronger one; once the tree has looked (key cleared) any noise counts.
	const bool bPending = BlackboardComp ? BlackboardComp->IsVectorValueSet(ARBlackboard::InvestigateLocation) && bInvestigatingNoise : bHasHeardNoise;
	if (bPending)
	{
		const TArray<ARNoise::FARNoiseEvent> Candidates = { LastHeardNoise, Heard };
		if (ARNoise::PickNoiseToInvestigate(ControlledPawn->GetActorLocation(), Candidates, Heard.Time, ARAI::NoiseMemorySeconds) != 1)
		{
			return;
		}
	}

	LastHeardNoise = Heard;
	bHasHeardNoise = true;
	bInvestigatingNoise = true;
	if (BlackboardComp)
	{
		BlackboardComp->SetValueAsVector(ARBlackboard::InvestigateLocation, ToNavigable(Location));
	}
	UE_LOG(LogAR, Verbose, TEXT("[Noise] %s heard %.0f cm noise at %s (%.0f cm away)"), *GetNameSafe(ControlledPawn), RadiusCm, *Location.ToCompactString(),
		FVector::Dist(ControlledPawn->GetActorLocation(), Location));
}

bool AAREnemyAIController::GetLastHeardNoise(ARNoise::FARNoiseEvent& OutNoise) const
{
	OutNoise = LastHeardNoise;
	return bHasHeardNoise;
}

void AAREnemyAIController::HandleDamaged(const FVector& FromLocation)
{
	UBlackboardComponent* BlackboardComp = GetBlackboardComponent();
	if (!BlackboardComp || BlackboardComp->GetValueAsObject(ARBlackboard::TargetActor))
	{
		return;
	}
	// A full gauge: once the search there shows the attacker, the hunt starts at once.
	AlertGauge = 1.f;
	SecondsUnseen = 0.f;
	DamagedTime = GetWorld()->GetTimeSeconds();
	bInvestigatingNoise = false;
	BlackboardComp->ClearValue(ARBlackboard::InvestigateLocation);
	BlackboardComp->SetValueAsVector(ARBlackboard::LastKnownLocation, ToNavigable(FromLocation));
	UE_LOG(LogAR, Verbose, TEXT("[Damage] %s was hit from %s"), *GetNameSafe(GetPawn()), *FromLocation.ToCompactString());
}