// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/AREnemyAIController.h"

#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Character/AREnemyCharacter.h"
#include "GenericTeamAgentInterface.h"
#include "ActionRoguelike.h"
#include "NavigationSystem.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Hearing.h"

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
	GetPerceptionComponent()->SetDominantSense(Sight->GetSenseImplementation());
}

void AAREnemyAIController::BeginPlay()
{
	Super::BeginPlay();

	GetPerceptionComponent()->OnTargetPerceptionUpdated.AddDynamic(this, &AAREnemyAIController::OnTargetPerceptionUpdated);
	GetPerceptionComponent()->OnTargetPerceptionForgotten.AddDynamic(this, &AAREnemyAIController::OnTargetPerceptionForgotten);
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
}

void AAREnemyAIController::OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	// Not named "Blackboard": that hides AAIController::Blackboard.
	UBlackboardComponent* BlackboardComp = GetBlackboardComponent();
	if (!BlackboardComp || !Actor)
	{
		return;
	}

	if (!Stimulus.WasSuccessfullySensed())
	{
		return;
	}

	const TSubclassOf<UAISense> Sense = UAIPerceptionSystem::GetSenseClassForStimulus(this, Stimulus);
	if (Sense == UAISense_Hearing::StaticClass())
	{
		HandleHeardNoise(Stimulus.StimulusLocation, ARNoise::RadiusForLoudness(Stimulus.Strength));
		return;
	}

	// Sight. Losing sight keeps the target; it is dropped when perception forgets it (ARAI::TargetMemorySeconds after its last stimulus,
	// so an enemy that keeps hearing the player keeps hunting it). A seen target replaces any noise to investigate.
	BlackboardComp->SetValueAsObject(ARBlackboard::TargetActor, Actor);
	BlackboardComp->ClearValue(ARBlackboard::NoiseLocation);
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
	if (!World || !ControlledPawn)
	{
		return;
	}

	ARNoise::FARNoiseEvent Heard;
	Heard.Location = Location;
	Heard.Loudness = RadiusCm;
	Heard.Time = World->GetTimeSeconds();

	// A noise still waiting to be investigated is replaced only by a stronger one; once the tree has looked (key cleared) any noise counts.
	const bool bPending = BlackboardComp ? BlackboardComp->IsVectorValueSet(ARBlackboard::NoiseLocation) : bHasHeardNoise;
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
	if (BlackboardComp)
	{
		// A noise off the nav mesh (on a box after a mantle, at a wall) is looked at from the nearest walkable spot; MoveTo fails on the raw point.
		FVector Goal = Location;
		FNavLocation OnNav;
		const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		if (Nav && Nav->ProjectPointToNavigation(Location, OnNav, FVector(500.f, 500.f, 500.f)))
		{
			Goal = OnNav.Location;
		}
		BlackboardComp->SetValueAsVector(ARBlackboard::NoiseLocation, Goal);
	}
	UE_LOG(LogAR, Verbose, TEXT("[Noise] %s heard %.0f cm noise at %s (%.0f cm away)"), *GetNameSafe(ControlledPawn), RadiusCm, *Location.ToCompactString(),
		FVector::Dist(ControlledPawn->GetActorLocation(), Location));
}

bool AAREnemyAIController::GetLastHeardNoise(ARNoise::FARNoiseEvent& OutNoise) const
{
	OutNoise = LastHeardNoise;
	return bHasHeardNoise;
}

void AAREnemyAIController::OnTargetPerceptionForgotten(AActor* Actor)
{
	UBlackboardComponent* BlackboardComp = GetBlackboardComponent();
	if (BlackboardComp && Actor && BlackboardComp->GetValueAsObject(ARBlackboard::TargetActor) == Actor)
	{
		BlackboardComp->ClearValue(ARBlackboard::TargetActor);
	}
}
