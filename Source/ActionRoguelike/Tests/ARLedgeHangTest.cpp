// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "Animation/AnimSequence.h"
#include "Character/AREnemyCharacter.h"
#include "Character/ARCharacterMovementComponent.h"
#include "Character/ARParkourIKComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ARCatch.h"
#include "Core/ARWallKick.h"
#include "Core/ARLedgeHang.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARGA_LedgeHang.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARParkourProbe.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "Types/TagTypes.h"
#include "Tests/ARTestBox.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** A floor (top at z 0) and a character at the origin facing +X. It has no anim instance, so the ability moves the capsule without clips. */
	struct FARLedgeHangFixture
	{
		/** Near enough for a body that stands still to grab from the floor (ARMoveNeeds::GetHangDistance). */
		static constexpr float WallX = 70.f;

		FTestWorldWrapper WorldWrapper;
		AARCharacterBase* Actor = nullptr;
		UARAbilitySystemComponent* ASC = nullptr;

		AActor* AddBox(const FVector& Center, const FVector& Extent)
		{
			return ARTest::AddBox(WorldWrapper.GetTestWorld(), Center, Extent);
		}

		/** A wall from BottomZ to TopZ whose near face is at WallX. */
		AActor* AddWall(float TopZ, float BottomZ = 0.f)
		{
			return AddBox(FVector(WallX + 150.f, 0.f, (TopZ + BottomZ) * 0.5f), FVector(150.f, 300.f, (TopZ - BottomZ) * 0.5f));
		}

		/** A strip for the hands on the face of a wall, 8 cm deep and 12 cm tall; the body passes it. */
		AActor* AddHold(float Y, float TopZ, float HalfWidth = 60.f, bool bTagged = true)
		{
			AActor* Hold = AddBox(FVector(WallX - 4.f, Y, TopZ - 6.f), FVector(4.f, HalfWidth, 6.f));
			CastChecked<UPrimitiveComponent>(Hold->GetRootComponent())->SetCollisionProfileName(TEXT("IgnoreOnlyPawn"));
			if (bTagged)
			{
				Hold->GetRootComponent()->ComponentTags.Add(ARLedgeHang::HoldTag);
			}
			return Hold;
		}

		bool Init(FAutomationTestBase& Test, UClass* ActorClass = AAREnemyCharacter::StaticClass())
		{
			if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
			{
				WorldWrapper.ForwardErrorMessages(&Test);
				return false;
			}
			AddBox(FVector(0.f, 0.f, -50.f), FVector(5000.f, 5000.f, 50.f));

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Actor = WorldWrapper.GetTestWorld()->SpawnActor<AARCharacterBase>(ActorClass, FVector(0.f, 0.f, 98.f), FRotator::ZeroRotator, Params);
			ASC = Actor ? Actor->FindComponentByClass<UARAbilitySystemComponent>() : nullptr;
			if (!Test.TestNotNull(TEXT("character spawned with an ASC"), ASC))
			{
				return false;
			}
			// A player without a controller would not fall.
			Actor->GetCharacterMovement()->bRunPhysicsWithNoController = true;
			Actor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			// The player brings its own.
			if (!ASC->FindAbilitySpecFromClass(UARGA_LedgeHang::StaticClass()))
			{
				ASC->GiveAbility(FGameplayAbilitySpec(UARGA_LedgeHang::StaticClass(), 1));
			}
			return true;
		}

		bool Finds() const
		{
			FARHangLedge Ledge;
			return ARParkourProbe::FindHangLedge(*Actor, 120.f, Ledge);
		}

		bool TryHang() const { return ASC->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_LedgeHang.GetTag())); }
		bool HasHangTags() const { return ASC->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()) && ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()); }
		UARGA_LedgeHang* Ability() const { return Cast<UARGA_LedgeHang>(ASC->FindAbilitySpecFromClass(UARGA_LedgeHang::StaticClass())->GetPrimaryInstance()); }
		double FeetZ() const { return Actor->GetActorLocation().Z - Actor->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); }
		EMovementMode Mode() const { return Actor->GetCharacterMovement()->MovementMode; }
		/** Destroyed walls stay in the engine's list until the next garbage collection. */
		bool IgnoresAnything() const
		{
			return Actor->GetCapsuleComponent()->GetMoveIgnoreComponents().ContainsByPredicate([](const UPrimitiveComponent* Wall) { return IsValid(Wall); });
		}

		/** Stands still there: a body that let go still moves away from the wall. */
		void StandAtOrigin()
		{
			Actor->SetActorLocationAndRotation(FVector(0.f, 0.f, 98.f), FRotator::ZeroRotator, false, nullptr, ETeleportType::ResetPhysics);
			Actor->GetCharacterMovement()->StopMovementImmediately();
		}

		/** Grabs and hangs from the ledge in front of the origin. */
		bool HangAtOrigin()
		{
			Ability() ? Ability()->LetGo() : void();
			StandAtOrigin();
			Tick(0.1f);
			const bool bGrabbed = TryHang();
			Tick(1.f);
			return bGrabbed && HasHangTags();
		}

		/** Holds the key towards Side (1 = +Y, the right of a body that faces +X). */
		void HoldShimmy(int32 Side, float Seconds)
		{
			for (float Time = 0.f; Time < Seconds; Time += 0.02f)
			{
				Ability()->Shimmy(FVector(0.0, Side, 0.0));
				WorldWrapper.TickTestWorld(0.02f);
			}
		}

		/** Holds the key along the wall the body faces: the player's view turns with the body. */
		void HoldAlong(int32 Side, float Seconds)
		{
			for (float Time = 0.f; Time < Seconds && HasHangTags(); Time += 0.02f)
			{
				Ability()->Shimmy(ARLedgeHang::Rightward(Actor->GetActorForwardVector()) * Side);
				WorldWrapper.TickTestWorld(0.02f);
			}
		}

		/** Holds the player's move keys: X right, Y up. Without a controller the view looks along +X. */
		void HoldKeys(float X, float Y, float Seconds)
		{
			for (float Time = 0.f; Time < Seconds; Time += 0.02f)
			{
				CastChecked<AARPlayerCharacter>(Actor)->ARMove(X, Y);
				WorldWrapper.TickTestWorld(0.02f);
			}
		}

		/** Past the end of a step that is under way. */
		void FinishStep() { Tick(0.8f); }

		void Tick(float Seconds)
		{
			for (float Time = 0.f; Time < Seconds; Time += 0.02f)
			{
				WorldWrapper.TickTestWorld(0.02f);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourTraversalEndTest, "ActionRoguelike.Parkour.TraversalEndFits", AR_TEST_FLAGS)
bool FARParkourTraversalEndTest::RunTest(const FString& Parameters)
{
	struct FCase { const TCHAR* Name; float Depth; float Gap; bool bFits; float Height = 100.f; bool bLoose = false; };
	const FCase Cases[] = {
		{TEXT("nothing behind"), 20.f, 0.f, true},
		{TEXT("thin, a wall close behind: stands on the top"), 20.f, 40.f, true},
		{TEXT("thin, a little further: still held by the top"), 20.f, 60.f, true},
		{TEXT("thin, slips off the top but too narrow to land"), 20.f, 70.f, false},
		{TEXT("thin, 80 cm for an 84 cm body"), 20.f, 80.f, false},
		{TEXT("thin, just as wide as the body"), 20.f, 84.f, false},
		{TEXT("thin, room to land behind"), 20.f, 90.f, true},
		{TEXT("deep enough to stand on, whatever is behind"), 300.f, 80.f, true},
		{TEXT("low enough to jump over, so refusing would not keep the body out"), 20.f, 80.f, true, 80.f},
		{TEXT("a loose prop"), 100.f, 0.f, false, 100.f, true},
	};
	for (const FCase& Case : Cases)
	{
		FARLedgeHangFixture F;
		if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
		AActor* Obstacle = F.AddBox(FVector(F.WallX + Case.Depth * 0.5f, 0.f, Case.Height * 0.5f), FVector(Case.Depth * 0.5f, 300.f, Case.Height * 0.5f));
		if (Case.bLoose)
		{
			CastChecked<UPrimitiveComponent>(Obstacle->GetRootComponent())->SetSimulatePhysics(true);
		}
		if (Case.Gap > 0.f)
		{
			F.AddBox(FVector(F.WallX + Case.Depth + Case.Gap + 10.f, 0.f, 150.f), FVector(10.f, 300.f, 150.f));
		}
		const FVector From = F.Actor->GetActorLocation();
		TestEqual(Case.Name, ARParkourProbe::TraversalEndFits(*F.Actor, From, From + FVector(200.0, 0.0, 0.0), 30.f, 60.f), Case.bFits);
	}

	// A body that falls along the wall asks every frame, and one wrong yes gets it stuck. On a scaled mesh the sweep
	// now and then names a contact point above the wall's top.
	FARLedgeHangFixture F;
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!F.Init(*this, AARPlayerCharacter::StaticClass()) || !TestNotNull(TEXT("cube mesh"), Cube)) { return false; }
	UWorld* World = F.Actor->GetWorld();
	const auto AddMeshWall = [&](double NearX, double Height)
	{
		AStaticMeshActor* Wall = World->SpawnActor<AStaticMeshActor>(FVector(NearX + 10.0, 0.0, Height * 0.5), FRotator::ZeroRotator);
		Wall->SetMobility(EComponentMobility::Movable);
		Wall->GetStaticMeshComponent()->SetStaticMesh(Cube);
		Wall->SetActorScale3D(FVector(0.2, 4.4, Height / 100.0));
	};
	AddMeshWall(F.WallX, 100.0);
	AddMeshWall(F.WallX + 100.0, 300.0);
	FRandomStream Random(7);
	int32 AboveTop = 0;
	int32 Let = 0;
	for (int32 Index = 0; Index < 20000; ++Index)
	{
		const FVector From(F.WallX - Random.FRandRange(43.f, 60.f), 0.0, Random.FRandRange(98.f, 150.f));
		const FVector To = From + FVector(75.0, 0.0, 50.0);
		FHitResult Face;
		World->SweepSingleByChannel(Face, From, To, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeCapsule(30.f, 86.f), FCollisionQueryParams(NAME_None, true, F.Actor));
		AboveTop += Face.ImpactPoint.Z > 100.5;
		Let += ARParkourProbe::TraversalEndFits(*F.Actor, From, To, 30.f, 86.f);
	}
	TestTrue(TEXT("some contact points lie above the top"), AboveTop > 0);
	TestEqual(TEXT("let into the gap while falling"), Let, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourTraversalRunwayTest, "ActionRoguelike.Parkour.TraversalRunway", AR_TEST_FLAGS)
bool FARParkourTraversalRunwayTest::RunTest(const FString& Parameters)
{
	// The body stands on a roof that ends EdgeX in front of it, 300 cm from the wall.
	struct FCase { const TCHAR* Name; float EdgeX; bool bFits; float StepDown = 0.f; };
	const FCase Cases[] = {
		{TEXT("a roof up to the wall"), 300.f, true},
		{TEXT("a gap the last step reaches over"), 190.f, true},
		{TEXT("a gap the clip would run across in the air"), 120.f, false},
		{TEXT("nothing in front of the feet"), 20.f, false},
		{TEXT("two steps down to the wall"), 100.f, true, 40.f},
		{TEXT("a drop on the way to the wall"), 100.f, false, 150.f},
	};
	for (const FCase& Case : Cases)
	{
		FARLedgeHangFixture F;
		if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
		const auto AddFloor = [&F](float FromX, float ToX, float TopZ) { F.AddBox(FVector((FromX + ToX) * 0.5f, 0.f, TopZ - 5.f), FVector((ToX - FromX) * 0.5f, 300.f, 5.f)); };
		AddFloor(-300.f, Case.EdgeX, 300.f);
		if (Case.StepDown > 0.f)
		{
			AddFloor(Case.EdgeX, Case.EdgeX + 100.f, 300.f - Case.StepDown);
			AddFloor(Case.EdgeX + 100.f, 300.f, 300.f - Case.StepDown * 2.f);
		}
		F.AddBox(FVector(400.f, 0.f, 225.f), FVector(100.f, 300.f, 225.f));
		F.Actor->SetActorLocation(FVector(0.0, 0.0, 398.0), false, nullptr, ETeleportType::ResetPhysics);
		const FVector From = F.Actor->GetActorLocation();
		TestEqual(Case.Name, ARParkourProbe::TraversalRunwayFits(*F.Actor, From, From + FVector(380.0, 0.0, 0.0), 30.f, 60.f), Case.bFits);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourWindowTest, "ActionRoguelike.Parkour.Window", AR_TEST_FLAGS)
bool FARParkourWindowTest::RunTest(const FString& Parameters)
{
	struct FCase { const TCHAR* Name; float Sill; float Depth; float Opening; float RoofBehind; bool bPasses; };
	const FCase Cases[] = {
		{TEXT("only a lower body fits"), 100.f, 20.f, 130.f, 0.f, true},
		{TEXT("a standing body fits: nothing to ignore"), 100.f, 20.f, 220.f, 0.f, false},
		{TEXT("too low for any body"), 100.f, 20.f, 60.f, 0.f, false},
		{TEXT("deep enough to be climbed onto"), 100.f, 80.f, 130.f, 0.f, false},
		{TEXT("no room to stand behind"), 100.f, 20.f, 130.f, 150.f, false},
		{TEXT("a high sill: the clip raises a hand"), 140.f, 20.f, 130.f, 0.f, false},
		{TEXT("a high sill with room for it"), 140.f, 20.f, 145.f, 0.f, true},
	};
	for (const FCase& Case : Cases)
	{
		FARLedgeHangFixture F;
		if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
		F.AddBox(FVector(F.WallX + Case.Depth * 0.5f, 0.f, Case.Sill * 0.5f), FVector(Case.Depth * 0.5f, 300.f, Case.Sill * 0.5f));
		const AActor* Above = F.AddBox(FVector(F.WallX + Case.Depth * 0.5f, 0.f, Case.Sill + Case.Opening + 100.f), FVector(Case.Depth * 0.5f, 300.f, 100.f));
		if (Case.RoofBehind > 0.f)
		{
			F.AddBox(FVector(F.WallX + Case.Depth + 155.f, 0.f, Case.RoofBehind + 25.f), FVector(150.f, 300.f, 25.f));
		}
		const FVector From = F.Actor->GetActorLocation();
		const UPrimitiveComponent* Lintel = ARParkourProbe::FindWindowLintel(*F.Actor, From, From + FVector(200.0, 0.0, 0.0), 30.f, 60.f);
		TestTrue(Case.Name, Lintel == (Case.bPasses ? Above->GetRootComponent() : nullptr));
		// The native player has no clips: the move never starts.
		CastChecked<AARPlayerCharacter>(F.Actor)->ARJump();
		TestFalse(FString::Printf(TEXT("%s: the wall above is solid again after a move that did not start"), Case.Name), F.IgnoresAnything());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourWedgedJumpTest, "ActionRoguelike.Parkour.WedgedJump", AR_TEST_FLAGS)
bool FARParkourWedgedJumpTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
	AARPlayerCharacter* Player = CastChecked<AARPlayerCharacter>(F.Actor);
	const UARCharacterMovementComponent* Movement = CastChecked<UARCharacterMovementComponent>(Player->GetCharacterMovement());

	F.Tick(0.2f);
	Player->ARJump();
	bool bWedgedInJump = false;
	for (int32 Step = 0; Step < 50; ++Step)
	{
		F.Tick(0.02f);
		bWedgedInJump |= Movement->IsWedged();
	}
	TestFalse(TEXT("a jump in the open is never stuck"), bWedgedInJump);

	// A 100 cm wall and a high one behind it, as far apart as the body is wide. Pressed against the high one, it finds no floor on the edge.
	constexpr float Gap = 84.f;
	F.AddBox(FVector(190.f, 0.f, 50.f), FVector(10.f, 300.f, 50.f));
	F.AddBox(FVector(210.f + Gap, 0.f, 150.f), FVector(10.f, 300.f, 150.f));
	Player->SetActorLocation(FVector(158.f + Gap, 0.f, 230.f), false, nullptr, ETeleportType::ResetPhysics);
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	F.HoldKeys(0.f, 1.f, 1.f);
	const double StuckZ = F.FeetZ();
	TestTrue(TEXT("stuck between the walls, above the floor"), Movement->IsWedged() && StuckZ > 30.0 && StuckZ < 100.0);
	Player->ARJump();
	F.Tick(0.2f);
	TestTrue(TEXT("a jump lifts it"), F.FeetZ() > StuckZ + 40.0);
	F.HoldKeys(0.f, -1.f, 1.5f);
	TestTrue(TEXT("and it gets back over the low wall"), Movement->IsMovingOnGround() && Player->GetActorLocation().X < 180.0 && F.FeetZ() < 10.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangPiecesTest, "ActionRoguelike.LedgeHang.Pieces", AR_TEST_FLAGS)
bool FARLedgeHangPiecesTest::RunTest(const FString& Parameters)
{
	// Boxes by their front (from the wall), bottom, depth and height.
	struct FPiece { float Front; float Bottom; float Depth; float Height; };
	struct FCase { const TCHAR* Name; TArray<FPiece> Pieces; bool bFound; float LeanDegrees = 0.f; bool bLoose = false; };
	const FCase Cases[] = {
		{TEXT("one piece"), {{0.f, 0.f, 300.f, 300.f}}, true},
		{TEXT("stacked in the middle"), {{0.f, 0.f, 300.f, 150.f}, {0.f, 150.f, 300.f, 150.f}}, true},
		{TEXT("a thin course on top"), {{0.f, 0.f, 300.f, 270.f}, {0.f, 270.f, 300.f, 30.f}}, true},
		{TEXT("a top of two pieces"), {{0.f, 0.f, 40.f, 300.f}, {40.f, 0.f, 260.f, 300.f}}, true},
		{TEXT("a narrow gap between two courses"), {{0.f, 0.f, 300.f, 155.f}, {0.f, 165.f, 300.f, 135.f}}, true},
		{TEXT("the upper piece steps back"), {{0.f, 0.f, 300.f, 150.f}, {15.f, 150.f, 300.f, 150.f}}, false},
		{TEXT("a roof over a low box is not one wall"), {{0.f, 0.f, 300.f, 100.f}, {0.f, 190.f, 300.f, 50.f}}, false},
		{TEXT("leans away a little"), {{0.f, 0.f, 300.f, 300.f}}, true, 3.f},
		{TEXT("leans so far that the feet would be in it"), {{0.f, 0.f, 300.f, 300.f}}, false, 5.f},
		{TEXT("a loose prop"), {{0.f, 0.f, 300.f, 300.f}}, false, 0.f, true},
	};
	for (const FCase& Case : Cases)
	{
		FARLedgeHangFixture F;
		if (!F.Init(*this)) { return false; }
		AActor* Box = nullptr;
		for (const FPiece& Piece : Case.Pieces)
		{
			Box = F.AddBox(FVector(F.WallX + Piece.Front + Piece.Depth * 0.5f, 0.f, Piece.Bottom + Piece.Height * 0.5f), FVector(Piece.Depth, 600.f, Piece.Height) * 0.5f);
		}
		if (Case.LeanDegrees > 0.f)
		{
			// About the foot of the front face.
			const FQuat Lean(FVector::RightVector, FMath::DegreesToRadians(Case.LeanDegrees));
			const FVector Foot(F.WallX, 0.f, 0.f);
			Box->SetActorLocationAndRotation(Foot + Lean.RotateVector(Box->GetActorLocation() - Foot), Lean);
		}
		if (Case.bLoose)
		{
			CastChecked<UPrimitiveComponent>(Box->GetRootComponent())->SetSimulatePhysics(true);
		}
		TestEqual(Case.Name, F.Finds(), Case.bFound);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARParkourLedgeBoxTest, "ActionRoguelike.Parkour.LedgeBoxAcrossSeams", AR_TEST_FLAGS)
bool FARParkourLedgeBoxTest::RunTest(const FString& Parameters)
{
	// The ledge spans y -100 to 0 with its top at 300; the piece beside it starts at y 0.
	struct FCase { const TCHAR* Name; float TopZ; float StepBack; float Gap; double MaxY; };
	const FCase Cases[] = {
		{TEXT("the same wall goes on"), 300.f, 0.f, 0.f, 100.0},
		{TEXT("a hair higher is still the same wall"), 301.f, 0.f, 0.f, 100.0},
		{TEXT("a higher piece"), 340.f, 0.f, 0.f, 0.0},
		{TEXT("a lower piece"), 280.f, 0.f, 0.f, 0.0},
		{TEXT("a piece set back"), 300.f, 15.f, 0.f, 0.0},
		{TEXT("a piece standing out"), 300.f, -15.f, 0.f, 0.0},
		{TEXT("out of reach"), 300.f, 0.f, 400.f, 0.0},
	};
	for (const bool bTurned : {false, true})
	{
		for (const FCase& Case : Cases)
		{
			FARLedgeHangFixture F;
			if (!F.Init(*this)) { return false; }
			// Turned: the same scene mirrored about x = y, so the wall is ahead along +Y.
			auto Place = [bTurned](const FVector& V) { return bTurned ? FVector(V.Y, V.X, V.Z) : V; };
			AActor* Ledge = F.AddBox(Place(FVector(F.WallX + 150.f, -50.f, 150.f)), Place(FVector(150.f, 50.f, 150.f)));
			F.AddBox(Place(FVector(F.WallX + 150.f + Case.StepBack, 50.f + Case.Gap, Case.TopZ * 0.5f)), Place(FVector(150.f, 50.f, Case.TopZ * 0.5f)));
			UARParkourIKComponent* IK = NewObject<UARParkourIKComponent>(F.Actor);
			IK->RegisterComponent();
			TestFalse(TEXT("no ledge, no box"), IK->GetLedgeBox().IsValid != 0);
			IK->SetLedge(CastChecked<UPrimitiveComponent>(Ledge->GetRootComponent()), Place(FVector::ForwardVector));
			const FVector Min = Place(IK->GetLedgeBox().Min);
			const FVector Max = Place(IK->GetLedgeBox().Max);
			TestTrue(FString::Printf(TEXT("%s: y %.0f to %.0f"), Case.Name, Min.Y, Max.Y), FMath::IsNearlyEqual(Max.Y, Case.MaxY, 0.5) && FMath::IsNearlyEqual(Min.Y, -100.0, 0.5));
			TestTrue(TEXT("top and front stay the ledge's own"), FMath::IsNearlyEqual(Max.Z, 300.0, 0.5) && FMath::IsNearlyEqual(Min.X, F.WallX, 0.5));
			Ledge->SetActorLocation(Ledge->GetActorLocation() + FVector(0.f, 0.f, 30.f));
			TestTrue(TEXT("the box moves with the ledge"), FMath::IsNearlyEqual(IK->GetLedgeBox().Max.Z, 330.0, 0.5));
			IK->End();
			TestFalse(TEXT("gone after the move"), IK->GetLedgeBox().IsValid != 0);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangRuleTest, "ActionRoguelike.LedgeHang.Rules", AR_TEST_FLAGS)
bool FARLedgeHangRuleTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("too low: the grab would pull a jumping body down"), ARLedgeHang::CanGrab(ARMoveNeeds::Hang.MinHeight - 1.0));
	TestTrue(TEXT("lowest"), ARLedgeHang::CanGrab(ARMoveNeeds::Hang.MinHeight));
	TestTrue(TEXT("highest"), ARLedgeHang::CanGrab(ARMoveNeeds::Hang.MaxHeight));
	TestFalse(TEXT("too high"), ARLedgeHang::CanGrab(ARMoveNeeds::Hang.MaxHeight + 1.0));

	const FVector Feet = ARLedgeHang::HangFeet(FVector(100.0, 50.0, 300.0), FVector(0.0, 1.0, 0.0));
	TestEqual(TEXT("in front of the wall and below the ledge"), Feet,
		FVector(100.0, 50.0 - ARLedgeHang::WallDistance, 300.0 - ARLedgeHang::LedgeAboveFeet));

	const FVector Inward = FVector::ForwardVector;
	TestEqual(TEXT("right"), ARLedgeHang::ShimmySide(FVector(0.0, 1.0, 0.0), Inward), 1);
	TestEqual(TEXT("left"), ARLedgeHang::ShimmySide(FVector(0.0, -1.0, 0.0), Inward), -1);
	TestEqual(TEXT("a light push, the camera turned by 40 degrees"), ARLedgeHang::ShimmySide(FVector(0.0, 0.3, 0.0).RotateAngleAxis(40.0, FVector::UpVector), Inward), 1);
	TestEqual(TEXT("into the wall"), ARLedgeHang::ShimmySide(FVector::ForwardVector.RotateAngleAxis(40.0, FVector::UpVector), Inward), 0);
	TestEqual(TEXT("no push"), ARLedgeHang::ShimmySide(FVector::ZeroVector, Inward), 0);

	const auto Drops = [&Inward](double Degrees) { return ARLedgeHang::DropsTowards(-Inward.RotateAngleAxis(Degrees, FVector::UpVector) * 500.0, Inward); };
	TestTrue(TEXT("a push over the edge, or up to 45 degrees off"), Drops(0.0) && Drops(40.0) && Drops(-40.0));
	TestFalse(TEXT("along the edge or away from it"), Drops(60.0) || Drops(-90.0) || Drops(180.0));
	TestFalse(TEXT("no push: a plain crouch"), ARLedgeHang::DropsTowards(FVector::ZeroVector, Inward));

	TestEqual(TEXT("at the corner or closer: turns"), ARLedgeHang::StepToCorner(-20.0), 0.0);
	TestEqual(TEXT("a little too far: turns"), ARLedgeHang::StepToCorner(ARLedgeHang::ShortestStep - 1.0), 0.0);
	for (double Excess = ARLedgeHang::ShortestStep; Excess < 200.0; Excess += 1.0)
	{
		double Left = Excess;
		int32 Steps = 0;
		for (; Left >= ARLedgeHang::ShortestStep && Steps < 10; ++Steps)
		{
			const double Step = ARLedgeHang::StepToCorner(Left);
			TestTrue(FString::Printf(TEXT("%.1f cm with %.1f cm to go"), Step, Left), Step >= ARLedgeHang::ShortestStep - 0.01 && Step <= ARLedgeHang::LongestStep + 0.01);
			Left -= Step;
		}
		TestTrue(FString::Printf(TEXT("%.0f cm: ends where the corner clip starts, in %d steps"), Excess, Steps), FMath::IsNearlyZero(Left, 0.01) && Steps <= 4);
	}

	const FVector Up(0.0, 0.0, 400.0);
	const auto Catches = [&Inward](double LedgeHeight, const FVector& Velocity, const FVector& Push) { return ARLedgeHang::CatchesInJump(LedgeHeight, Velocity, Push, Inward); };
	TestTrue(TEXT("jumps at the wall"), Catches(250.0, Up + Inward * 500.0, Inward));
	TestTrue(TEXT("jumps on the spot in front of it"), Catches(250.0, Up, FVector::ZeroVector));
	TestFalse(TEXT("moves away from it"), Catches(250.0, Up - Inward * 100.0, FVector::ZeroVector));
	TestFalse(TEXT("the key points away from it"), Catches(250.0, Up + Inward * 500.0, Inward * -1000.0));
	TestFalse(TEXT("a high ledge: not while the jump still rises"), Catches(310.0, Up, Inward));
	TestTrue(TEXT("but at its top"), Catches(310.0, FVector::ZeroVector, Inward));
	TestTrue(TEXT("a fall catches as long as it is slow enough"), ARLedgeHang::CatchesInFall(600.0, 180.0, false) && !ARLedgeHang::CatchesInFall(601.0, 180.0, false));
	TestFalse(TEXT("a body thrown up does not catch yet"), ARLedgeHang::CatchesInFall(-300.0, -50.0, false));
	TestFalse(TEXT("the ledge it let go of is still in reach"), ARLedgeHang::CatchesInFall(480.0, 120.0, true));
	TestTrue(TEXT("and out of reach"), ARLedgeHang::CatchesInFall(500.0, 125.0, true));

	const auto Runs = [&Inward](double LedgeHeight, double Distance, double Speed, double Degrees = 0.0)
	{
		return ARLedgeHang::CanWallRun(LedgeHeight, Distance, Inward.RotateAngleAxis(Degrees, FVector::UpVector) * Speed, Inward);
	};
	TestTrue(TEXT("jogs and sprints at a high wall"), Runs(335.0, 256.0, 450.0) && Runs(335.0, 256.0, 650.0) && Runs(335.0, 256.0, 450.0, 20.0));
	TestFalse(TEXT("walks, or runs past the wall"), Runs(335.0, 256.0, 300.0) || Runs(335.0, 256.0, 450.0, 40.0));
	TestFalse(TEXT("too near or too far to run up"), Runs(335.0, ARMoveNeeds::WallRun.MinDistance - 1.0, 450.0) || Runs(335.0, ARMoveNeeds::WallRun.MaxDistance + 1.0, 450.0));
	TestFalse(TEXT("too low or too high"), Runs(ARMoveNeeds::WallRun.MinHeight - 1.0, 256.0, 450.0) || Runs(ARMoveNeeds::WallRun.MaxHeight + 1.0, 256.0, 450.0));
	TestEqual(TEXT("the whole run-up, also from farther away"), ARLedgeHang::WallRunStartTime(ARMoveNeeds::WallRun.MaxDistance), 0.0);
	TestEqual(TEXT("nearer: starts later"), ARLedgeHang::WallRunStartTime(170.8), 0.2, 0.005);
	TestTrue(TEXT("never after the take-off"), ARLedgeHang::WallRunStartTime(ARMoveNeeds::WallRun.MinDistance) < 0.4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangProbeTest, "ActionRoguelike.LedgeHang.Probe", AR_TEST_FLAGS)
bool FARLedgeHangProbeTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	TestFalse(TEXT("no wall"), F.Finds());

	AActor* Wall = F.AddWall(300.f);
	FARHangLedge Ledge;
	TestTrue(TEXT("300 cm wall"), ARParkourProbe::FindHangLedge(*F.Actor, 120.f, Ledge));
	TestTrue(TEXT("edge at the top of the near face"), Ledge.Edge.Equals(FVector(FARLedgeHangFixture::WallX, 0.0, 300.0), 0.5));
	TestTrue(TEXT("into the wall"), Ledge.Inward.Equals(FVector::ForwardVector, 0.01));
	TestTrue(TEXT("stands on the top, behind the edge"), Ledge.StandCenter.X > FARLedgeHangFixture::WallX && FMath::IsNearlyEqual(Ledge.StandCenter.Z, 300.0 + 96.0, 3.0));

	F.Actor->SetActorRotation(FRotator(0.f, 180.f, 0.f));
	TestFalse(TEXT("facing away"), F.Finds());
	F.Actor->SetActorRotation(FRotator::ZeroRotator);

	AActor* Ceiling = F.AddBox(FVector(230.f, 0.f, 420.f), FVector(150.f, 300.f, 20.f));
	TestFalse(TEXT("no room to stand on top"), F.Finds());
	Ceiling->Destroy();
	AActor* Overhang = F.AddBox(FVector(0.f, 0.f, 240.f), FVector(60.f, 300.f, 10.f));
	TestFalse(TEXT("something above the head on the way up"), F.Finds());
	Overhang->Destroy();
	AActor* Beam = F.AddBox(FVector(10.f, 0.f, 420.f), FVector(20.f, 300.f, 20.f));
	TestFalse(TEXT("something above the hanging body, the spot on top is free"), F.Finds());
	Beam->Destroy();
	TestTrue(TEXT("clear again"), F.Finds());
	Wall->Destroy();

	// At 230 cm the legs would be in the floor.
	for (const float Height : {200.f, 230.f, 240.f, 340.f})
	{
		AActor* Other = F.AddWall(Height);
		TestEqual(FString::Printf(TEXT("%.0f cm wall"), Height), F.Finds(), Height == 240.f);
		Other->Destroy();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangWallRunTest, "ActionRoguelike.LedgeHang.WallRun", AR_TEST_FLAGS)
bool FARLedgeHangWallRunTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	const auto RunAt = [&F](double Distance, double Speed)
	{
		F.Actor->SetActorLocationAndRotation(FVector(FARLedgeHangFixture::WallX - Distance, 0.0, 98.0), FRotator::ZeroRotator, false, nullptr, ETeleportType::ResetPhysics);
		F.Actor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		F.Actor->GetCharacterMovement()->Velocity = FVector(Speed, 0.0, 0.0);
	};
	const auto Finds = [&F, &RunAt](double Distance, double Speed)
	{
		RunAt(Distance, Speed);
		FARHangLedge Ledge;
		return ARParkourProbe::FindWallRunLedge(*F.Actor, Ledge);
	};

	for (const float Height : {290.f, 300.f, 335.f, 365.f, 380.f})
	{
		AActor* Other = F.AddWall(Height);
		TestEqual(FString::Printf(TEXT("%.0f cm wall"), Height), Finds(250.0, 500.0), Height >= 300.f && Height <= 365.f);
		Other->Destroy();
	}
	AActor* Raised = F.AddWall(335.f, 100.f);
	TestFalse(TEXT("no wall under the first step"), Finds(250.0, 500.0));
	Raised->Destroy();

	F.AddWall(335.f);
	TestFalse(TEXT("stands"), Finds(250.0, 0.0));
	TestFalse(TEXT("too far away"), Finds(320.0, 500.0));
	AActor* Crate = F.AddBox(FVector(FARLedgeHangFixture::WallX - 130.f, 0.f, 30.f), FVector(20.f, 20.f, 30.f));
	TestFalse(TEXT("something in the way"), Finds(250.0, 500.0));
	Crate->Destroy();
	F.Actor->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	FARHangLedge Ledge;
	TestFalse(TEXT("in the air"), ARParkourProbe::FindWallRunLedge(*F.Actor, Ledge));

	const FMapProperty* Property = FindFProperty<FMapProperty>(UARGA_LedgeHang::StaticClass(), TEXT("GrabDatabases"));
	if (!TestNotNull(TEXT("the clips to grab with"), Property) || !TestNotNull(TEXT("ledge hang ability instance"), F.Ability())) { return false; }
	auto& Databases = *Property->ContainerPtrToValuePtr<TMap<EARGrabFrom, TObjectPtr<UPoseSearchDatabase>>>(F.Ability());
	Databases.Empty();
	RunAt(250.0, 500.0);
	TestFalse(TEXT("an ability without clips for it does not run up: the press stays a jump"), F.TryHang());
	Databases.Add(EARGrabFrom::WallRun, NewObject<UPoseSearchDatabase>());
	RunAt(250.0, 500.0);
	TestTrue(TEXT("with clips for it the same press runs up"), F.TryHang());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangWallRunMissTest, "ActionRoguelike.LedgeHang.WallRunMiss", AR_TEST_FLAGS)
bool FARLedgeHangWallRunMissTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("ar.Parkour.MoveNeeds"));
	if (!TestNotNull(TEXT("the switch"), Switch)) { return false; }
	IConsoleVariable* Kick = IConsoleManager::Get().FindConsoleVariable(TEXT("ar.Parkour.WallKick"));
	const bool bWasOn = Switch->GetBool();
	const bool bKicked = Kick->GetBool();
	ON_SCOPE_EXIT { Switch->Set(bWasOn); Kick->Set(bKicked); };
	TestTrue(TEXT("on by default"), Switch->GetDefaultValue().ToBool());

	enum class EEnd { Jumps, Hangs, Catches, Falls };
	struct FCase { const TCHAR* Name; float Height; float Distance; EEnd End; bool bOn = true; bool bLetsGo = false; bool bWindow = false; bool bKicks = false; float Speed = 500.f; float Nearest = -1000.f; float Hold = 0.f; };
	const FCase Cases[] = {
		{TEXT("switched off, a 400 cm wall: jumps"), 400.f, 250.f, EEnd::Jumps, false},
		{TEXT("a 400 cm wall: runs up, misses and falls"), 400.f, 250.f, EEnd::Falls},
		{TEXT("pressed a few steps too early: runs on first"), 400.f, 380.f, EEnd::Falls},
		{TEXT("a wall without a top in sight"), 1200.f, 250.f, EEnd::Falls},
		{TEXT("a 350 cm wall: still holds it"), 350.f, 250.f, EEnd::Hangs},
		{TEXT("too near to run up"), 400.f, 120.f, EEnd::Jumps},
		{TEXT("too near to run up: kicks the wall in the jump"), 400.f, 120.f, EEnd::Falls, true, false, false, true},
		{TEXT("the same switched off"), 400.f, 120.f, EEnd::Jumps, false, false, false, true},
		{TEXT("the key let go"), 400.f, 250.f, EEnd::Jumps, true, true},
		{TEXT("a window where the hands get to"), 400.f, 250.f, EEnd::Jumps, true, false, true},
		{TEXT("stands at a 400 cm wall without a key: reaches up, misses and falls"), 400.f, 70.f, EEnd::Falls, true, false, false, false, 0.f},
		{TEXT("walks at it"), 400.f, 110.f, EEnd::Falls, true, false, false, false, 200.f},
		{TEXT("walks, pressed a little too early: walks on first"), 400.f, 170.f, EEnd::Falls, true, false, false, false, 200.f},
		{TEXT("walks, pressed a second too early: walks on first"), 400.f, 290.f, EEnd::Falls, true, false, false, false, 200.f},
		{TEXT("stands too far away without a key: reaches up, the wall does not pull"), 400.f, 110.f, EEnd::Falls, true, false, false, false, 0.f, 60.f},
		{TEXT("walks at a 350 cm wall: only a run gets up there"), 350.f, 110.f, EEnd::Falls, true, false, false, false, 200.f},
		{TEXT("walks at a 310 cm wall: still holds it"), 310.f, 70.f, EEnd::Hangs, true, false, false, false, 200.f},
		{TEXT("stands there switched off"), 400.f, 70.f, EEnd::Jumps, false, false, false, false, 0.f},
		{TEXT("runs at a strip it can hold: catches it from the jump"), 575.f, 250.f, EEnd::Catches, true, false, false, false, 500.f, -1000.f, 290.f},
		{TEXT("the same, pressed too early: runs on first"), 575.f, 440.f, EEnd::Catches, true, false, false, false, 500.f, -1000.f, 290.f},
		{TEXT("the kick leaves the strip to the hands"), 575.f, 250.f, EEnd::Catches, true, false, false, true, 500.f, -1000.f, 290.f},
		{TEXT("walks at the strip, pressed too early"), 575.f, 290.f, EEnd::Catches, true, false, false, false, 200.f, -1000.f, 290.f},
		{TEXT("stands under the strip without a key"), 575.f, 110.f, EEnd::Hangs, true, false, false, false, 0.f, -1000.f, 290.f},
		{TEXT("a strip only a run up the wall gets to"), 575.f, 250.f, EEnd::Hangs, true, false, false, false, 500.f, -1000.f, 350.f},
		{TEXT("a strip just too high"), 575.f, 250.f, EEnd::Falls, true, false, false, false, 500.f, -1000.f, 382.f},
	};
	for (const FCase& Case : Cases)
	{
		Switch->Set(Case.bOn);
		FARLedgeHangFixture F;
		if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
		UCharacterMovementComponent* Movement = F.Actor->GetCharacterMovement();
		FindFProperty<FBoolProperty>(Movement->GetClass(), TEXT("bGaspLocomotion"))->SetPropertyValue_InContainer(Movement, true);
		const FMapProperty* Databases = FindFProperty<FMapProperty>(UARGA_LedgeHang::StaticClass(), TEXT("GrabDatabases"));
		Databases->ContainerPtrToValuePtr<TMap<EARGrabFrom, TObjectPtr<UPoseSearchDatabase>>>(F.Ability())->Add(EARGrabFrom::WallRun, NewObject<UPoseSearchDatabase>());
		Kick->Set(Case.bKicks);
		// Without a skeleton the hips are read where the mesh is.
		F.Actor->GetMesh()->SetRelativeLocation(FVector::ZeroVector);
		const FObjectProperty* KickClips = FindFProperty<FObjectProperty>(UARGA_LedgeHang::StaticClass(), TEXT("KickAnim"));
		for (int32 Side = 0; Side < 2; ++Side)
		{
			KickClips->SetObjectPropertyValue_InContainer(F.Ability(), NewObject<UAnimSequence>(), Side);
		}
		if (Case.bWindow)
		{
			F.AddWall(330.f);
			F.AddWall(Case.Height, 370.f);
		}
		else
		{
			F.AddWall(Case.Height);
		}
		if (Case.Hold > 0.f)
		{
			F.AddHold(0.f, 382.f);
			F.AddHold(0.f, Case.Hold);
		}
		F.Actor->SetActorLocation(FVector(FARLedgeHangFixture::WallX - Case.Distance, 0.0, 98.0), false, nullptr, ETeleportType::ResetPhysics);
		F.Tick(0.1f);
		F.HoldKeys(0.f, Case.Speed / 500.f, 0.04f);
		Movement->Velocity = FVector(Case.Speed, 0.0, 0.0);
		// A full push would make a run of the walk.
		const float Push = Case.bLetsGo ? 0.f : Case.Speed / 500.f;
		F.HoldKeys(0.f, Push, 0.02f);
		CastChecked<AARPlayerCharacter>(F.Actor)->ARJump();
		bool bHung = false;
		bool bJumped = false;
		double Highest = 0.0;
		double Nearest = UE_BIG_NUMBER;
		for (int32 Step = 0; Step < 150; ++Step)
		{
			F.HoldKeys(0.f, Push, 0.02f);
			bHung |= F.HasHangTags();
			bJumped |= !bHung && F.Mode() == MOVE_Falling;
			Highest = FMath::Max(Highest, F.FeetZ());
			Nearest = FMath::Min(Nearest, FARLedgeHangFixture::WallX - F.Actor->GetActorLocation().X);
		}
		TestTrue(FString(Case.Name) + TEXT(" (distance to the wall)"), Nearest >= Case.Nearest);
		TestEqual(FString(Case.Name) + TEXT(" (jump)"), bJumped, Case.End == EEnd::Jumps || Case.End == EEnd::Catches);
		TestEqual(FString(Case.Name) + TEXT(" (up the wall)"), bHung, Case.End != EEnd::Jumps);
		if (Case.End == EEnd::Hangs || Case.End == EEnd::Catches)
		{
			TestTrue(FString(Case.Name) + TEXT(" (stays up there)"), Case.Hold > 0.f ? F.FeetZ() > 50.0 : Highest > Case.Height - 10.0);
		}
		if (Case.End == EEnd::Falls)
		{
			const double Hands = Case.Speed < ARMoveNeeds::WallRun.MinSpeed ? ARLedgeHang::MissedReachHeight : ARLedgeHang::MissedLedgeHeight;
			TestTrue(FString(Case.Name) + TEXT(" (gets as high as at a ledge there)"), FMath::IsNearlyEqual(Highest, Hands - ARLedgeHang::LedgeAboveFeet, 30.0));
			TestTrue(FString(Case.Name) + TEXT(" (back on the floor, free to go on)"), Movement->IsMovingOnGround() && !F.HasHangTags() && !F.IgnoresAnything());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangClimbTest, "ActionRoguelike.LedgeHang.GrabHangClimb", AR_TEST_FLAGS)
bool FARLedgeHangClimbTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	TestFalse(TEXT("nothing to grab: the press stays a jump"), F.TryHang());
	F.Actor->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	TestTrue(TEXT("flying without a hang (a parkour move) stays on the ground for GASP"), F.Actor->GetMovementMode() == MovementModeTags::Grounded);
	F.Actor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);

	F.AddWall(300.f);
	if (!TestTrue(TEXT("grabs"), F.TryHang())) { return false; }
	TestTrue(TEXT("tags on"), F.HasHangTags());
	F.Tick(1.f);
	TestTrue(TEXT("hangs"), F.HasHangTags());
	TestEqual(TEXT("hang height"), F.FeetZ(), 300.0 - ARLedgeHang::LedgeAboveFeet, 1.0);
	TestTrue(TEXT("hanging is in the air for GASP"), F.Actor->GetMovementMode() == MovementModeTags::InAir);

	const FVector Hanging = F.Actor->GetActorLocation();
	F.Tick(3.f);
	TestTrue(TEXT("stays where it hangs"), F.Actor->GetActorLocation().Equals(Hanging, 0.1));

	FARHangLedge Ledge;
	AActor* Blocker = F.AddBox(FVector(FARLedgeHangFixture::WallX + 60.f, 0.f, 380.f), FVector(20.f, 20.f, 60.f));
	F.Ability()->Go(ARLedgeHang::EWay::Up);
	F.Tick(1.f);
	TestTrue(TEXT("something stands on top: keeps hanging"), F.HasHangTags() && F.Actor->GetActorLocation().Equals(Hanging, 0.1));
	Blocker->Destroy();
	AActor* Beam = F.AddBox(FVector(10.f, 0.f, 420.f), FVector(20.f, 300.f, 20.f));
	F.Ability()->Go(ARLedgeHang::EWay::Up);
	F.Tick(1.f);
	TestTrue(TEXT("something came above the body: keeps hanging"), F.HasHangTags() && F.Actor->GetActorLocation().Equals(Hanging, 0.1));
	Beam->Destroy();

	F.Ability()->Go(ARLedgeHang::EWay::Up);
	F.Tick(1.2f);
	TestFalse(TEXT("tags off"), F.ASC->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()) || F.ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()));
	TestEqual(TEXT("stands on the top"), F.FeetZ(), 300.0, 4.0);
	TestTrue(TEXT("walking"), F.Mode() == MOVE_Walking && F.Actor->GetMovementMode() == MovementModeTags::Grounded);
	TestFalse(TEXT("collides with the wall again"), F.IgnoresAnything());

	for (const ARLedgeHang::EWay Last : {ARLedgeHang::EWay::Up, ARLedgeHang::EWay::Down})
	{
		F.StandAtOrigin();
		F.Tick(0.1f);
		TestTrue(TEXT("grabs again"), F.TryHang());
		F.Ability()->Go(Last == ARLedgeHang::EWay::Up ? ARLedgeHang::EWay::Down : ARLedgeHang::EWay::Up);
		F.Tick(0.1f);
		F.Ability()->Go(Last);
		F.Tick(0.1f);
		TestTrue(TEXT("presses during the grab do not cut it"), F.HasHangTags());
		F.Tick(2.5f);
		TestTrue(TEXT("the last one is done after it"), !F.HasHangTags() && FMath::IsNearlyEqual(F.FeetZ(), Last == ARLedgeHang::EWay::Up ? 300.0 : 0.0, 4.0));
	}
	F.StandAtOrigin();
	F.Tick(0.1f);
	TestTrue(TEXT("grabs once more"), F.TryHang());
	F.Ability()->Go(ARLedgeHang::EWay::Up);
	F.Actor->Stagger(FVector::ZeroVector, 0.1f);
	F.Tick(1.f);
	TestTrue(TEXT("hangs after a grab that was cut"), F.HangAtOrigin());
	F.Tick(1.f);
	TestTrue(TEXT("a press before the cut is forgotten"), F.HasHangTags());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangLeaveTest, "ActionRoguelike.LedgeHang.LetGoAndCancel", AR_TEST_FLAGS)
bool FARLedgeHangLeaveTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	F.AddWall(300.f);

	for (const bool bStagger : {false, true})
	{
		const FString Case = bStagger ? TEXT("stagger: ") : TEXT("let go: ");
		F.StandAtOrigin();
		F.Tick(0.1f);
		if (!TestTrue(Case + TEXT("grabs"), F.TryHang())) { return false; }
		F.Tick(1.f);
		TestTrue(Case + TEXT("hangs"), F.HasHangTags());

		if (bStagger)
		{
			F.Actor->Stagger(FVector::ZeroVector, 0.5f);
		}
		else
		{
			F.Ability()->LetGo();
		}
		F.Tick(0.2f);
		TestFalse(Case + TEXT("tags off"), F.ASC->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()) || F.ASC->HasMatchingGameplayTag(TAG_State_Parkouring.GetTag()));
		TestFalse(Case + TEXT("collides with the wall again"), F.IgnoresAnything());
		F.Tick(1.5f);
		TestEqual(Case + TEXT("back on the floor"), F.FeetZ(), 0.0, 4.0);
		TestTrue(Case + TEXT("in front of the wall"), F.Actor->GetActorLocation().X < FARLedgeHangFixture::WallX);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangCatchTest, "ActionRoguelike.LedgeHang.CatchInJump", AR_TEST_FLAGS)
bool FARLedgeHangCatchTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	F.AddWall(300.f);
	F.Actor->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	const auto Catches = [&F](double FeetZ, double DistanceToWall, double FloorZ)
	{
		F.Actor->SetActorLocation(FVector(FARLedgeHangFixture::WallX - DistanceToWall, 0.0, FeetZ + 98.0));
		F.Actor->GetCharacterMovement()->Velocity = FVector(500.0, 0.0, 100.0);
		return F.Ability()->CanCatchInJump(FloorZ);
	};
	TestTrue(TEXT("a 300 cm wall within reach"), Catches(50.0, 100.0, 0.0));
	TestFalse(TEXT("too far away"), Catches(50.0, 200.0, 0.0));
	TestFalse(TEXT("jumped from a floor from which it can be climbed"), Catches(80.0, 100.0, 40.0));

	// Feet at the top of the jump: over them the ledge is no higher than one that is grabbed from the floor.
	constexpr double TopOfJump = 90.0;
	TestFalse(TEXT("300 cm over raised feet, 390 over the floor"), Catches(TopOfJump, 100.0, -90.0));
	TestFalse(TEXT("nor with another press in the air"), F.Ability()->IsInReachFrom(-90.0));
	TestTrue(TEXT("320 cm from take-off is still in reach"), Catches(TopOfJump, 100.0, -20.0) && F.Ability()->IsInReachFrom(-20.0));
	TestFalse(TEXT("350 cm: no automatic grab even at running speed"), Catches(TopOfJump, 100.0, -50.0));
	TestFalse(TEXT("a second press cannot replace the kick"), F.Ability()->IsInReachFrom(-50.0));
	TestFalse(TEXT("no run-up from a stand or walk"), F.Ability()->IsHeightInReach(350.0, 0.0) || F.Ability()->IsHeightInReach(350.0, 200.0));
	TestTrue(TEXT("a run can reach 350 cm"), F.Ability()->IsHeightInReach(350.0, 500.0));
	TestFalse(TEXT("400 cm is too high even at a run"), F.Ability()->IsHeightInReach(400.0, 500.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangFallTest, "ActionRoguelike.LedgeHang.CatchInFall", AR_TEST_FLAGS)
bool FARLedgeHangFallTest::RunTest(const FString& Parameters)
{
	// Off a roof at RoofZ, with a wall in front whose top is Top above it. Without an anim instance only the hang starts here, 208 to 320 cm over the feet.
	constexpr double RoofZ = 600.0;
	struct FCase { const TCHAR* Name; float Top; float Forward; bool bHangs; bool bPresses = false; float FloorUnder = 600.f; };
	const FCase Cases[] = {
		{TEXT("the key held into the wall: catches"), 100.f, 1.f, true},
		{TEXT("no key: falls"), 100.f, 0.f, false},
		{TEXT("the key away from it: falls"), 100.f, -1.f, false},
		{TEXT("a low step down: lands"), 100.f, 1.f, false, false, 190.f},
		{TEXT("too fast by the time the ledge is in reach: falls"), -100.f, 1.f, false},
		{TEXT("no key, but pressed before it was in reach: catches"), 100.f, 0.f, true, true},
	};
	for (const FCase& Case : Cases)
	{
		FARLedgeHangFixture F;
		if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
		UCharacterMovementComponent* Movement = F.Actor->GetCharacterMovement();
		FindFProperty<FBoolProperty>(Movement->GetClass(), TEXT("bGaspLocomotion"))->SetPropertyValue_InContainer(Movement, true);
		F.AddWall(RoofZ + Case.Top);
		F.AddBox(FVector(0.0, 0.0, RoofZ - Case.FloorUnder - 10.0), FVector(60.0, 300.0, 10.0));
		F.Actor->SetActorLocation(FVector(0.0, 0.0, RoofZ + 98.0), false, nullptr, ETeleportType::ResetPhysics);
		Movement->SetMovementMode(MOVE_Falling);
		F.HoldKeys(0.f, Case.Forward, 0.2f);
		if (Case.bPresses)
		{
			CastChecked<AARPlayerCharacter>(F.Actor)->ARJump();
		}
		F.HoldKeys(0.f, Case.Forward, 0.6f);
		TestEqual(Case.Name, F.HasHangTags(), Case.bHangs);
		if (Case.bHangs && Case.Forward == 0.f)
		{
			F.Tick(1.f);
			F.Ability()->LetGo();
			TestFalse(TEXT("lets go"), F.HasHangTags());
			bool bHung = false;
			for (int32 Step = 0; Step < 50; ++Step)
			{
				F.HoldKeys(0.f, 1.f, 0.02f);
				bHung |= F.HasHangTags();
			}
			TestFalse(TEXT("with the key into the wall again: not the same ledge"), bHung);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangShimmyTest, "ActionRoguelike.LedgeHang.Shimmy", AR_TEST_FLAGS)
bool FARLedgeHangShimmyTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	constexpr double WallEnd = 300.0;
	constexpr double Step = ARLedgeHang::ShimmyStep;
	F.AddWall(300.f);
	for (const float Side : {-1.f, 1.f})
	{
		// A lower wall at each end, or the body would go around the corner.
		F.AddBox(FVector(FARLedgeHangFixture::WallX + 150.f, Side * (WallEnd + 50.f), 140.f), FVector(150.f, 50.f, 140.f));
	}
	if (!TestTrue(TEXT("hangs"), F.HangAtOrigin())) { return false; }
	const FVector Start = F.Actor->GetActorLocation();

	F.Ability()->Shimmy(FVector::ForwardVector);
	F.FinishStep();
	TestTrue(TEXT("a push into the wall does nothing"), F.Actor->GetActorLocation().Equals(Start, 0.1));
	F.Ability()->Shimmy(FVector::RightVector);
	F.FinishStep();
	TestTrue(TEXT("a tap: one step to the right"), F.Actor->GetActorLocation().Equals(Start + FVector(0.0, Step, 0.0), 1.0));
	F.Ability()->Shimmy(FVector::LeftVector);
	F.FinishStep();
	TestTrue(TEXT("and one back"), F.Actor->GetActorLocation().Equals(Start, 1.0));

	for (const int32 Side : {1, -1})
	{
		F.HoldShimmy(Side, 9.f);
		F.FinishStep();
		const FVector End = F.Actor->GetActorLocation();
		TestTrue(FString::Printf(TEXT("side %d: still hangs, both hands on the ledge: y %.1f"), Side, End.Y), F.HasHangTags() && Side * End.Y + ARLedgeHang::HandReach <= WallEnd + 1.0);
		TestTrue(TEXT("no room for another step"), Side * End.Y + ARLedgeHang::HandReach + Step > WallEnd - 1.0);
		TestTrue(TEXT("same height and distance to the wall"), FMath::IsNearlyEqual(End.Z, Start.Z, 0.5) && FMath::IsNearlyEqual(End.X, Start.X, 0.5));
	}

	const double HangY = F.Actor->GetActorLocation().Y;
	F.Ability()->Shimmy(FVector::RightVector);
	F.Tick(0.2f);
	F.Ability()->Go(ARLedgeHang::EWay::Up);
	F.HoldShimmy(1, 2.2f);
	TestFalse(TEXT("jump during a step: climbs when the step is done, even with the key held"), F.HasHangTags());
	TestEqual(TEXT("onto the top"), F.FeetZ(), 300.0, 4.0);
	TestEqual(TEXT("at the end of the step"), F.Actor->GetActorLocation().Y, HangY + Step, 2.0);
	TestFalse(TEXT("collides with the wall again"), F.IgnoresAnything());

	for (const bool bStagger : {false, true})
	{
		const FString Case = bStagger ? TEXT("stagger in the middle of a step: ") : TEXT("lets go in the middle of a step: ");
		if (!TestTrue(Case + TEXT("hangs"), F.HangAtOrigin())) { return false; }
		F.Ability()->Shimmy(FVector::RightVector);
		F.Tick(0.2f);
		bStagger ? F.Actor->Stagger(FVector::ZeroVector, 0.5f) : F.Ability()->LetGo();
		F.Tick(0.1f);
		TestFalse(Case + TEXT("over"), F.HasHangTags() || F.IgnoresAnything());
		F.Tick(1.5f);
		TestEqual(Case + TEXT("back on the floor"), F.FeetZ(), 0.0, 4.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangShimmyBlockedTest, "ActionRoguelike.LedgeHang.ShimmyOverSeamsAndObstacles", AR_TEST_FLAGS)
bool FARLedgeHangShimmyBlockedTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	// Pieces of wall side by side along Y, 100 cm wide, and the hang in the middle of the one around y 0.
	const auto AddPiece = [&F](float Y, float TopZ, float FaceX = FARLedgeHangFixture::WallX)
	{
		return F.AddBox(FVector(FaceX + 150.f, Y, TopZ * 0.5f), FVector(150.f, 50.f, TopZ * 0.5f));
	};
	AActor* First = AddPiece(0.f, 300.f);
	const auto StepsRight = [&F]
	{
		F.HoldShimmy(1, 5.f);
		F.FinishStep();
		return FMath::RoundToInt32(F.Actor->GetActorLocation().Y / ARLedgeHang::ShimmyStep);
	};

	AActor* Neighbours[] = {AddPiece(100.f, 300.f), AddPiece(200.f, 300.f), AddPiece(300.f, 280.f)};
	if (!TestTrue(TEXT("hangs"), F.HangAtOrigin())) { return false; }
	const double HangX = F.Actor->GetActorLocation().X;
	F.Ability()->Shimmy(FVector::RightVector);
	F.FinishStep();
	const auto Ignored = F.Actor->GetCapsuleComponent()->GetMoveIgnoreComponents();
	TestTrue(TEXT("across a seam: may overlap both pieces"), Ignored.Contains(First->GetRootComponent()) && Ignored.Contains(Neighbours[0]->GetRootComponent()));
	TestEqual(TEXT("goes on over the seams, to the end of the last piece"), StepsRight(), 3);
	TestEqual(TEXT("the pieces do not push the body away"), F.Actor->GetActorLocation().X, HangX, 0.5);
	F.Ability()->LetGo();
	F.Tick(0.1f);
	TestFalse(TEXT("collides with every piece again"), F.IgnoresAnything());
	for (AActor* Piece : Neighbours) { Piece->Destroy(); }

	struct FCase { const TCHAR* What; FVector Center; FVector Extent; };
	const FCase Cases[] = {
		{TEXT("20 cm lower"), FVector(230.f, 100.f, 140.f), FVector(150.f, 50.f, 140.f)},
		{TEXT("20 cm higher"), FVector(230.f, 100.f, 160.f), FVector(150.f, 50.f, 160.f)},
		{TEXT("a higher wall across"), FVector(0.f, 100.f, 200.f), FVector(80.f, 50.f, 200.f)},
	};
	for (const FCase& Case : Cases)
	{
		AActor* Box = F.AddBox(Case.Center, Case.Extent);
		if (!TestTrue(FString(TEXT("hangs: ")) + Case.What, F.HangAtOrigin())) { return false; }
		TestEqual(FString(TEXT("stays: ")) + Case.What, StepsRight(), 0);
		Box->Destroy();
	}

	for (const float Turn : {10.f, 20.f})
	{
		// Turns away from the body around the end of the first piece's face.
		const FRotator Rotation(0.f, -Turn, 0.f);
		AActor* Turned = F.AddBox(FVector(FARLedgeHangFixture::WallX, 50.f, 150.f) + Rotation.RotateVector(FVector(150.f, 150.f, 0.f)), FVector(150.f, 150.f, 150.f));
		Turned->SetActorRotation(Rotation);
		if (!TestTrue(TEXT("hangs next to a turned wall"), F.HangAtOrigin())) { return false; }
		const int32 Steps = StepsRight();
		TestTrue(FString::Printf(TEXT("wall turned by %.0f degrees: %d steps"), Turn, Steps), Turn < 15.f ? Steps >= 3 : Steps <= 1);
		Turned->Destroy();
	}

	AActor* Neighbour = AddPiece(100.f, 300.f);
	AddPiece(200.f, 280.f);
	if (!TestTrue(TEXT("hangs above a passer-by"), F.HangAtOrigin())) { return false; }
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAREnemyCharacter* Below = F.WorldWrapper.GetTestWorld()->SpawnActor<AAREnemyCharacter>(FVector(20.f, 100.f, 98.f), FRotator::ZeroRotator, Params);
	TestEqual(TEXT("somebody stands in the way below"), StepsRight(), 0);
	Below->Destroy();
	AActor* Crate = F.AddBox(FVector(40.f, 100.f, 40.f), FVector(40.f, 50.f, 40.f));
	TestEqual(TEXT("a crate where the legs would be, lower than the capsule"), StepsRight(), 0);
	Crate->Destroy();
	TestEqual(TEXT("goes on when they are gone"), StepsRight(), 2);
	Neighbour->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangCornerTest, "ActionRoguelike.LedgeHang.Corners", AR_TEST_FLAGS)
bool FARLedgeHangCornerTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	constexpr double WallX = FARLedgeHangFixture::WallX;
	const auto Facing = [&F](const FVector& Direction) { return FVector::DotProduct(F.Actor->GetActorForwardVector(), Direction) > 0.999; };

	// A free-standing block, 200 cm wide and deep.
	AActor* Block = F.AddBox(FVector(WallX + 100.f, 0.f, 150.f), FVector(100.f, 100.f, 150.f));
	for (const int32 Side : {1, -1})
	{
		if (!TestTrue(TEXT("hangs from the block"), F.HangAtOrigin())) { return false; }
		const FVector Start = F.Actor->GetActorLocation();
		F.HoldAlong(Side, 1.5f);
		F.FinishStep();
		TestTrue(TEXT("around the first corner: faces the wall's end"), Facing(FVector(0.0, -Side, 0.0)));
		TestEqual(TEXT("past the corner"), F.Actor->GetActorLocation().X, WallX + ARLedgeHang::PastOutsideCorner, 1.0);

		double Turned = 90.0;
		float LastYaw = F.Actor->GetActorRotation().Yaw;
		for (int32 Tick = 0; Tick < 600 && Turned < 359.0; ++Tick)
		{
			F.HoldAlong(Side, 0.02f);
			const float Yaw = F.Actor->GetActorRotation().Yaw;
			Turned -= Side * FMath::FindDeltaAngleDegrees(LastYaw, Yaw);
			LastYaw = Yaw;
		}
		F.FinishStep();
		const FVector End = F.Actor->GetActorLocation();
		TestEqual(TEXT("all the way round"), Turned, 360.0, 1.0);
		TestTrue(TEXT("on the first face again, same height and distance"), F.HasHangTags() && Facing(FVector::ForwardVector)
			&& FMath::IsNearlyEqual(End.X, Start.X, 0.5) && FMath::IsNearlyEqual(End.Z, Start.Z, 0.5));
	}
	F.Ability()->Go(ARLedgeHang::EWay::Up);
	F.Tick(1.2f);
	TestEqual(TEXT("climbs onto the block"), F.FeetZ(), 300.0, 4.0);
	TestFalse(TEXT("collides with the block again"), F.HasHangTags() || F.IgnoresAnything());

	// A wall across the way, as high as the ledge.
	AActor* Across = F.AddBox(FVector(-20.f, 170.f, 150.f), FVector(100.f, 70.f, 150.f));
	if (!TestTrue(TEXT("hangs next to the inside corner"), F.HangAtOrigin())) { return false; }
	F.HoldAlong(1, 1.f);
	F.FinishStep();
	TestTrue(TEXT("onto the wall across"), F.HasHangTags() && Facing(FVector::RightVector));
	TestEqual(TEXT("away from the corner"), F.Actor->GetActorLocation().X, WallX - ARLedgeHang::PastInsideCorner, 1.0);
	F.HoldAlong(-1, 1.f);
	F.FinishStep();
	TestTrue(TEXT("and back"), F.HasHangTags() && Facing(FVector::ForwardVector));
	Across->Destroy();

	const auto StaysOnFirstFace = [&]
	{
		const bool bHung = F.HangAtOrigin();
		F.HoldAlong(1, 3.f);
		F.FinishStep();
		return bHung && F.HasHangTags() && Facing(FVector::ForwardVector);
	};
	AActor* InTheWay = F.AddBox(FVector(WallX + 50.f, 170.f, 100.f), FVector(20.f, 20.f, 100.f));
	TestTrue(TEXT("something stands around the corner"), StaysOnFirstFace());
	InTheWay->Destroy();

	for (const bool bStagger : {false, true})
	{
		const FString Case = bStagger ? TEXT("stagger half way round: ") : TEXT("lets go half way round: ");
		if (!TestTrue(Case + TEXT("hangs"), F.HangAtOrigin())) { return false; }
		F.HoldAlong(1, 1.5f);
		TestTrue(Case + TEXT("on the way"), Facing(FVector::LeftVector) && F.Actor->GetActorLocation().X < WallX + ARLedgeHang::PastOutsideCorner - 5.0);
		bStagger ? F.Actor->Stagger(FVector::ZeroVector, 0.5f) : F.Ability()->LetGo();
		F.Tick(0.1f);
		TestFalse(Case + TEXT("over"), F.HasHangTags() || F.IgnoresAnything());
		F.Tick(1.5f);
		TestEqual(Case + TEXT("back on the floor"), F.FeetZ(), 0.0, 4.0);
	}
	Block->Destroy();

	AActor* Thin = F.AddBox(FVector(WallX + 30.f, 0.f, 150.f), FVector(30.f, 100.f, 150.f));
	TestTrue(TEXT("the end of a thin wall: no room for both hands"), StaysOnFirstFace());
	Thin->Destroy();
	AActor* Straight = F.AddBox(FVector(WallX + 150.f, 0.f, 150.f), FVector(150.f, 100.f, 150.f));
	AActor* Slanted = F.AddBox(FVector(WallX + 150.f, 100.f, 150.f), FVector(100.f, 100.f, 150.f));
	Slanted->SetActorRotation(FRotator(0.f, 45.f, 0.f));
	TestTrue(TEXT("a corner of 45 degrees"), StaysOnFirstFace());
	Slanted->Destroy();
	Straight->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangDropInTest, "ActionRoguelike.LedgeHang.DropIn", AR_TEST_FLAGS)
bool FARLedgeHangDropInTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	constexpr double EdgeX = 100.0;
	const auto AddPlatform = [&F](float TopZ, float Thickness) { return F.AddBox(FVector(EdgeX - 200.0, 0.0, TopZ - Thickness * 0.5f), FVector(200.f, 300.f, Thickness * 0.5f)); };
	/** Stands on the platform ToEdge from its edge, turned Yaw away from it, and presses the key in Push. */
	const auto DropsFrom = [&F](double TopZ, double ToEdge, float Yaw, const FVector& Push)
	{
		F.Ability()->LetGo();
		F.Actor->SetActorLocationAndRotation(FVector(EdgeX - ToEdge, 0.0, TopZ + 98.0), FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::ResetPhysics);
		F.Actor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		F.Tick(0.2f);
		TOptional<double> Stop;
		return F.Ability()->DropIn(Push, Stop);
	};
	const FVector Over = FVector::ForwardVector;

	AActor* Platform = AddPlatform(300.f, 300.f);
	TestTrue(TEXT("jump at the edge stays a jump"), !DropsFrom(300.0, 50.0, 0.f, FVector::ZeroVector) && !F.TryHang());
	TestFalse(TEXT("pushes back from the edge"), DropsFrom(300.0, 50.0, 0.f, -Over));
	TestFalse(TEXT("the edge is too far ahead"), DropsFrom(300.0, 100.0, 0.f, Over));
	TestFalse(TEXT("turned away from the edge"), DropsFrom(300.0, 50.0, 45.f, Over));
	AActor* Crate = F.AddBox(FVector(EdgeX + 45.0, 0.0, 40.0), FVector(40.f, 40.f, 40.f));
	TestFalse(TEXT("a crate where the legs would be"), DropsFrom(300.0, 50.0, 0.f, Over));
	Crate->Destroy();
	TestFalse(TEXT("none of these started anything"), F.HasHangTags() || F.IgnoresAnything());

	for (const TPair<double, float>& Start : {TPair<double, float>(50.0, 0.f), TPair<double, float>(50.0, 25.f), TPair<double, float>(-10.0, 0.f)})
	{
		if (!TestTrue(FString::Printf(TEXT("climbs down from %.0f cm, turned %.0f"), Start.Key, Start.Value), DropsFrom(300.0, Start.Key, Start.Value, Over))) { return false; }
		TOptional<double> Stop;
		TestFalse(TEXT("a second press does nothing"), F.Ability()->DropIn(Over, Stop));
		F.Tick(1.2f);
		TestTrue(TEXT("hangs, in the air for GASP"), F.HasHangTags() && F.Ability()->IsOnLedge() && F.Actor->GetMovementMode() == MovementModeTags::InAir);
		TestEqual(TEXT("below the edge"), F.FeetZ(), 300.0 - ARLedgeHang::LedgeAboveFeet, 1.0);
		TestTrue(TEXT("outside, facing the wall"), F.Actor->GetActorLocation().X > EdgeX + ARLedgeHang::WallDistance - 1.0
			&& FVector::DotProduct(F.Actor->GetActorForwardVector(), -Over) > 0.999);
	}
	F.Ability()->Go(ARLedgeHang::EWay::Up);
	F.Tick(1.2f);
	TestEqual(TEXT("and back up"), F.FeetZ(), 300.0, 4.0);
	TestFalse(TEXT("collides with the platform again"), F.HasHangTags() || F.IgnoresAnything());

	// Running, each frame like the player's Tick: far enough to stop as softly as at a wall, and too late for that.
	UCharacterMovementComponent* Movement = F.Actor->GetCharacterMovement();
	Movement->MaxWalkSpeed = 500.f;
	for (const double ToEdge : {130.0, 30.0})
	{
		const FString Case = FString::Printf(TEXT("running, %.0f cm: "), ToEdge);
		DropsFrom(300.0, ToEdge, 0.f, FVector::ZeroVector);
		Movement->Velocity = Over * 500.0;
		TOptional<double> Stop;
		TestTrue(Case + TEXT("brakes first"), !F.Ability()->DropIn(Over, Stop) && Stop.IsSet());
		double Speed = 0.0;
		bool bDrops = false;
		for (int32 Frame = 0; Frame < 40 && !bDrops && Stop; ++Frame)
		{
			F.Actor->AddMovementInput(Over);
			F.Tick(1.f / 60.f);
			Speed = Movement->Velocity.Size2D();
			bDrops = F.Ability()->DropIn(Over, Stop);
		}
		TestTrue(Case + TEXT("then climbs down"), bDrops && F.HasHangTags() && !Stop);
		TestTrue(Case + FString::Printf(TEXT("nearly at a stand (%.0f cm/s)"), Speed), Speed > 0.0 && Speed < 200.0);
		F.Tick(1.2f);
		TestTrue(Case + TEXT("and hangs"), F.Ability()->IsOnLedge());
	}
	DropsFrom(300.0, 130.0, 0.f, FVector::ZeroVector);
	Movement->Velocity = Over * 500.0;
	TOptional<double> LeftStop;
	F.Ability()->DropIn(Over, LeftStop);
	TestTrue(TEXT("running, pushed elsewhere while braking: called off"), LeftStop.IsSet() && !F.Ability()->DropIn(-Over, LeftStop) && !LeftStop.IsSet());
	DropsFrom(300.0, 160.0, 0.f, FVector::ZeroVector);
	Movement->Velocity = Over * 500.0;
	TOptional<double> FarStop;
	TestFalse(TEXT("running, 160 cm: too far to brake for"), F.Ability()->DropIn(Over, FarStop) || FarStop.IsSet());
	Movement->StopMovementImmediately();

	if (!TestTrue(TEXT("climbs down again"), DropsFrom(300.0, 50.0, 0.f, Over))) { return false; }
	F.Tick(0.3f);
	F.Actor->Stagger(FVector::ZeroVector, 0.5f);
	F.Tick(0.1f);
	TestFalse(TEXT("hit on the way down: over"), F.HasHangTags() || F.IgnoresAnything());
	F.Tick(1.5f);
	TestTrue(TEXT("lands on a floor"), F.Actor->GetCharacterMovement()->IsMovingOnGround());
	Platform->Destroy();

	AActor* Low = AddPlatform(220.f, 220.f);
	TestFalse(TEXT("220 cm: the legs would reach the floor"), DropsFrom(220.0, 50.0, 0.f, Over));
	Low->Destroy();
	Low = AddPlatform(240.f, 240.f);
	TestTrue(TEXT("240 cm: they do not"), DropsFrom(240.0, 50.0, 0.f, Over));
	F.Ability()->LetGo();
	Low->Destroy();
	AActor* Slab = AddPlatform(300.f, 30.f);
	TestFalse(TEXT("a slab without a wall below its edge"), DropsFrom(300.0, 50.0, 0.f, Over));
	Slab->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangKeysTest, "ActionRoguelike.LedgeHang.UpAndDownKeys", AR_TEST_FLAGS)
bool FARLedgeHangKeysTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
	AActor* Wall = F.AddWall(300.f);

	for (const float Up : {1.f, -1.f})
	{
		const FString Key = Up > 0.f ? TEXT("up: ") : TEXT("down: ");
		if (!TestTrue(Key + TEXT("hangs"), F.HangAtOrigin())) { return false; }
		F.Ability()->LetGo();
		F.StandAtOrigin();
		F.Tick(0.1f);
		TestTrue(Key + TEXT("grabs again"), F.TryHang());
		for (int32 Step = 0; Step < 125 && F.HasHangTags(); ++Step)
		{
			F.HoldKeys(0.f, Up, 0.02f);
		}
		if (Up > 0.f)
		{
			TestTrue(Key + TEXT("held since before the hang: climbs on without a stop"), !F.HasHangTags() && FMath::IsNearlyEqual(F.FeetZ(), 300.0, 4.0));
			TestTrue(Key + TEXT("hangs again"), F.HangAtOrigin());
		}
		else
		{
			TestTrue(Key + TEXT("held since before the hang: hangs on"), F.HasHangTags() && F.Ability()->IsOnLedge());
		}
		F.Tick(0.1f);
		F.HoldKeys(0.f, Up, 0.04f);
		TestFalse(Key + TEXT("a new press leaves the hang at once"), F.Ability()->IsOnLedge());
		F.Tick(1.5f);
		TestFalse(Key + TEXT("tags off"), F.HasHangTags());
		TestEqual(Key + TEXT("ends on the top or on the floor"), F.FeetZ(), Up > 0.f ? 300.0 : 0.0, 4.0);

		F.StandAtOrigin();
		F.Tick(0.1f);
		TestTrue(Key + TEXT("grabs once more"), F.TryHang());
		F.Tick(0.1f);
		F.HoldKeys(0.f, Up, 0.04f);
		TestTrue(Key + TEXT("a new press during the grab waits"), F.HasHangTags());
		F.Tick(2.5f);
		TestTrue(Key + TEXT("and is done after it"), !F.HasHangTags() && FMath::IsNearlyEqual(F.FeetZ(), Up > 0.f ? 300.0 : 0.0, 4.0));
	}

	TestTrue(TEXT("hangs before a step"), F.HangAtOrigin());
	F.HoldKeys(1.f, 0.f, 0.2f);
	F.HoldKeys(0.f, 1.f, 0.04f);
	TestTrue(TEXT("up during a step waits for its end"), F.Ability()->IsOnLedge());
	F.Tick(2.f);
	TestTrue(TEXT("then climbs"), !F.HasHangTags() && FMath::IsNearlyEqual(F.FeetZ(), 300.0, 4.0) && F.Actor->GetActorLocation().Y > 30.0);

	TestTrue(TEXT("hangs before a diagonal"), F.HangAtOrigin());
	F.HoldKeys(1.f, 1.f, 1.f);
	TestTrue(TEXT("up and right together move along the ledge"), F.Ability()->IsOnLedge() && F.Actor->GetActorLocation().Y > 30.0);
	F.Ability()->LetGo();
	Wall->Destroy();

	for (const float Yaw : {45.f, -45.f})
	{
		const FString Turned = FString::Printf(TEXT("a wall turned by %.0f degrees: "), Yaw);
		const FRotator Facing(0.f, Yaw, 0.f);
		AActor* Slanted = F.AddBox(Facing.Vector() * (FARLedgeHangFixture::WallX + 150.f) + FVector(0.f, 0.f, 150.f), FVector(150.f, 300.f, 150.f));
		Slanted->SetActorRotation(Facing);
		F.Actor->SetActorLocationAndRotation(FVector(0.f, 0.f, 98.f), Facing, false, nullptr, ETeleportType::ResetPhysics);
		F.Tick(0.1f);
		TestTrue(Turned + TEXT("grabs"), F.TryHang());
		for (int32 Step = 0; Step < 125 && F.HasHangTags(); ++Step)
		{
			F.HoldKeys(0.f, 1.f, 0.02f);
		}
		TestTrue(Turned + TEXT("up held since before the hang climbs"), !F.HasHangTags() && FMath::IsNearlyEqual(F.FeetZ(), 300.0, 4.0));
		Slanted->Destroy();
	}

	// The same view with the wall on its right: up moves along it, right points into it.
	F.AddBox(FVector(0.f, FARLedgeHangFixture::WallX + 150.f, 150.f), FVector(300.f, 150.f, 150.f));
	F.Actor->SetActorLocationAndRotation(FVector(0.f, 0.f, 98.f), FRotator(0.f, 90.f, 0.f), false, nullptr, ETeleportType::ResetPhysics);
	F.Tick(0.5f);
	TestTrue(TEXT("grabs the wall on the right of the view"), F.TryHang());
	F.Tick(1.f);
	F.HoldKeys(0.f, 1.f, 1.f);
	TestTrue(TEXT("up moves along that ledge"), F.Ability()->IsOnLedge() && F.Actor->GetActorLocation().X > 30.0);
	F.FinishStep();
	F.HoldKeys(1.f, 0.f, 0.5f);
	TestTrue(TEXT("right, into the wall, does nothing"), F.Ability()->IsOnLedge());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangHoldTest, "ActionRoguelike.LedgeHang.Holds", AR_TEST_FLAGS)
bool FARLedgeHangHoldTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	F.AddWall(600.f);

	AActor* Plain = F.AddHold(0.f, 280.f, 60.f, false);
	TestFalse(TEXT("a strip without the tag"), F.Finds());
	Plain->Destroy();
	AActor* Narrow = F.AddHold(0.f, 280.f, 20.f);
	TestFalse(TEXT("too narrow for both hands"), F.Finds());
	Narrow->Destroy();
	for (const float Height : {200.f, 330.f})
	{
		AActor* Other = F.AddHold(0.f, Height);
		TestFalse(FString::Printf(TEXT("at %.0f cm"), Height), F.Finds());
		Other->Destroy();
	}

	F.AddHold(60.f, 280.f, 120.f);
	FARHangLedge Ledge;
	TestTrue(TEXT("280 cm strip"), ARParkourProbe::FindHangLedge(*F.Actor, 120.f, Ledge) && !Ledge.bStandable);
	TestTrue(TEXT("its edge"), Ledge.Edge.Equals(FVector(FARLedgeHangFixture::WallX - 8.0, 0.0, 280.0), 0.5));
	if (!TestTrue(TEXT("hangs"), F.HangAtOrigin())) { return false; }
	TestEqual(TEXT("hang height"), F.FeetZ(), 280.0 - ARLedgeHang::LedgeAboveFeet, 1.0);
	F.Ability()->Go(ARLedgeHang::EWay::Up);
	F.Tick(1.f);
	TestTrue(TEXT("no top and nothing above: hangs on"), F.Ability()->IsOnLedge());
	F.HoldShimmy(1, 5.f);
	F.FinishStep();
	TestEqual(TEXT("walks along it to its end, the last step a short one"), F.Actor->GetActorLocation().Y, 2.0 * ARLedgeHang::ShimmyStep + ARLedgeHang::ShortestStep, 1.0);
	F.Ability()->Go(ARLedgeHang::EWay::Down);
	F.Tick(1.5f);
	TestTrue(TEXT("nothing below: lets go"), !F.HasHangTags() && FMath::IsNearlyEqual(F.FeetZ(), 0.0, 4.0));
	TestFalse(TEXT("collides with everything again"), F.IgnoresAnything());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangLeapTest, "ActionRoguelike.LedgeHang.Leaps", AR_TEST_FLAGS)
bool FARLedgeHangLeapTest::RunTest(const FString& Parameters)
{
	using ARLedgeHang::EWay;
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	/** Where a leap from the hold at the origin ends, from where it began. */
	const auto Leaps = [&F, this](EWay Way)
	{
		TestTrue(TEXT("hangs before the leap"), F.HangAtOrigin());
		const FVector Before = F.Actor->GetActorLocation();
		F.Ability()->Go(Way);
		F.Tick(1.5f);
		return F.Ability()->IsOnLedge() ? F.Actor->GetActorLocation() - Before : FVector(ForceInit);
	};

	// Two walls to stand on with a gap between them.
	const auto AddPiece = [&F](float FromY, float ToY, float TopZ)
	{
		return F.AddBox(FVector(FARLedgeHangFixture::WallX + 150.f, (FromY + ToY) * 0.5f, TopZ * 0.5f), FVector(150.f, (ToY - FromY) * 0.5f, TopZ * 0.5f));
	};
	AActor* Near = AddPiece(-40.f, 40.f, 300.f);
	for (const float Side : {-1.f, 1.f})
	{
		const EWay Way = Side > 0.f ? EWay::Right : EWay::Left;
		const auto AddFar = [&](float FromY, float TopZ) { return AddPiece(FMath::Min(Side * FromY, Side * 400.f), FMath::Max(Side * FromY, Side * 400.f), TopZ); };
		AActor* Far = AddFar(110.f, 300.f);
		const FVector Way155 = Leaps(Way);
		TestTrue(FString::Printf(TEXT("side %.0f: over the gap, %s"), Side, *Way155.ToString()), Way155.Equals(FVector(0.0, Side * ARLedgeHang::LeapAside.Clip, 0.0), 1.0));
		Far->Destroy();
		Far = AddFar(150.f, 310.f);
		const FVector Way180 = Leaps(Way);
		TestTrue(FString::Printf(TEXT("side %.0f: a wider gap, 10 cm higher, %s"), Side, *Way180.ToString()), Way180.Equals(FVector(0.0, Side * 180.0, 10.0), 1.0));
		AActor* Pillar = F.AddBox(FVector(40.f, Side * 100.f, 200.f), FVector(20.f, 10.f, 200.f));
		TestTrue(TEXT("something in the gap: climbs instead"), F.HangAtOrigin());
		F.Ability()->Go(Way);
		F.Tick(1.5f);
		TestEqual(TEXT("stands on the near wall"), F.FeetZ(), 300.0, 4.0);
		Pillar->Destroy();
		Far->Destroy();
		Far = AddFar(170.f, 300.f);
		TestTrue(TEXT("too far to leap: climbs instead"), F.HangAtOrigin());
		F.Ability()->Go(Way);
		F.Tick(1.5f);
		TestEqual(TEXT("stands on the near wall"), F.FeetZ(), 300.0, 4.0);
		Far->Destroy();
	}

	// A wall across from this one.
	const auto AddBehind = [&F](double Distance, double TopZ)
	{
		return F.AddBox(FVector(FARLedgeHangFixture::WallX - Distance - 150.0, 0.0, TopZ * 0.5), FVector(150.0, 100.0, TopZ * 0.5));
	};
	for (const double Distance : {ARLedgeHang::LeapBack.Nearest, ARLedgeHang::LeapBack.Clip, ARLedgeHang::LeapBack.Farthest})
	{
		AActor* Behind = AddBehind(Distance, 310.0);
		const FVector WayBack = Leaps(EWay::Back);
		TestTrue(FString::Printf(TEXT("%.0f cm between the walls: hangs on the other one, %s"), Distance, *WayBack.ToString()),
			F.Actor->GetActorForwardVector().X < -0.99 && FMath::IsNearlyEqual(F.FeetZ(), 310.0 - ARLedgeHang::LedgeAboveFeet, 1.0)
				&& FMath::IsNearlyEqual(F.Actor->GetActorLocation().X, FARLedgeHangFixture::WallX - Distance + ARLedgeHang::WallDistance, 15.0));
		F.Ability()->Go(EWay::Back);
		F.Tick(1.5f);
		TestTrue(TEXT("and back on the first"), F.Ability()->IsOnLedge() && F.Actor->GetActorForwardVector().X > 0.99 && FMath::IsNearlyEqual(F.FeetZ(), 300.0 - ARLedgeHang::LedgeAboveFeet, 1.0));
		Behind->Destroy();
	}
	for (const double Distance : {ARLedgeHang::LeapBack.Nearest - 15.0, ARLedgeHang::LeapBack.Farthest + 15.0})
	{
		AActor* Behind = AddBehind(Distance, 300.0);
		TestTrue(TEXT("hangs in front of a wall too near or too far"), F.HangAtOrigin());
		F.Ability()->Go(EWay::Back);
		F.Tick(0.2f);
		TestFalse(FString::Printf(TEXT("%.0f cm between the walls and nothing below: lets go"), Distance), F.HasHangTags());
		F.Tick(1.5f);
		Behind->Destroy();
	}
	Near->Destroy();

	// 100 cm from the end of a ledge, with a gap of 100 cm after it.
	Near = AddPiece(-300.f, 100.f, 300.f);
	AActor* Far = AddPiece(200.f, 600.f, 300.f);
	TestTrue(TEXT("hangs away from the gap"), F.HangAtOrigin());
	F.Ability()->Go(EWay::Right);
	F.Tick(3.f);
	TestTrue(TEXT("steps to the end first, then leaps"), F.Ability()->IsOnLedge() && F.Actor->GetActorLocation().Y >= 225.0);
	TestTrue(TEXT("hangs away from the gap again"), F.HangAtOrigin());
	F.HoldShimmy(1, 5.f);
	F.FinishStep();
	TestTrue(TEXT("the key alone stops at the gap"), F.Ability()->IsOnLedge() && FMath::IsNearlyEqual(F.Actor->GetActorLocation().Y, 100.0 - ARLedgeHang::ToOutsideCorner, 2.0)
		&& F.Actor->GetActorForwardVector().X > 0.99);
	Far->Destroy();
	F.HoldShimmy(1, 1.5f);
	F.FinishStep();
	TestTrue(TEXT("and turns the corner without a wall across"), F.Actor->GetActorForwardVector().Y < -0.99);
	Near->Destroy();

	// Holds above each other on a tall wall, and its top above them.
	AActor* Wall = F.AddWall(470.f);
	F.AddHold(0.f, 300.f);
	AActor* Upper = F.AddHold(0.f, 380.f);
	FVector Way = Leaps(EWay::Up);
	TestTrue(FString::Printf(TEXT("to the hold above, %s"), *Way.ToString()), Way.Equals(FVector(0.0, 0.0, 80.0), 1.0));
	F.Ability()->Go(EWay::Up);
	F.Tick(1.5f);
	TestTrue(TEXT("from there to the top of the wall"), F.Ability()->IsOnLedge() && FMath::IsNearlyEqual(F.FeetZ(), 470.0 - ARLedgeHang::LedgeAboveFeet, 1.0));
	F.Ability()->Go(EWay::Up);
	F.Tick(1.5f);
	TestTrue(TEXT("and onto it"), !F.HasHangTags() && FMath::IsNearlyEqual(F.FeetZ(), 470.0, 4.0));
	Upper->Destroy();
	Upper = F.AddHold(0.f, 300.f + ARLedgeHang::LeapUp.Nearest + 2.0);
	TestTrue(TEXT("to the nearest hold above"), Leaps(EWay::Up).Equals(FVector(0.0, 0.0, ARLedgeHang::LeapUp.Nearest + 2.0), 1.0));
	F.Ability()->Go(EWay::Down);
	F.Tick(1.5f);
	TestTrue(TEXT("and back down instead of letting go"), F.Ability()->IsOnLedge() && FMath::IsNearlyEqual(F.FeetZ(), 300.0 - ARLedgeHang::LedgeAboveFeet, 1.0));
	Upper->Destroy();
	Upper = F.AddHold(0.f, 420.f);
	TestTrue(TEXT("120 cm up is too far: hangs on"), Leaps(EWay::Up).IsNearlyZero(1.0) && F.Ability()->IsOnLedge());
	Upper->Destroy();
	Wall->Destroy();

	F.AddWall(700.f);
	F.AddHold(0.f, 400.f);
	F.HangAtOrigin();
	F.Ability()->Go(EWay::Up);
	F.Tick(1.5f);
	TestTrue(TEXT("a hold 100 cm above"), FMath::IsNearlyEqual(F.FeetZ(), 400.0 - ARLedgeHang::LedgeAboveFeet, 1.0));
	F.Ability()->Go(EWay::Down);
	F.Tick(1.5f);
	TestTrue(TEXT("and back down to the first"), F.Ability()->IsOnLedge() && FMath::IsNearlyEqual(F.FeetZ(), 300.0 - ARLedgeHang::LedgeAboveFeet, 1.0));

	F.Ability()->Go(EWay::Up);
	F.Tick(0.1f);
	F.Ability()->LetGo();
	F.Ability()->Go(EWay::Down);
	TestFalse(TEXT("keys on the way do not cut the leap"), F.Ability()->IsOnLedge() || !F.HasHangTags());
	F.Tick(2.f);
	TestTrue(TEXT("down is done after it: hangs from the lower hold again"), F.Ability()->IsOnLedge() && FMath::IsNearlyEqual(F.FeetZ(), 300.0 - ARLedgeHang::LedgeAboveFeet, 1.0));
	F.Ability()->Go(EWay::Up);
	F.Tick(1.5f);
	F.Ability()->Go(EWay::Down);
	F.Tick(0.1f);
	F.Ability()->LetGo();
	TestTrue(TEXT("letting go waits for the leap as well"), F.HasHangTags());
	F.Tick(2.f);
	TestTrue(TEXT("then drops to the floor"), !F.HasHangTags() && FMath::IsNearlyEqual(F.FeetZ(), 0.0, 4.0));
	TestTrue(TEXT("hangs from the lower hold once more"), F.HangAtOrigin());
	F.Ability()->Go(EWay::Up);
	F.Tick(0.1f);
	F.Actor->Stagger(FVector::ZeroVector, 0.5f);
	F.Tick(0.2f);
	TestFalse(TEXT("hit on the way: over"), F.HasHangTags() || F.IgnoresAnything());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangLeapOnTest, "ActionRoguelike.LedgeHang.HeldKeyLeapsOn", AR_TEST_FLAGS)
bool FARLedgeHangLeapOnTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
	F.AddWall(570.f);
	for (const float TopZ : {300.f, 390.f, 480.f})
	{
		F.AddHold(0.f, TopZ);
	}
	const auto HoldUp = [&F](float Seconds)
	{
		for (float Time = 0.f; Time < Seconds && F.HasHangTags(); Time += 0.02f)
		{
			F.HoldKeys(0.f, 1.f, 0.02f);
		}
		F.Tick(1.5f);
	};
	const auto HangsFrom = [&F](double TopZ) { return F.Ability()->IsOnLedge() && FMath::IsNearlyEqual(F.FeetZ(), TopZ - ARLedgeHang::LedgeAboveFeet, 1.0); };
	if (!TestTrue(TEXT("hangs"), F.HangAtOrigin())) { return false; }
	HoldUp(5.f);
	TestTrue(TEXT("without the cut: one leap a press"), HangsFrom(390.0));

	CastFieldChecked<FFloatProperty>(UARGA_LedgeHang::StaticClass()->FindPropertyByName(TEXT("UpLeapCuts")))->SetPropertyValue_InContainer(F.Ability(), 0.9f);
	F.Ability()->LetGo();
	F.Tick(1.5f);
	TestTrue(TEXT("hangs again"), F.HangAtOrigin());
	HoldUp(0.1f);
	TestTrue(TEXT("a tap: one ledge"), HangsFrom(390.0));
	HoldUp(6.f);
	TestTrue(TEXT("held: over the rest and onto the wall"), !F.HasHangTags() && FMath::IsNearlyEqual(F.FeetZ(), 570.0, 4.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangReadyTest, "ActionRoguelike.LedgeHang.ReadyToLeap", AR_TEST_FLAGS)
bool FARLedgeHangReadyTest::RunTest(const FString& Parameters)
{
	using ARLedgeHang::EWay;
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	const auto AddPiece = [&F](float FromY, float ToY) { return F.AddBox(FVector(FARLedgeHangFixture::WallX + 150.f, (FromY + ToY) * 0.5f, 150.f), FVector(150.f, (ToY - FromY) * 0.5f, 150.f)); };
	AddPiece(-40.f, 40.f);
	AActor* Left = AddPiece(-400.f, -110.f);
	AddPiece(110.f, 400.f);
	if (!TestTrue(TEXT("hangs between two gaps"), F.HangAtOrigin())) { return false; }
	const FVector Start = F.Actor->GetActorLocation();
	const auto IsAtStart = [&F, Start] { return F.Ability()->IsOnLedge() && F.Actor->GetActorLocation().Equals(Start, 1.0); };

	F.HoldShimmy(1, 1.f);
	TestFalse(TEXT("no clip for it: just hangs there"), F.Ability()->IsReadyToLeap());
	F.Tick(0.1f);
	const FObjectProperty* Clips = FindFProperty<FObjectProperty>(UARGA_LedgeHang::StaticClass(), TEXT("ReadyAnim"));
	for (int32 Index = 0; Index < 2; ++Index)
	{
		Clips->SetObjectPropertyValue_InContainer(F.Ability(), NewObject<UAnimSequence>(), Index);
	}

	F.HoldShimmy(1, 0.1f);
	TestFalse(TEXT("a tap: not yet"), F.Ability()->IsReadyToLeap());
	F.HoldShimmy(1, 0.2f);
	TestTrue(TEXT("held: ready, where it hung"), F.Ability()->IsReadyToLeap() && IsAtStart());
	F.Tick(0.1f);
	TestTrue(TEXT("key up: hangs again"), !F.Ability()->IsReadyToLeap() && IsAtStart());
	F.HoldShimmy(1, 0.3f);
	F.HoldShimmy(-1, 0.1f);
	TestFalse(TEXT("the other key: not for that side yet"), F.Ability()->IsReadyToLeap());
	F.HoldShimmy(-1, 0.2f);
	TestTrue(TEXT("then ready for the other side"), F.Ability()->IsReadyToLeap() && IsAtStart());
	F.Ability()->Go(EWay::Right);
	F.Tick(1.5f);
	TestTrue(TEXT("leaps out of it, also to the other side"), F.Ability()->IsOnLedge() && FMath::IsNearlyEqual(F.Actor->GetActorLocation().Y, Start.Y + ARLedgeHang::LeapAside.Clip, 1.0));

	Left->Destroy();
	TestTrue(TEXT("hangs there again"), F.HangAtOrigin());
	F.HoldShimmy(-1, 0.5f);
	TestFalse(TEXT("nothing to leap to: not ready"), F.Ability()->IsReadyToLeap());
	TestTrue(TEXT("and once more"), F.HangAtOrigin());
	F.HoldShimmy(1, 0.3f);
	TestTrue(TEXT("ready"), F.Ability()->IsReadyToLeap());
	F.Ability()->LetGo();
	F.Tick(0.1f);
	TestFalse(TEXT("lets go out of it"), F.HasHangTags() || F.Ability()->IsReadyToLeap());
	TestTrue(TEXT("and a last time"), F.HangAtOrigin());
	F.HoldShimmy(1, 0.3f);
	F.Ability()->Go(EWay::Up);
	F.Tick(1.5f);
	TestTrue(TEXT("climbs out of it"), !F.HasHangTags() && FMath::IsNearlyEqual(F.FeetZ(), 300.0, 4.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangLeapKeysTest, "ActionRoguelike.LedgeHang.LeapKeys", AR_TEST_FLAGS)
bool FARLedgeHangLeapKeysTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
	AARPlayerCharacter* Player = CastChecked<AARPlayerCharacter>(F.Actor);
	F.AddWall(700.f);
	// No room for a step on the first one.
	F.AddHold(0.f, 300.f, 45.f);
	F.AddHold(155.f, 300.f, 40.f);
	F.AddHold(0.f, 400.f, 60.f);
	const auto At = [&F](double Y, double LedgeZ)
	{
		return F.Ability()->IsOnLedge() && FMath::IsNearlyEqual(F.Actor->GetActorLocation().Y, Y, 2.0) && FMath::IsNearlyEqual(F.FeetZ(), LedgeZ - ARLedgeHang::LedgeAboveFeet, 1.0);
	};
	if (!TestTrue(TEXT("grabs"), F.TryHang())) { return false; }
	F.HoldKeys(0.f, 1.f, 2.f);
	TestTrue(TEXT("up held since before the hang, no top to climb onto: hangs, a leap takes a press"), At(0.0, 300.0));

	F.HoldKeys(1.f, 0.f, 0.04f);
	Player->ARJump();
	F.HoldKeys(1.f, 0.f, 0.3f);
	F.Tick(1.5f);
	TestTrue(TEXT("right and jump: to the hold on the right"), At(155.0, 300.0));
	F.HoldKeys(-1.f, 0.f, 0.04f);
	Player->ARJump();
	F.Tick(1.5f);
	TestTrue(TEXT("left and jump: back"), At(0.0, 300.0));
	F.Tick(0.2f);
	Player->ARJump();
	F.Tick(1.5f);
	TestTrue(TEXT("jump alone: to the hold above"), At(0.0, 400.0));
	F.HoldKeys(0.f, -1.f, 1.5f);
	TestTrue(TEXT("down held: to the hold below, once a press"), At(0.0, 300.0));
	F.Tick(0.1f);
	F.HoldKeys(0.f, 1.f, 1.f);
	TestTrue(TEXT("up: to the hold above, once a press"), At(0.0, 400.0));
	F.HoldKeys(0.f, -1.f, 0.04f);
	Player->ARJump();
	F.Tick(1.5f);
	TestTrue(TEXT("down and jump: at once to the hold below"), At(0.0, 300.0));
	F.AddBox(FVector(FARLedgeHangFixture::WallX - ARLedgeHang::LeapBack.Clip - 150.0, 0.0, 150.0), FVector(150.0, 100.0, 150.0));
	F.HoldKeys(0.f, -1.f, 0.1f);
	Player->ARJump();
	F.Tick(1.5f);
	TestTrue(TEXT("a wall behind: down and jump leaps there, also with the jump 0.1 s later"), F.Ability()->IsOnLedge() && F.Actor->GetActorForwardVector().X < -0.99);
	// The view still looks along +X, away from this wall.
	Player->ARJump();
	F.Tick(1.5f);
	TestTrue(TEXT("jump alone with the view on the wall behind: leaps there"), At(0.0, 300.0) && F.Actor->GetActorForwardVector().X > 0.99);
	F.HoldKeys(0.f, -1.f, 0.04f);
	TestTrue(TEXT("a wall behind: down waits for a jump"), F.Ability()->IsOnLedge());
	F.Tick(0.2f);
	TestFalse(TEXT("then lets go, with nothing below"), F.HasHangTags());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangLeapBackViewTest, "ActionRoguelike.LedgeHang.LeapBackView", AR_TEST_FLAGS)
bool FARLedgeHangLeapBackViewTest::RunTest(const FString& Parameters)
{
	using namespace ARLedgeHang;
	TestEqual(TEXT("level view: rises all the way"), LeapBackViewRise(102.0, LeapBack.Clip, -10.0), LeapBackViewLift);
	TestEqual(TEXT("from below: no more than that"), LeapBackViewRise(102.0, LeapBack.Clip, 60.0), LeapBackViewLift);
	TestEqual(TEXT("from above: only up to the top of the wall"), LeapBackViewRise(102.0, LeapBack.Clip, -20.0), 32.1, 0.1);
	TestTrue(TEXT("less in front of a lower wall"), LeapBackViewRise(102.0 - MaxLeapRise, LeapBack.Clip, -20.0) < 32.0);
	TestEqual(TEXT("more where the walls are close"), LeapBackViewRise(102.0, LeapBack.Nearest, -20.0), LeapBackViewLift);
	TestEqual(TEXT("steep: the camera is over the wall anyway"), LeapBackViewRise(102.0, LeapBack.Clip, -35.0), 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangCatchCarryTest, "ActionRoguelike.LedgeHang.CatchCarry", AR_TEST_FLAGS)
bool FARLedgeHangCatchCarryTest::RunTest(const FString& Parameters)
{
	// 420 cm/s up under 980 cm/s2: 90 cm high, back on the floor after 0.857 s.
	const auto Carry = [](double LedgeHeight, double Speed) { return ARLedgeHang::CatchCarry(LedgeHeight, Speed, 420.0, 980.0); };
	TestEqual(TEXT("within reach from the floor: the whole jump counts"), Carry(300.0, 500.0), 403.6, 1.0);
	TestEqual(TEXT("80 cm above that reach: only until the feet are 80 cm high again"), Carry(400.0, 500.0), 260.7, 1.0);
	TestEqual(TEXT("standing still: no way at all"), Carry(300.0, 0.0), 0.0, 0.001);
	TestTrue(TEXT("higher than the jump lifts the hands"), Carry(411.0, 500.0) < 0.0);

	const auto Early = [](double LedgeHeight) { return ARLedgeHang::CatchCarry(LedgeHeight, 500.0, 420.0, 980.0, 100.0); };
	TestEqual(TEXT("before it falls faster than 100 cm/s"), Early(300.0), 240.3, 1.0);
	TestEqual(TEXT("a ledge that the fall leaves sooner sets the end itself"), Early(410.0), Carry(410.0, 500.0), 0.001);

	TestTrue(TEXT("a run takes a 3 m wall in steps"), ARLedgeHang::IsWallRunHeight(300.0, 500.0));
	TestFalse(TEXT("a walk does not"), ARLedgeHang::IsWallRunHeight(300.0, 200.0));
	TestFalse(TEXT("nor a run a higher one"), ARLedgeHang::IsWallRunHeight(400.0, 500.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangCatchWayTest, "ActionRoguelike.LedgeHang.CatchWay", AR_TEST_FLAGS)
bool FARLedgeHangCatchWayTest::RunTest(const FString& Parameters)
{
	const FVector Way(80.0, 0.0, 20.0);
	const FVector End(0.0, 0.0, 100.0);
	for (const FVector& Velocity : {FVector(200.0, 0.0, -350.0), FVector(515.0, 0.0, 60.0), FVector(720.0, 0.0, 300.0)})
	{
		const double Seconds = ARCatch::Seconds(Way, Velocity);
		const FVector Carried = ARCatch::Carried(Way, Velocity, Seconds);
		const auto At = [&](double Share) { return ARCatch::Position(FVector::ZeroVector, Carried, Way, End, Seconds, Share); };
		constexpr double Frame = 1.0 / 60.0;
		const double Step = Frame / Seconds;
		const FString What = Velocity.ToCompactString();
		TestTrue(What + TEXT(": in time"), Seconds > 0.1 && Seconds <= ARCatch::MaxSeconds);
		TestTrue(What + TEXT(": ends at the ledge"), At(1.0).Equals(Way, 0.01));
		TestTrue(What + TEXT(": the first frame goes on as the body flew"), ((At(Step) - At(0.0)) / Frame).Equals(Velocity, 160.0));
		TestTrue(What + TEXT(": the last frame as the clip goes on"), ((At(1.0) - At(1.0 - Step)) / Frame).Equals(End, 160.0));
		double Fastest = 0.0;
		for (double Share = 0.0; Share <= 1.0; Share += 0.05)
		{
			TestTrue(What + TEXT(": never past the wall"), At(Share).X <= Way.X + 1.0);
			Fastest = FMath::Max(Fastest, (At(FMath::Min(Share + 0.05, 1.0)).X - At(Share).X) / (0.05 * Seconds));
		}
		TestTrue(What + TEXT(": not dragged to the wall"), Fastest <= FMath::Max(Velocity.X * 1.25, 450.0));
	}
	const FVector Short(5.0, 0.0, 30.0);
	const FVector Falling(0.0, 0.0, -260.0);
	const double Turned = ARCatch::Seconds(Short, Falling);
	const auto Height = [&](double Seconds) { return ARCatch::Position(FVector::ZeroVector, Falling, Short, FVector::ZeroVector, Turned, Seconds / Turned).Z; };
	constexpr double Moment = 0.001;
	TestEqual(TEXT("a fall is turned round no harder than MaxLift"), (Height(2.0 * Moment) - 2.0 * Height(Moment)) / FMath::Square(Moment), ARCatch::MaxLift, 200.0);
	TestTrue(TEXT("a fall that ends at the ledge anyway takes no longer"), ARCatch::Seconds(FVector(10.0, 0.0, -40.0), FVector(200.0, 0.0, -400.0)) < 0.2);
	const FVector TooFast = ARCatch::Carried(FVector(20.0, 0.0, 0.0), FVector(700.0, 0.0, -200.0), 0.35);
	TestEqual(TEXT("right in front of the wall: only what it can brake"), TooFast.X, 142.9, 0.1);
	TestEqual(TEXT("falling is kept"), TooFast.Z, -200.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangKickWayTest, "ActionRoguelike.LedgeHang.KickWay", AR_TEST_FLAGS)
bool FARLedgeHangKickWayTest::RunTest(const FString& Parameters)
{
	constexpr double Gravity = 980.0;
	constexpr double Frame = 1.0 / 60.0;
	const FVector Inward = FVector::ForwardVector;
	// The wall is at X 0, its ledge 350 cm up.
	const FVector To = ARLedgeHang::TouchFeet(FVector(0.0, 0.0, 350.0), Inward);
	const auto Plan = [&](double Distance, double FeetZ, const FVector& Velocity) { return ARWallKick::Plan(FVector(-Distance, 0.0, FeetZ), Velocity, Gravity, To, Inward, 20.0, 30.0); };
	const auto KicksAt = [&](double FeetZ, const FVector& Velocity)
	{
		for (double Distance = 300.0; Distance > 0.0; Distance -= 5.0)
		{
			if (const TOptional<ARWallKick::FPath> Path = Plan(Distance, FeetZ, Velocity)) { return Path; }
		}
		return TOptional<ARWallKick::FPath>();
	};

	for (const FVector& Velocity : {FVector(515.0, 0.0, 77.0), FVector(720.0, 0.0, 290.0), FVector(480.0, 170.0, 0.0)})
	{
		const FString What = Velocity.ToCompactString();
		const TOptional<ARWallKick::FPath> Path = KicksAt(85.0, Velocity);
		if (!TestTrue(What + TEXT(": kicks"), Path.IsSet())) { continue; }
		const auto At = [&Path](double Time) { return ARWallKick::Position(*Path, Time); };
		TestTrue(What + TEXT(": starts where the body is"), At(0.0).Equals(Path->From, 0.01));
		TestTrue(What + TEXT(": a hand has the edge at the end"), At(Path->Seconds).Equals(To, 0.1));
		TestTrue(What + TEXT(": the first frame goes on as the body flew"), ((At(Frame) - At(0.0)) / Frame).Equals(Velocity, 60.0));
		TestTrue(What + TEXT(": the last frame as the clip goes on"), ((At(Path->Seconds) - At(Path->Seconds - Frame)) / Frame).Equals(FVector::UpVector * ARWallKick::SpeedAtTouch, 60.0));
		TestTrue(What + TEXT(": the foot has time to get to the wall"), Path->Contact >= ARWallKick::MinLeadSeconds - 0.001);
		TestTrue(What + TEXT(": nothing lifts the body before the foot is on the wall"), At(Path->Contact).Z <= Path->From.Z + Velocity.Z * Path->Contact);
		for (double Time = Frame; Time < Path->Seconds - Frame; Time += Frame)
		{
			// A jump from one frame to the next would show in the change of speed: a hard push is 60 m/s2.
			const FVector Change = (At(Time + Frame) - 2.0 * At(Time) + At(Time - Frame)) / FMath::Square(Frame);
			TestTrue(What + TEXT(": moves on evenly"), FMath::Abs(Change.Z) < 6000.0 && At(Time).X <= To.X + 0.1);
		}
	}
	TestFalse(TEXT("a walk is too slow"), KicksAt(85.0, FVector(200.0, 0.0, 0.0)).IsSet());
	TestFalse(TEXT("runs past the wall"), KicksAt(85.0, FVector(200.0, 500.0, 0.0)).IsSet());
	TestFalse(TEXT("falls too fast to be turned round"), KicksAt(20.0, FVector(515.0, 0.0, -300.0)).IsSet());
	TestFalse(TEXT("high enough without a kick"), KicksAt(140.0, FVector(515.0, 0.0, 100.0)).IsSet());
	TestFalse(TEXT("still too far"), Plan(300.0, 85.0, FVector(515.0, 0.0, 77.0)).IsSet());
	TestFalse(TEXT("no room to brake"), Plan(30.0, 85.0, FVector(515.0, 0.0, 77.0)).IsSet());
	TestEqual(TEXT("the foot steps where the clip has it"), ARWallKick::StepHeight(350.0, 90.0), 48.0);
	TestEqual(TEXT("a low body no higher than its leg gets"), ARWallKick::StepHeight(350.0, 20.0), ARWallKick::HighestStep);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangKickTest, "ActionRoguelike.LedgeHang.Kick", AR_TEST_FLAGS)
bool FARLedgeHangKickTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this)) { return false; }
	const auto JumpAt = [&F](double Speed, double Distance = 150.0)
	{
		const double Height = 85.0 + F.Actor->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		F.Actor->SetActorLocationAndRotation(FVector(FARLedgeHangFixture::WallX - Distance, 0.0, Height), FRotator::ZeroRotator, false, nullptr, ETeleportType::ResetPhysics);
		F.Actor->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		F.Actor->GetCharacterMovement()->Velocity = FVector(Speed, 0.0, 80.0);
	};
	const auto Finds = [&F, &JumpAt](double Speed)
	{
		JumpAt(Speed);
		FARHangLedge Ledge;
		return ARParkourProbe::FindWallKickLedge(*F.Actor, 0.0, Ledge);
	};
	for (const float Height : {300.f, 315.f, 325.f, 350.f, 365.f, 380.f})
	{
		AActor* Other = F.AddWall(Height);
		TestEqual(FString::Printf(TEXT("%.0f cm wall"), Height), Finds(515.0), Height > 320.f && Height <= 365.f);
		Other->Destroy();
	}
	AActor* Raised = F.AddWall(350.f, 170.f);
	TestFalse(TEXT("no wall where the foot steps"), Finds(515.0));
	Raised->Destroy();

	F.AddWall(350.f);
	TestFalse(TEXT("walks"), Finds(200.0));
	F.Actor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	FARHangLedge Ledge;
	TestFalse(TEXT("on the floor"), ARParkourProbe::FindWallKickLedge(*F.Actor, 0.0, Ledge));

	IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("ar.Parkour.WallKick"));
	if (!TestNotNull(TEXT("the switch"), Switch) || !TestNotNull(TEXT("ledge hang ability instance"), F.Ability())) { return false; }
	TestTrue(TEXT("the wall kick is enabled by default"), Switch->GetDefaultValue().ToBool());
	const bool bWas = Switch->GetBool();
	ON_SCOPE_EXIT { Switch->Set(bWas); };
	// Without a skeleton the hips are read where the mesh is.
	F.Actor->GetMesh()->SetRelativeLocation(FVector::ZeroVector);
	JumpAt(515.0);
	Switch->Set(false);
	TestFalse(TEXT("switched off: no kick"), F.Ability()->KickWall(0.0));
	JumpAt(515.0, 100.0);
	TestTrue(TEXT("the ledge is within reach of the raised feet"), F.Finds());
	TestFalse(TEXT("disabling the kick cannot restore a plain grab"), F.Ability()->CanCatchInJump(0.0) || F.Ability()->IsInReachFrom(0.0));
	JumpAt(515.0);
	Switch->Set(true);
	const FObjectProperty* Clips = FindFProperty<FObjectProperty>(UARGA_LedgeHang::StaticClass(), TEXT("KickAnim"));
	if (!TestNotNull(TEXT("the clips to kick with"), Clips)) { return false; }
	const auto SetClips = [&F, Clips](UObject* Clip)
	{
		Clips->SetObjectPropertyValue_InContainer(F.Ability(), Clip, 0);
		Clips->SetObjectPropertyValue_InContainer(F.Ability(), Clip, 1);
	};
	SetClips(nullptr);
	TestFalse(TEXT("an ability without clips for it does not kick"), F.Ability()->KickWall(0.0));
	SetClips(NewObject<UAnimSequence>());
	TestTrue(TEXT("switched on: kicks"), F.Ability()->KickWall(0.0) && F.HasHangTags());
	TestFalse(TEXT("only once"), F.Ability()->KickWall(0.0));
	F.Tick(1.f);
	TestEqual(TEXT("ends in the hang"), F.FeetZ(), 350.0 - ARLedgeHang::LedgeAboveFeet, 1.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangKickTakeOffTest, "ActionRoguelike.LedgeHang.KickAtTakeOff", AR_TEST_FLAGS)
bool FARLedgeHangKickTakeOffTest::RunTest(const FString& Parameters)
{
	FARLedgeHangFixture F;
	if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
	F.AddWall(350.f);
	UCharacterMovementComponent* Movement = F.Actor->GetCharacterMovement();
	FindFProperty<FBoolProperty>(Movement->GetClass(), TEXT("bGaspLocomotion"))->SetPropertyValue_InContainer(Movement, true);
	F.Actor->GetMesh()->SetRelativeLocation(FVector::ZeroVector);
	const FObjectProperty* Clips = FindFProperty<FObjectProperty>(UARGA_LedgeHang::StaticClass(), TEXT("KickAnim"));
	if (!TestNotNull(TEXT("the clips to kick with"), Clips) || !TestNotNull(TEXT("ledge hang ability instance"), F.Ability())) { return false; }
	for (int32 Side = 0; Side < 2; ++Side)
	{
		Clips->SetObjectPropertyValue_InContainer(F.Ability(), NewObject<UAnimSequence>(), Side);
	}
	const auto TakeOffAt = [&F, Movement](double Speed)
	{
		F.Actor->SetActorLocationAndRotation(FVector(FARLedgeHangFixture::WallX - 120.0, 0.0, 98.0), FRotator::ZeroRotator, false, nullptr, ETeleportType::ResetPhysics);
		Movement->SetMovementMode(MOVE_Falling);
		Movement->Velocity = FVector(Speed, 0.0, 420.0);
		F.Actor->OnJumped();
	};

	TakeOffAt(200.0);
	Movement->Velocity.X = 515.0;
	F.Tick(0.06f);
	TestFalse(TEXT("a walking jump sped up in the air does not kick"), F.HasHangTags());

	TakeOffAt(515.0);
	TestTrue(TEXT("a run kicks from the take-off on, not a frame later"), F.HasHangTags());
	F.Tick(1.f);
	TestEqual(TEXT("and hangs from the ledge"), F.FeetZ(), 350.0 - ARLedgeHang::LedgeAboveFeet, 1.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangRunUpTest, "ActionRoguelike.LedgeHang.RunUpToObstacle", AR_TEST_FLAGS)
bool FARLedgeHangRunUpTest::RunTest(const FString& Parameters)
{
	// GASP's moves need an anim instance, so none starts here: the press ends in a jump, at once or after the run-up.
	struct FCase { const TCHAR* Name; float WallX; float Height; float Forward; bool bWaits; bool bHangs; bool bGap = false; };
	const FCase Cases[] = {
		{TEXT("a low wall a few steps ahead: runs up to it"), 230.f, 120.f, 1.f, true, false},
		{TEXT("no key held: jumps at once"), 190.f, 120.f, 0.f, false, false},
		{TEXT("backwards: jumps at once"), 190.f, 120.f, -1.f, false, false},
		{TEXT("a low wall far away: jumps at once"), 600.f, 120.f, 1.f, false, false},
		{TEXT("a kerb: jumps at once"), 190.f, 30.f, 1.f, false, false},
		{TEXT("a ledge to hang from: runs up to it and grabs it"), 190.f, 300.f, 1.f, true, true},
		{TEXT("the same with a gap before it: jumps at once"), 230.f, 120.f, 1.f, false, false, true},
		{TEXT("standing at a 350 cm wall: jumps without a grab"), 70.f, 350.f, 0.f, false, false},
		{TEXT("below running speed at a 350 cm wall: jumps at once"), 190.f, 350.f, 1.f, false, false},
		{TEXT("a wall too high even for that: jumps at once"), 190.f, 390.f, 1.f, false, false},
	};
	IConsoleVariable* MoveNeeds = IConsoleManager::Get().FindConsoleVariable(TEXT("ar.Parkour.MoveNeeds"));
	if (!TestNotNull(TEXT("the switch"), MoveNeeds)) { return false; }
	const bool bWasOn = MoveNeeds->GetBool();
	ON_SCOPE_EXIT { MoveNeeds->Set(bWasOn); };
	for (int32 Run = 0; Run < 2 * UE_ARRAY_COUNT(Cases); ++Run)
	{
		const FCase& Case = Cases[Run / 2];
		MoveNeeds->Set(Run % 2 == 1);
		// Switched on, the body reaches up at a wall too high to hold (WallRunMiss).
		if (MoveNeeds->GetBool() && Case.Height > ARMoveNeeds::Hang.MaxHeight)
		{
			continue;
		}
		FARLedgeHangFixture F;
		if (!F.Init(*this, AARPlayerCharacter::StaticClass())) { return false; }
		UCharacterMovementComponent* Movement = F.Actor->GetCharacterMovement();
		FindFProperty<FBoolProperty>(Movement->GetClass(), TEXT("bGaspLocomotion"))->SetPropertyValue_InContainer(Movement, true);
		const float FloorZ = Case.bGap ? 400.f : 0.f;
		if (Case.bGap)
		{
			F.AddBox(FVector(-140.f, 0.f, FloorZ * 0.5f), FVector(160.f, 300.f, FloorZ * 0.5f));
			F.Actor->SetActorLocation(FVector(0.f, 0.f, FloorZ + 98.f), false, nullptr, ETeleportType::ResetPhysics);
		}
		const float WallTop = FloorZ + Case.Height;
		F.AddBox(FVector(Case.WallX + 150.f, 0.f, WallTop * 0.5f), FVector(150.f, 300.f, WallTop * 0.5f));
		F.Tick(0.2f);
		TestTrue(FString(Case.Name) + TEXT(" (stands before it)"), Movement->IsMovingOnGround());
		F.HoldKeys(0.f, Case.Forward, 0.04f);
		CastChecked<AARPlayerCharacter>(F.Actor)->ARJump();
		F.HoldKeys(0.f, Case.Forward, 0.04f);
		TestEqual(Case.Name, Movement->IsMovingOnGround(), Case.bWaits);
		bool bJumped = false;
		bool bHung = false;
		for (int32 Step = 0; Step < 40; ++Step)
		{
			F.HoldKeys(0.f, Case.Forward, 0.02f);
			bJumped |= F.Mode() == MOVE_Falling;
			bHung |= F.HasHangTags();
		}
		TestEqual(FString(Case.Name) + TEXT(" (grabs the ledge)"), bHung, Case.bHangs);
		if (!Case.bHangs)
		{
			TestTrue(FString(Case.Name) + TEXT(" (the press is not lost)"), bJumped);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARLedgeHangUnfoldTest, "ActionRoguelike.LedgeHang.Unfold", AR_TEST_FLAGS)
bool FARLedgeHangUnfoldTest::RunTest(const FString& Parameters)
{
	// As measured: the clip's blend lifts the pelvis from 66 to 98 cm over the feet in the first 9 of 21 frames.
	constexpr double From = 66.0;
	constexpr double To = 98.0;
	constexpr double Speed = 40.0;
	constexpr int32 Frames = 21;
	const auto Raw = [](int32 Frame) { return FMath::Lerp(From, To, FMath::SmoothStep(0.0, 9.0, double(Frame))); };
	const auto Shift = [&](int32 Frame) { return ARCatch::UnfoldShift(Raw(Frame), From, Speed, To, Frames / 60.0, double(Frame) / Frames); };
	double FastestRaw = 0.0;
	double Fastest = 0.0;
	for (int32 Frame = 1; Frame <= Frames; ++Frame)
	{
		FastestRaw = FMath::Max(FastestRaw, (Raw(Frame) - Raw(Frame - 1)) * 60.0);
		Fastest = FMath::Max(Fastest, (Raw(Frame) + Shift(Frame) - Raw(Frame - 1) - Shift(Frame - 1)) * 60.0);
	}
	TestTrue(TEXT("the pelvis starts where it was"), FMath::Abs(Shift(0)) < 0.01);
	TestTrue(TEXT("and ends with the clip"), FMath::Abs(Shift(Frames)) < 0.01);
	TestTrue(TEXT("it rises at half the speed"), Fastest < 0.5 * FastestRaw);
	TestTrue(TEXT("a clip that ends elsewhere still takes over without a jump"), FMath::Abs(ARCatch::UnfoldShift(90.0, From, Speed, To, 0.35, 1.0)) < 0.01);

	TestEqual(TEXT("all of it at the top of the jump"), ARCatch::UnfoldWeight(0.0), 1.0);
	TestEqual(TEXT("none in a fast fall"), ARCatch::UnfoldWeight(-300.0), 0.0);
	return true;
}

#endif
