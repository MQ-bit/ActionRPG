// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AbilitySystemComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARGA_Parkour.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/**
 * The test world does not run character movement, so the movement component's crouch step (which turns bWantsToCrouch into a
 * crouch) is applied by hand with UCharacterMovementComponent::Crouch/UnCrouch. The test checks what the player code decides.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARCrouchTest, "ActionRoguelike.Player.Crouch", AR_TEST_FLAGS)
bool FARCrouchTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AARPlayerCharacter* Player = WorldWrapper.GetTestWorld()->SpawnActor<AARPlayerCharacter>(FVector(0.f, 0.f, 96.f), FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("player"), Player))
	{
		return false;
	}
	UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Walking);
	TestTrue(TEXT("can crouch"), Movement->CanEverCrouch());
	TestEqual(TEXT("crouched speed"), Movement->MaxWalkSpeedCrouched, 150.f);

	Player->ARCrouch();
	TestTrue(TEXT("crouch input asks to crouch"), Movement->bWantsToCrouch);
	Movement->Crouch(false);
	TestTrue(TEXT("crouched"), Player->bIsCrouched);
	TestEqual(TEXT("crouched capsule half height"), Player->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight(), 60.f);

	Movement->Velocity = FVector(150.f, 0.f, 0.f);
	TestEqual(TEXT("no footsteps while crouched"), Player->GetFootstepNoiseRadius(), 0.f);

	// Jump while crouched with nothing to climb: stands up at once, no jump and no parkour.
	Movement->Velocity = FVector::ZeroVector;
	Player->ARJump();
	TestFalse(TEXT("jump asks to stand up"), Movement->bWantsToCrouch);
	TestFalse(TEXT("standing at once"), Player->bIsCrouched);
	TestFalse(TEXT("no jump from the crouch"), Player->bPressedJump);
	const UAbilitySystemComponent* ASC = Player->FindComponentByClass<UAbilitySystemComponent>();
	TestFalse(TEXT("no parkour without an obstacle"), ASC && ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()));
	TestEqual(TEXT("standing capsule back"), Player->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight(), 96.f);

	Movement->Velocity = FVector(150.f, 0.f, 0.f);
	TestEqual(TEXT("standing at the same speed: walk footsteps"), Player->GetFootstepNoiseRadius(), 400.f);

	// Toggle: the second press asks to stand up.
	Player->ARCrouch();
	Movement->Crouch(false);
	Player->ARCrouch();
	TestFalse(TEXT("second press asks to stand up"), Movement->bWantsToCrouch);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARCrouchParkourTest, "ActionRoguelike.Player.CrouchJumpAtWallVaults", AR_TEST_FLAGS)
bool FARCrouchParkourTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	auto AddBox = [World](const FVector& Center, const FVector& Extent)
	{
		AActor* Box = World->SpawnActor<AActor>(Center, FRotator::ZeroRotator);
		UBoxComponent* Component = NewObject<UBoxComponent>(Box);
		Component->SetBoxExtent(Extent);
		Component->SetCollisionProfileName(TEXT("BlockAll"));
		Box->SetRootComponent(Component);
		Component->RegisterComponent();
		Box->SetActorLocation(Center);
	};
	// Floor top at z 0, and a 90 cm wall 55 cm thick whose near face is 100 cm in front of the player.
	AddBox(FVector(0.f, 0.f, -50.f), FVector(5000.f, 5000.f, 50.f));
	AddBox(FVector(127.5f, 0.f, 45.f), FVector(27.5f, 300.f, 45.f));

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AARPlayerCharacter* Player = World->SpawnActor<AARPlayerCharacter>(FVector(0.f, 0.f, 96.f), FRotator::ZeroRotator, Params);
	UAbilitySystemComponent* ASC = Player ? Player->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
	if (!TestNotNull(TEXT("player with an ASC"), ASC))
	{
		return false;
	}
	UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Walking);
	ASC->GiveAbility(FGameplayAbilitySpec(UARGA_Parkour::StaticClass(), 1));

	Player->ARCrouch();
	Movement->Crouch(false);
	if (!TestTrue(TEXT("crouched"), Player->bIsCrouched))
	{
		return false;
	}

	// One press: stand up and vault in the same frame.
	Player->ARJump();
	TestFalse(TEXT("standing"), Player->bIsCrouched);
	TestTrue(TEXT("the vault starts from the crouch with one press"), ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()));
	TestFalse(TEXT("no plain jump"), Player->bPressedJump);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
