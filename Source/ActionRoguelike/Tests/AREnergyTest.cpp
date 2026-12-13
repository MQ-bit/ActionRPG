// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AbilitySystemComponent.h"
#include "Character/AREnemyCharacter.h"
#include "Engine/World.h"
#include "GameplayEffect.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARAttributeSet.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARGE_Energy.h"
#include "UObject/Package.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** A test world with one character (defaults: refill starts 1.5 s after a spend, 25 per second). */
	struct FAREnergyFixture
	{
		FTestWorldWrapper WorldWrapper;
		UARAbilitySystemComponent* ASC = nullptr;

		bool Init(FAutomationTestBase& Test)
		{
			if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
			{
				WorldWrapper.ForwardErrorMessages(&Test);
				return false;
			}

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const AAREnemyCharacter* Actor = WorldWrapper.GetTestWorld()->SpawnActor<AAREnemyCharacter>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
			ASC = Actor ? Actor->FindComponentByClass<UARAbilitySystemComponent>() : nullptr;
			return Test.TestNotNull(TEXT("character spawned with an ASC"), ASC);
		}

		float Energy() const { return ASC->GetNumericAttribute(UARAttributeSet::GetEnergyAttribute()); }

		void Spend(float Amount)
		{
			FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UARGE_EnergyChange::StaticClass(), 1.f, ASC->MakeEffectContext());
			Spec.Data->SetSetByCallerMagnitude(TAG_Data_Energy.GetTag(), -Amount);
			ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
		}

		void Advance(float Seconds)
		{
			for (float Elapsed = 0.f; Elapsed < Seconds; Elapsed += 0.05f)
			{
				WorldWrapper.TickTestWorld(0.05f);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAREnergyClampTest, "ActionRoguelike.GAS.Energy.Clamp", AR_TEST_FLAGS)
bool FAREnergyClampTest::RunTest(const FString& Parameters)
{
	UARAttributeSet* Set = NewObject<UARAttributeSet>(GetTransientPackage());
	TestEqual(TEXT("Energy starts at 100"), Set->GetEnergy(), 100.f);
	TestEqual(TEXT("MaxEnergy starts at 100"), Set->GetMaxEnergy(), 100.f);

	const FGameplayAttribute Energy = UARAttributeSet::GetEnergyAttribute();
	float Value = -5.f;
	Set->PreAttributeChange(Energy, Value);
	TestEqual(TEXT("below zero clamps to 0"), Value, 0.f);
	Value = 150.f;
	Set->PreAttributeBaseChange(Energy, Value);
	TestEqual(TEXT("the base value clamps to max"), Value, 100.f);
	Value = 0.f;
	Set->PreAttributeChange(UARAttributeSet::GetMaxEnergyAttribute(), Value);
	TestEqual(TEXT("MaxEnergy stays at least 1"), Value, 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAREnergyRegenTest, "ActionRoguelike.GAS.Energy.RefillsAfterDelay", AR_TEST_FLAGS)
bool FAREnergyRegenTest::RunTest(const FString& Parameters)
{
	FAREnergyFixture F;
	if (!F.Init(*this))
	{
		return false;
	}

	F.Spend(40.f);
	TestEqual(TEXT("a spend of 40 leaves 60"), F.Energy(), 60.f);

	F.Advance(1.f);
	TestEqual(TEXT("no refill during the delay"), F.Energy(), 60.f);

	F.Advance(1.f);
	TestTrue(TEXT("refilling half a second after the delay"), F.Energy() > 60.f && F.Energy() < 100.f);

	F.Advance(2.f);
	TestEqual(TEXT("full again"), F.Energy(), 100.f);
	TestEqual(TEXT("the refill effect is removed when full"), F.ASC->GetNumActiveGameplayEffects(), 0);

	F.Spend(150.f);
	TestEqual(TEXT("a spend larger than what is left stops at 0"), F.Energy(), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAREnergySpendRestartsDelayTest, "ActionRoguelike.GAS.Energy.SpendRestartsDelay", AR_TEST_FLAGS)
bool FAREnergySpendRestartsDelayTest::RunTest(const FString& Parameters)
{
	FAREnergyFixture F;
	if (!F.Init(*this))
	{
		return false;
	}

	F.Spend(80.f);
	F.Advance(2.f);
	TestTrue(TEXT("refilling"), F.Energy() > 20.f && F.Energy() < 100.f);

	F.Spend(5.f);
	const float AfterSecondSpend = F.Energy();
	F.Advance(1.f);
	TestEqual(TEXT("a spend during the refill stops it for the delay"), F.Energy(), AfterSecondSpend);

	F.Advance(1.f);
	TestTrue(TEXT("and it refills again afterwards"), F.Energy() > AfterSecondSpend);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
