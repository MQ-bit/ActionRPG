// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AbilitySystemComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Core/ARMovement.h"
#include "GAS/ARGameplayTags.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARMovementGroundSpeedTest, "ActionRoguelike.Movement.GroundSpeed", AR_TEST_FLAGS)
bool FARMovementGroundSpeedTest::RunTest(const FString& Parameters)
{
	auto Speed = [](bool bWalk, bool bSprint, bool bAllowed) { return ARMovement::GroundSpeed(bWalk, bSprint, bAllowed, 300.f, 450.f, 650.f); };
	TestEqual(TEXT("nothing held: jog"), Speed(false, false, true), 450.f);
	TestEqual(TEXT("walk held: walk"), Speed(true, false, true), 300.f);
	TestEqual(TEXT("sprint held: sprint"), Speed(false, true, true), 650.f);
	TestEqual(TEXT("both held: sprint wins"), Speed(true, true, true), 650.f);
	TestEqual(TEXT("sprint not allowed: jog"), Speed(false, true, false), 450.f);
	TestEqual(TEXT("sprint not allowed, walk held: walk"), Speed(true, true, false), 300.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPlayerWalkTest, "ActionRoguelike.Player.Walk", AR_TEST_FLAGS)
bool FARPlayerWalkTest::RunTest(const FString& Parameters)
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
	if (!TestNotNull(TEXT("player spawned"), Player))
	{
		return false;
	}

	UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	const float JogSpeed = Movement->MaxWalkSpeed;
	TestFalse(TEXT("jogs by default"), Player->IsWalking());
	TestEqual(TEXT("jog speed is the enemies' hunting speed"), JogSpeed, 450.f);

	Player->SetWalking(true);
	TestTrue(TEXT("walking"), Player->IsWalking());
	TestEqual(TEXT("walk speed while walking"), Movement->MaxWalkSpeed, 300.f);

	Player->SetWalking(false);
	TestFalse(TEXT("not walking after the release"), Player->IsWalking());
	TestEqual(TEXT("the jog speed is back after the release"), Movement->MaxWalkSpeed, JogSpeed);

	// A second press and release must not lose the jog speed (it is read once, not from the walking value).
	Player->SetWalking(true);
	Player->SetWalking(true);
	Player->SetWalking(false);
	TestEqual(TEXT("still the jog speed after repeated presses"), Movement->MaxWalkSpeed, JogSpeed);

	// The movement input is remembered (the parkour move reads it while the input itself is ignored), and forgotten after a moment.
	TestFalse(TEXT("no input at first"), Player->IsMoveInputHeld());
	Player->ARMoveInput(1.f, 0.f);
	TestTrue(TEXT("input held right after it was given"), Player->IsMoveInputHeld());
	Player->ARMoveInput(0.1f, 0.f);
	TestFalse(TEXT("a tiny input is no input"), Player->IsMoveInputHeld());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARPlayerSprintTest, "ActionRoguelike.Player.Sprint", AR_TEST_FLAGS)
bool FARPlayerSprintTest::RunTest(const FString& Parameters)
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
	UAbilitySystemComponent* ASC = Player ? Player->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
	if (!TestNotNull(TEXT("player with an ASC"), ASC))
	{
		return false;
	}
	UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Walking);

	Player->ARSprint(true);
	TestTrue(TEXT("sprinting"), Player->IsSprinting());
	TestEqual(TEXT("sprint speed"), Movement->MaxWalkSpeed, 650.f);
	Player->ARSprint(false);
	TestEqual(TEXT("jog after the release"), Movement->MaxWalkSpeed, 450.f);

	// Walk and sprint held together: sprint wins; releasing the sprint goes back to the walk.
	Player->SetWalking(true);
	Player->ARSprint(true);
	TestEqual(TEXT("sprint wins over walk"), Movement->MaxWalkSpeed, 650.f);
	Player->ARSprint(false);
	TestEqual(TEXT("walk again"), Movement->MaxWalkSpeed, 300.f);
	Player->SetWalking(false);

	// No sprint while attacking: the swing animates the whole body.
	ASC->AddLooseGameplayTag(TAG_State_Attacking.GetTag());
	Player->ARSprint(true);
	TestFalse(TEXT("no sprint while attacking"), Player->IsSprinting());
	TestEqual(TEXT("jog while attacking"), Movement->MaxWalkSpeed, 450.f);
	Player->ARSprint(false);
	ASC->RemoveLooseGameplayTag(TAG_State_Attacking.GetTag());

	// A sprint press while crouched stands up (the movement component applies it on its next update).
	Player->ARCrouch();
	Movement->Crouch(false);
	Player->ARSprint(true);
	TestFalse(TEXT("sprint press asks to stand up"), Movement->bWantsToCrouch);
	TestFalse(TEXT("no sprint while still crouched"), Player->IsSprinting());
	Movement->UnCrouch(false);
	TestTrue(TEXT("sprinting once standing"), Player->IsSprinting());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
