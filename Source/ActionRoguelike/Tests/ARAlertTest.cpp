// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AbilitySystemComponent.h"
#include "AI/ARAIAssetLibrary.h"
#include "AI/AREnemyAIController.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "Character/AREnemyCharacter.h"
#include "Character/ARPlayerCharacter.h"
#include "Core/ARAlert.h"
#include "BrainComponent.h"
#include "Engine/World.h"
#include "GAS/ARGA_BasicAttack.h"
#include "GAS/ARGE_Damage.h"
#include "GAS/ARGameplayTags.h"
#include "GameFramework/CharacterMovementComponent.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAlertFillTest, "ActionRoguelike.Alert.FillRate", AR_TEST_FLAGS)
bool FARAlertFillTest::RunTest(const FString& Parameters)
{
	// Defaults: 0.3 s at <= 300 cm, 3 s at >= 1500 cm, half speed at the 100 deg edge.
	const FARAlertTuning T;
	TestEqual(TEXT("near, straight ahead: full in 0.3 s"), ARAlert::FillPerSecond(100.f, 0.f, 1.f, T), 1.f / 0.3f, 0.001f);
	TestEqual(TEXT("at the near distance"), ARAlert::FillPerSecond(300.f, 0.f, 1.f, T), 1.f / 0.3f, 0.001f);
	TestEqual(TEXT("halfway (900 cm): 1.65 s"), ARAlert::FillPerSecond(900.f, 0.f, 1.f, T), 1.f / 1.65f, 0.001f);
	TestEqual(TEXT("far: full in 3 s"), ARAlert::FillPerSecond(1500.f, 0.f, 1.f, T), 1.f / 3.f, 0.001f);
	TestEqual(TEXT("beyond far stays at 3 s"), ARAlert::FillPerSecond(4000.f, 0.f, 1.f, T), 1.f / 3.f, 0.001f);
	TestEqual(TEXT("cone edge is half as fast"), ARAlert::FillPerSecond(1500.f, 100.f, 1.f, T), 0.5f / 3.f, 0.001f);
	TestEqual(TEXT("halfway to the edge: x0.75"), ARAlert::FillPerSecond(1500.f, -50.f, 1.f, T), 0.75f / 3.f, 0.001f);
	TestEqual(TEXT("stealth scales it"), ARAlert::FillPerSecond(1500.f, 0.f, 0.5f, T), 0.5f / 3.f, 0.001f);
	TestEqual(TEXT("no negative stealth"), ARAlert::FillPerSecond(1500.f, 0.f, -1.f, T), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAlertStepTest, "ActionRoguelike.Alert.GaugeStep", AR_TEST_FLAGS)
bool FARAlertStepTest::RunTest(const FString& Parameters)
{
	const FARAlertTuning T;
	TestEqual(TEXT("seen: fills"), ARAlert::StepGauge(0.2f, true, 2.f, 0.f, false, 0.1f, T), 0.4f, 0.001f);
	TestEqual(TEXT("seen: capped at 1"), ARAlert::StepGauge(0.9f, true, 2.f, 0.f, false, 0.1f, T), 1.f);
	TestEqual(TEXT("unseen inside the 1 s delay: kept"), ARAlert::StepGauge(0.5f, false, 0.f, 0.9f, false, 0.1f, T), 0.5f);
	TestEqual(TEXT("unseen after the delay: -0.25/s"), ARAlert::StepGauge(0.5f, false, 0.f, 1.f, false, 1.f, T), 0.25f, 0.001f);
	TestEqual(TEXT("searching drops slower: -0.1/s"), ARAlert::StepGauge(0.5f, false, 0.f, 1.f, true, 1.f, T), 0.4f, 0.001f);
	TestEqual(TEXT("never below 0"), ARAlert::StepGauge(0.1f, false, 0.f, 5.f, false, 1.f, T), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAlertStateTest, "ActionRoguelike.Alert.DeriveState", AR_TEST_FLAGS)
bool FARAlertStateTest::RunTest(const FString& Parameters)
{
	using ARAlert::EState;
	TestTrue(TEXT("nothing: unaware"), ARAlert::DeriveState(false, false, false, 0.f) == EState::Unaware);
	TestTrue(TEXT("some gauge: suspicious"), ARAlert::DeriveState(false, false, false, 0.1f) == EState::Suspicious);
	TestTrue(TEXT("a spot to check: suspicious"), ARAlert::DeriveState(false, false, true, 0.f) == EState::Suspicious);
	TestTrue(TEXT("last known location: searching"), ARAlert::DeriveState(false, true, true, 0.5f) == EState::Searching);
	TestTrue(TEXT("target wins over everything"), ARAlert::DeriveState(true, true, true, 1.f) == EState::Alerted);
	return true;
}

namespace
{
	/** Enemy at the origin facing +X with the project blackboard, and a player; the timer is not ticked, tests call UpdateAlert. */
	struct FARAlertFixture
	{
		FTestWorldWrapper WorldWrapper;
		AAREnemyCharacter* Enemy = nullptr;
		AAREnemyAIController* Controller = nullptr;
		AARPlayerCharacter* Player = nullptr;
		UBlackboardComponent* Blackboard = nullptr;

		bool Init(FAutomationTestBase& Test, const FVector& PlayerLocation)
		{
			if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
			{
				WorldWrapper.ForwardErrorMessages(&Test);
				return false;
			}
			UWorld* World = WorldWrapper.GetTestWorld();
			World->CreateAISystem();

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Enemy = World->SpawnActor<AAREnemyCharacter>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
			Player = World->SpawnActor<AARPlayerCharacter>(PlayerLocation, FRotator::ZeroRotator, Params);
			Controller = Enemy ? Cast<AAREnemyAIController>(Enemy->GetController()) : nullptr;
			if (!Test.TestNotNull(TEXT("enemy AI controller"), Controller) || !Test.TestNotNull(TEXT("player"), Player))
			{
				return false;
			}

			UBlackboardData* Data = NewObject<UBlackboardData>(GetTransientPackage());
			UARAIAssetLibrary::SetupEnemyBlackboard(Data);
			return Test.TestTrue(TEXT("blackboard in use"), Controller->UseBlackboard(Data, Blackboard)) && Test.TestNotNull(TEXT("blackboard"), Blackboard);
		}

		void Run(float Seconds)
		{
			for (float T = 0.f; T < Seconds - KINDA_SMALL_NUMBER; T += 0.1f)
			{
				Controller->UpdateAlert(0.1f);
			}
		}

		float Speed() const { return Enemy->GetCharacterMovement()->MaxWalkSpeed; }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAlertSurpriseTest, "ActionRoguelike.Alert.CanSurprise", AR_TEST_FLAGS)
bool FARAlertSurpriseTest::RunTest(const FString& Parameters)
{
	const FARAlertTuning T;
	const auto From = [&T](float Degrees, ARAlert::EState State)
	{
		const FVector Forward(0.f, 1.f, 0.f);
		return ARAlert::CanSurprise(State, Forward, Forward.RotateAngleAxis(Degrees, FVector::UpVector) * 500.f + FVector(0.f, 0.f, 200.f), T);
	};
	TestTrue(TEXT("from behind"), From(180.f, ARAlert::EState::Unaware));
	TestTrue(TEXT("just outside the sight cone, either side"), From(101.f, ARAlert::EState::Unaware) && From(-101.f, ARAlert::EState::Unaware));
	TestFalse(TEXT("just inside the sight cone"), From(99.f, ARAlert::EState::Unaware) || From(-99.f, ARAlert::EState::Unaware));
	TestFalse(TEXT("from the front"), From(0.f, ARAlert::EState::Unaware));
	TestTrue(TEXT("from behind while suspicious or searching"), From(180.f, ARAlert::EState::Suspicious) && From(180.f, ARAlert::EState::Searching));
	TestFalse(TEXT("from behind while hunting"), From(180.f, ARAlert::EState::Alerted));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAlertMarkerTest, "ActionRoguelike.Alert.Marker", AR_TEST_FLAGS)
bool FARAlertMarkerTest::RunTest(const FString& Parameters)
{
	using namespace ARAlert;
	TestFalse(TEXT("unaware with an empty gauge: hidden"), MarkerFor(EState::Unaware, 0.f).bVisible);

	const FMarker Glimpse = MarkerFor(EState::Suspicious, 0.f);
	TestTrue(TEXT("suspicious with an empty gauge (heard a noise): shown"), Glimpse.bVisible && Glimpse.Glyph == TEXT('?'));
	TestTrue(TEXT("empty gauge: yellow"), Glimpse.Color.Equals(MarkerYellow));

	const FMarker Half = MarkerFor(EState::Suspicious, 0.5f);
	TestEqual(TEXT("bar follows the gauge"), Half.Fill, 0.5f);
	TestTrue(TEXT("half full: between yellow and orange"), Half.Color.Equals(FMath::Lerp(MarkerYellow, MarkerOrange, 0.5f)));

	const FMarker Search = MarkerFor(EState::Searching, 0.3f);
	TestTrue(TEXT("searching: orange '?'"), Search.bVisible && Search.Glyph == TEXT('?') && Search.Color.Equals(MarkerOrange) && Search.Fill == 0.3f);

	const FMarker Hunt = MarkerFor(EState::Alerted, 0.2f);
	TestTrue(TEXT("alerted: full red '!'"), Hunt.bVisible && Hunt.Glyph == TEXT('!') && Hunt.Fill == 1.f && Hunt.Color.Equals(MarkerRed));
	TestEqual(TEXT("gauge is clamped"), MarkerFor(EState::Suspicious, 1.7f).Fill, 1.f);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAlertNearTest, "ActionRoguelike.Alert.NearPlayerIsSpottedQuickly", AR_TEST_FLAGS)
bool FARAlertNearTest::RunTest(const FString& Parameters)
{
	FARAlertFixture F;
	if (!F.Init(*this, FVector(300.f, 0.f, 0.f)))
	{
		return false;
	}
	TestEqual(TEXT("calm walk speed after possession"), F.Speed(), 200.f);
	TestFalse(TEXT("no marker while unaware"), F.Enemy->GetAlertMarker().bVisible);

	F.Controller->HandleSight(F.Player, true, F.Player->GetActorLocation());
	F.Run(0.2f);
	TestTrue(TEXT("0.2 s: suspicious, not hunting yet"), F.Controller->GetAlertState() == ARAlert::EState::Suspicious && !F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor));
	TestTrue(TEXT("walks toward the glimpse"), F.Blackboard->IsVectorValueSet(ARBlackboard::InvestigateLocation));
	TestTrue(TEXT("marker shows '?' with the gauge"), F.Enemy->GetAlertMarker().bVisible && F.Enemy->GetAlertMarker().Glyph == TEXT('?')
		&& FMath::IsNearlyEqual(F.Enemy->GetAlertMarker().Fill, F.Controller->GetAlertGauge(), 0.01f));

	F.Run(0.2f);
	TestTrue(TEXT("0.4 s: hunting"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor) == F.Player);
	TestTrue(TEXT("alerted"), F.Controller->GetAlertState() == ARAlert::EState::Alerted);
	TestFalse(TEXT("the spot to check is dropped"), F.Blackboard->IsVectorValueSet(ARBlackboard::InvestigateLocation));
	TestEqual(TEXT("runs while hunting"), F.Speed(), 450.f);
	TestTrue(TEXT("marker shows '!'"), F.Enemy->GetAlertMarker().Glyph == TEXT('!'));
	TestTrue(TEXT("marker on screen"), F.Enemy->IsAlertMarkerShown());
	F.Enemy->SetLockedOn(true);
	TestFalse(TEXT("locked on: the lock-on marker replaces it"), F.Enemy->IsAlertMarkerShown());
	F.Enemy->SetLockedOn(false);
	TestTrue(TEXT("unlocked: back"), F.Enemy->IsAlertMarkerShown());

	// Lost sight: no more live tracking, search the last known location.
	const FVector LastSeen(320.f, 10.f, 0.f);
	F.Controller->HandleSight(F.Player, false, LastSeen);
	F.Run(0.1f);
	TestNull(TEXT("target dropped at once"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor));
	TestTrue(TEXT("searching where it was last seen"), F.Controller->GetAlertState() == ARAlert::EState::Searching
		&& F.Blackboard->GetValueAsVector(ARBlackboard::LastKnownLocation).Equals(LastSeen));
	TestEqual(TEXT("walks while searching"), F.Speed(), 200.f);
	TestTrue(TEXT("marker back to an orange '?'"), F.Enemy->GetAlertMarker().Glyph == TEXT('?') && F.Enemy->GetAlertMarker().Color.Equals(ARAlert::MarkerOrange));

	// A noise during the search moves it.
	const FVector Noise(-500.f, 200.f, 0.f);
	F.Controller->HandleHeardNoise(Noise, 1200.f);
	TestTrue(TEXT("the noise moves the search"), F.Blackboard->GetValueAsVector(ARBlackboard::LastKnownLocation).Equals(Noise));
	TestFalse(TEXT("not an investigation while searching"), F.Blackboard->IsVectorValueSet(ARBlackboard::InvestigateLocation));

	// Seen again during the search: the gauge is still high, so it is spotted within one tick.
	F.Controller->HandleSight(F.Player, true, F.Player->GetActorLocation());
	F.Run(0.1f);
	TestTrue(TEXT("seen again while searching: hunting at once"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor) == F.Player);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAlertCrouchedTest, "ActionRoguelike.Alert.CrouchedPlayerTakesTwiceAsLong", AR_TEST_FLAGS)
bool FARAlertCrouchedTest::RunTest(const FString& Parameters)
{
	FARAlertFixture F;
	if (!F.Init(*this, FVector(1400.f, 0.f, 0.f)))
	{
		return false;
	}

	// Standing at 1400 cm fills in ~2.8 s; crouched (stealth 0.5) in ~5.6 s.
	F.Player->bIsCrouched = true;
	F.Controller->HandleSight(F.Player, true, F.Player->GetActorLocation());
	F.Run(1.f);
	TestEqual(TEXT("half the standing rate after 1 s"), F.Controller->GetAlertGauge(), 0.5f / 2.775f, 0.02f);
	F.Run(3.f);
	TestNull(TEXT("4 s crouched at 1400 cm: still not hunting"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor));
	F.Run(2.f);
	TestTrue(TEXT("6 s: hunting"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor) == F.Player);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAlertFarTest, "ActionRoguelike.Alert.FarPlayerTakesTimeAndFades", AR_TEST_FLAGS)
bool FARAlertFarTest::RunTest(const FString& Parameters)
{
	FARAlertFixture F;
	if (!F.Init(*this, FVector(1400.f, 0.f, 0.f)))
	{
		return false;
	}

	// A strong noise is pending (1500 - 500 = score 1000)...
	F.Controller->HandleHeardNoise(FVector(-500.f, 0.f, 0.f), 1500.f);

	// 1400 cm: about 2.8 s to fill. ...and the glimpse replaces it as the spot to check.
	F.Controller->HandleSight(F.Player, true, F.Player->GetActorLocation());
	F.Run(1.f);
	TestNull(TEXT("1 s at 1400 cm: not hunting"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor));
	TestTrue(TEXT("but suspicious"), F.Controller->GetAlertState() == ARAlert::EState::Suspicious);
	const float Gauge = F.Controller->GetAlertGauge();
	TestTrue(TEXT("gauge between 0.3 and 0.4"), Gauge > 0.3f && Gauge < 0.4f);

	TestTrue(TEXT("the glimpse replaced the noise"), F.Blackboard->GetValueAsVector(ARBlackboard::InvestigateLocation).Equals(F.Player->GetActorLocation()));

	// Out of sight before it fills: the gauge holds for 1 s, then fades.
	F.Controller->HandleSight(F.Player, false, F.Player->GetActorLocation());

	// A weak noise (score 400 - 300 = 100) is not judged against the old strong noise: the glimpse spot was not that noise.
	const FVector Weak(0.f, 300.f, 0.f);
	F.Controller->HandleHeardNoise(Weak, 400.f);
	TestTrue(TEXT("a new noise replaces a glimpse spot"), F.Blackboard->GetValueAsVector(ARBlackboard::InvestigateLocation).Equals(Weak));
	F.Run(1.f);
	TestEqual(TEXT("held during the delay"), F.Controller->GetAlertGauge(), Gauge, 0.03f);
	F.Run(2.f);
	TestEqual(TEXT("fades at 0.25/s"), F.Controller->GetAlertGauge(), FMath::Max(0.f, Gauge - 0.5f), 0.03f);
	TestNull(TEXT("never hunted"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor));
	TestFalse(TEXT("an unhunted player leaves no search"), F.Blackboard->IsVectorValueSet(ARBlackboard::LastKnownLocation));

	// The tree has looked (spot cleared) and the gauge is empty: unaware.
	F.Blackboard->ClearValue(ARBlackboard::InvestigateLocation);
	F.Run(2.f);
	TestTrue(TEXT("unaware again"), F.Controller->GetAlertState() == ARAlert::EState::Unaware);
	TestFalse(TEXT("marker hidden again"), F.Enemy->GetAlertMarker().bVisible);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAlertDamagedTest, "ActionRoguelike.Alert.HitFromOutOfSightSearchesThere", AR_TEST_FLAGS)
bool FARAlertDamagedTest::RunTest(const FString& Parameters)
{
	FARAlertFixture F;
	if (!F.Init(*this, FVector(-1400.f, 0.f, 0.f)))
	{
		return false;
	}
	// A noise is pending; the hit replaces it with a search where the attacker stood.
	F.Controller->HandleHeardNoise(FVector(0.f, 500.f, 0.f), 1500.f);
	const FVector From = F.Player->GetActorLocation();
	F.Controller->HandleDamaged(From);
	F.Run(0.1f);
	TestTrue(TEXT("searching where the hit came from"), F.Controller->GetAlertState() == ARAlert::EState::Searching
		&& F.Blackboard->GetValueAsVector(ARBlackboard::LastKnownLocation).Equals(From));
	TestFalse(TEXT("the noise is dropped"), F.Blackboard->IsVectorValueSet(ARBlackboard::InvestigateLocation));
	TestNull(TEXT("not hunting without seeing anyone"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor));

	// 1400 cm away would take ~2.8 s to spot; after a hit it is one tick.
	F.Controller->HandleSight(F.Player, true, From);
	F.Run(0.1f);
	TestTrue(TEXT("seen after the hit: hunting at once"), F.Blackboard->GetValueAsObject(ARBlackboard::TargetActor) == F.Player);

	// Already hunting: a hit changes nothing.
	F.Controller->HandleDamaged(FVector(0.f, -800.f, 0.f));
	TestFalse(TEXT("no search while hunting"), F.Blackboard->IsVectorValueSet(ARBlackboard::LastKnownLocation));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAlertStaggerTest, "ActionRoguelike.Alert.StaggerStopsAndRestartsTheTree", AR_TEST_FLAGS)
bool FARAlertStaggerTest::RunTest(const FString& Parameters)
{
	FARAlertFixture F;
	if (!F.Init(*this, FVector(-1400.f, 0.f, 0.f)))
	{
		return false;
	}
	UBlackboardData* Data = NewObject<UBlackboardData>(GetTransientPackage());
	UARAIAssetLibrary::SetupEnemyBlackboard(Data);
	UBehaviorTree* Tree = NewObject<UBehaviorTree>(GetTransientPackage());
	UARAIAssetLibrary::BuildEnemyBehaviorTree(Tree, Data);
	UBrainComponent* Brain = F.Controller->RunBehaviorTree(Tree) ? F.Controller->GetBrainComponent() : nullptr;
	if (!TestNotNull(TEXT("the enemy tree runs"), Brain) || !TestTrue(TEXT("running"), Brain->IsRunning()))
	{
		return false;
	}

	UAbilitySystemComponent* ASC = F.Enemy->GetAbilitySystemComponent();
	ASC->GiveAbility(FGameplayAbilitySpec(UARGA_BasicAttack::StaticClass(), 1));
	const auto Tick = [&F](int32 Ticks)
	{
		for (int32 I = 0; I < Ticks; ++I)
		{
			F.WorldWrapper.TickTestWorld(0.02f);
		}
	};

	F.Enemy->Stagger(FVector(300.f, 0.f, 0.f), 0.3f);
	TestTrue(TEXT("staggered"), F.Enemy->IsStunned());
	TestFalse(TEXT("the tree stops during the stagger"), Brain->IsRunning());
	TestFalse(TEXT("no attack while staggered"), ASC->TryActivateAbilityByClass(UARGA_BasicAttack::StaticClass()));
	Tick(25);
	TestFalse(TEXT("the stagger ended"), F.Enemy->IsStunned());
	TestTrue(TEXT("the tree runs again"), Brain->IsRunning());
	TestTrue(TEXT("attacks again after it (control case)"), ASC->TryActivateAbilityByClass(UARGA_BasicAttack::StaticClass()));

	// Killed while staggered: the stun is cleared and the tree stays stopped.
	F.Enemy->Stagger(FVector::ZeroVector, 0.3f);
	FGameplayEffectSpecHandle Kill = ASC->MakeOutgoingSpec(UARGE_Damage::StaticClass(), 1.f, ASC->MakeEffectContext());
	Kill.Data->SetSetByCallerMagnitude(TAG_Data_Damage.GetTag(), -1000.f);
	ASC->ApplyGameplayEffectSpecToSelf(*Kill.Data.Get());
	TestTrue(TEXT("dead"), F.Enemy->IsDead());
	TestFalse(TEXT("a dead enemy is not left staggered"), F.Enemy->IsStunned());
	const TWeakObjectPtr<UBrainComponent> DeadBrain = Brain;
	Tick(25);
	TestFalse(TEXT("nor is its tree restarted"), DeadBrain.IsValid() && DeadBrain->IsRunning());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
