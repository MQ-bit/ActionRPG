// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AbilitySystemComponent.h"
#include "AIController.h"
#include "AI/ARAIAssetLibrary.h"
#include "AI/AREnemyAIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "Animation/AnimMontage.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ARThrow.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Character/AREnemyCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameplayEffect.h"
#include "GAS/ARAttributeSet.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARGE_Energy.h"
#include "Kismet/GameplayStatics.h"
#include "Throw/ARThrowable.h"
#include "Throw/ARThrowComponent.h"
#include "Throw/ARThrowPropData.h"
#include "Throw/ARThrowStyle.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	template <typename T>
	T* SpawnThrowTestActor(UWorld* World, const FVector& Location)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return World->SpawnActor<T>(Location, FRotator::ZeroRotator, Params);
	}

	/** A cube of the engine's 100 cm mesh, scaled; it blocks Visibility and WorldDynamic. */
	void SpawnBlock(UWorld* World, const FVector& Location, const FVector& Scale)
	{
		AStaticMeshActor* Block = SpawnThrowTestActor<AStaticMeshActor>(World, Location);
		// A spawned static mesh actor is Static: it refuses a mesh set after registration.
		Block->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Block->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Block->SetActorScale3D(Scale);
	}

	/** A 2000 x 2000 cm floor whose top is at Z = 0. */
	void SpawnFloor(UWorld* World)
	{
		SpawnBlock(World, FVector(0.f, 0.f, -50.f), FVector(20.f, 20.f, 1.f));
	}

	float Energy(const UAbilitySystemComponent* ASC)
	{
		return ASC->GetNumericAttribute(UARAttributeSet::GetEnergyAttribute());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowPullTest, "ActionRoguelike.Throw.PullsNearestInSight", AR_TEST_FLAGS)
bool FARThrowPullTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnFloor(World);
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	UARThrowComponent* Hand = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	if (!TestNotNull(TEXT("throw component"), Hand))
	{
		return false;
	}

	AARThrowable* Far = SpawnThrowTestActor<AARThrowable>(World, FVector(0.f, 5000.f, 15.f));
	TestFalse(TEXT("out of reach: nothing pulled"), Hand->GrabTarget());
	TestTrue(TEXT("the far prop stays"), Far->IsResting());

	const FVector NearSpot(300.f, 0.f, 15.f);
	AARThrowable* Near = SpawnThrowTestActor<AARThrowable>(World, NearSpot);
	AARThrowable* Side = SpawnThrowTestActor<AARThrowable>(World, FVector(0.f, 800.f, 15.f));
	TestTrue(TEXT("pulls one"), Hand->GrabTarget());
	TestTrue(TEXT("the near one in front, not the far one at the side"), Hand->GetHeld() == Near);
	TestFalse(TEXT("a held prop is not resting"), Near->IsResting());

	for (int32 Tick = 0; Tick < 20; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	TestTrue(FString::Printf(TEXT("it reaches the hand (%.1f cm away)"), FVector::Dist(Near->GetActorLocation(), Hand->GetReleaseLocation())),
		FVector::Dist(Near->GetActorLocation(), Hand->GetReleaseLocation()) <= 5.0);

	// A throw's wind-up draws the prop back towards the body, then has it at the release point when the release comes.
	Hand->BeginWindup(0.2f);
	WorldWrapper.TickTestWorld(0.05f);
	WorldWrapper.TickTestWorld(0.05f);
	const double BackCm = FVector::DotProduct(Hand->GetReleaseLocation() - Near->GetActorLocation(), Player->GetActorForwardVector());
	TestTrue(FString::Printf(TEXT("wind-up: drawn back (%.1f cm)"), BackCm), BackCm > 10.0);
	WorldWrapper.TickTestWorld(0.05f);
	WorldWrapper.TickTestWorld(0.05f);
	TestTrue(FString::Printf(TEXT("wind-up: at the release point by the release (%.1f cm off)"), FVector::Dist(Near->GetActorLocation(), Hand->GetReleaseLocation())),
		FVector::Dist(Near->GetActorLocation(), Hand->GetReleaseLocation()) <= 1.0);

	const FVector DroppedAt = Near->GetActorLocation();
	Hand->DropHeld();
	TestNull(TEXT("nothing held after the drop"), Hand->GetHeld());
	TestFalse(TEXT("dropped from the hand: it falls"), Near->IsResting());
	for (int32 Tick = 0; Tick < 80 && !Near->IsResting(); ++Tick)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	const FVector Landed = Near->GetActorLocation();
	TestTrue(TEXT("the fall ends at rest"), Near->IsResting());
	TestTrue(FString::Printf(TEXT("lands under where it was dropped (%.1f cm off)"), FVector::Dist2D(Landed, DroppedAt)), FVector::Dist2D(Landed, DroppedAt) <= 20.0);
	// The engine cylinder of the default prop is 25 cm tall about its center: resting on the floor puts the center 12.5 cm up.
	TestTrue(FString::Printf(TEXT("stands on the floor (center at %.1f cm)"), Landed.Z), FMath::IsNearlyEqual(Landed.Z, 12.5, 1.0));
	TestTrue(TEXT("pulled again from where it fell"), Hand->GrabTarget() && Hand->GetHeld() == Near);
	Hand->DropHeld();
	TestTrue(TEXT("still at its new resting place: put straight back"), Near->IsResting() && Near->GetActorLocation().Equals(Landed, 0.1));
	Near->SetActorLocation(NearSpot);

	// A wall between the player and the nearest prop: the next one in sight is taken.
	SpawnBlock(World, FVector(150.f, 0.f, 150.f), FVector(0.2f, 3.f, 3.f));
	TestTrue(TEXT("pulls one past the wall"), Hand->GrabTarget());
	TestTrue(TEXT("the one in sight, not the one behind the wall"), Hand->GetHeld() == Side);
	// Let go inside the wall (a pull passes through things): it cannot fall, so it goes back to where it lay.
	Side->SetActorLocation(FVector(150.f, 0.f, 150.f));
	Hand->DropHeld();
	TestTrue(TEXT("dropped inside a wall: back where it lay"), Side->IsResting() && Side->GetActorLocation().Equals(FVector(0.f, 800.f, 15.f), 0.1));
	// Only touching the wall's face (x = 140), as a hold point pulled in short of it leaves it: it falls.
	TestTrue(TEXT("pulled again"), Hand->GrabTarget() && Hand->GetHeld() == Side);
	Side->SetActorLocation(FVector(135.f, 0.f, 150.f));
	Hand->DropHeld();
	TestFalse(TEXT("dropped touching a wall: it falls"), Side->IsResting());

	// The equipped style sets where the prop hovers and leaves; none equipped means the class defaults.
	const FTransform& Body = Player->GetActorTransform();
	TestTrue(TEXT("no style: the default release point"),
		Hand->GetReleaseLocation().Equals(Body.TransformPosition(GetDefault<UARThrowStyle>()->ReleaseOffset), 0.1));
	UARThrowStyle* TwoHand = NewObject<UARThrowStyle>();
	TwoHand->ReleaseOffset = FVector(55.f, 10.f, 40.f);
	Hand->SetStyle(TwoHand);
	TestTrue(TEXT("equipped style: its release point"), Hand->GetReleaseLocation().Equals(Body.TransformPosition(TwoHand->ReleaseOffset), 0.1));
	TwoHand->HoldOffset = FVector(40.f, -30.f, 20.f);
	Hand->StartAim();
	TestTrue(TEXT("aiming: the prop hovers at the hold point"), Hand->GetHoverLocation().Equals(Body.TransformPosition(TwoHand->HoldOffset), 0.1));
	Hand->StopAim();
	TestTrue(TEXT("throwing: the prop hovers at the release point"), Hand->GetHoverLocation().Equals(Hand->GetReleaseLocation(), 0.1));

	// A point past the wall (its face at x = 140) is pulled back short of it.
	TwoHand->ReleaseOffset = FVector(300.f, 0.f, 0.f);
	const double ReleaseX = Hand->GetReleaseLocation().X;
	TestTrue(FString::Printf(TEXT("release point stops before the wall (x %.1f)"), ReleaseX), ReleaseX > 100.0 && ReleaseX < 140.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowAgainTest, "ActionRoguelike.Throw.PropThatCameToRestMovesAgain", AR_TEST_FLAGS)
bool FARThrowAgainTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnFloor(World);
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	AARThrowable* Prop = SpawnThrowTestActor<AARThrowable>(World, FVector(300.f, 0.f, 15.f));

	const FVector Up(300.f, 0.f, 150.f);
	for (const TCHAR* Round : {TEXT("first"), TEXT("second")})
	{
		TestTrue(FString::Printf(TEXT("%s drop: grabbed"), Round), Prop->Grab(Player));
		Prop->SetActorLocation(Up);
		Prop->Drop();
		for (int32 Tick = 0; Tick < 4; ++Tick)
		{
			WorldWrapper.TickTestWorld(0.05f);
		}
		TestTrue(FString::Printf(TEXT("%s drop: falling after 0.2 s (at %.1f cm)"), Round, Prop->GetActorLocation().Z), Prop->GetActorLocation().Z < Up.Z - 10.0);
		for (int32 Tick = 0; Tick < 80 && !Prop->IsResting(); ++Tick)
		{
			WorldWrapper.TickTestWorld(0.05f);
		}
		TestTrue(FString::Printf(TEXT("%s drop: back on the floor (center at %.1f cm)"), Round, Prop->GetActorLocation().Z),
			Prop->IsResting() && Prop->GetActorLocation().Z < 20.0);
	}

	TestTrue(TEXT("throw: grabbed"), Prop->Grab(Player));
	Prop->SetActorLocation(Up);
	Prop->Launch(FVector(1000.f, 0.f, 0.f));
	WorldWrapper.TickTestWorld(0.05f);
	WorldWrapper.TickTestWorld(0.05f);
	TestTrue(FString::Printf(TEXT("throw: it flies (%.1f cm in 0.1 s)"), Prop->GetActorLocation().X - Up.X), Prop->GetActorLocation().X - Up.X > 40.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowViewCentreTest, "ActionRoguelike.Throw.PullPrefersViewCentreAndHighlightsIt", AR_TEST_FLAGS)
bool FARThrowViewCentreTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnFloor(World);
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	UARThrowComponent* Hand = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	if (!TestNotNull(TEXT("throw component"), Hand))
	{
		return false;
	}

	// Facing +X: one 9 m straight ahead, one 3 m off to the side.
	AARThrowable* Ahead = SpawnThrowTestActor<AARThrowable>(World, FVector(900.f, 0.f, 15.f));
	AARThrowable* Side = SpawnThrowTestActor<AARThrowable>(World, FVector(0.f, 300.f, 15.f));
	TestTrue(TEXT("the one ahead, though the other is nearer"), Hand->FindGrabTarget() == Ahead);
	for (int32 Tick = 0; Tick < 6; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	TestTrue(TEXT("it is highlighted"), Ahead->IsHighlighted());
	TestFalse(TEXT("the other is not"), Side->IsHighlighted());

	TestTrue(TEXT("the pull takes it"), Hand->GrabTarget() && Hand->GetHeld() == Ahead);
	for (int32 Tick = 0; Tick < 6; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	TestFalse(TEXT("held: its highlight is gone"), Ahead->IsHighlighted());
	TestFalse(TEXT("holding: nothing else is highlighted"), Side->IsHighlighted());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowPropPiecesTest, "ActionRoguelike.Throw.PropSizesItselfAndBreaksIntoPieces", AR_TEST_FLAGS)
bool FARThrowPropPiecesTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnFloor(World);
	// The engine cube (100 cm, box collision) as the prop and as each of its two pieces.
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UARThrowPropData* Data = NewObject<UARThrowPropData>();
	Data->Mesh = Cube;
	Data->Pieces = { Cube, Cube };
	AARThrowable* Prop = SpawnThrowTestActor<AARThrowable>(World, FVector(0.f, 0.f, 150.f));
	if (!TestNotNull(TEXT("cube"), Cube) || !TestNotNull(TEXT("prop"), Prop))
	{
		return false;
	}
	Prop->SetProp(Data);
	TestTrue(FString::Printf(TEXT("flight sphere as big as the mesh (%.1f cm)"), Prop->GetCollisionRadius()), FMath::IsNearlyEqual(Prop->GetCollisionRadius(), 50.f, 0.5f));
	TestTrue(FString::Printf(TEXT("stands on the floor (centre at %.1f cm)"), Prop->GetActorLocation().Z), FMath::IsNearlyEqual(Prop->GetActorLocation().Z, 50.0, 1.0));

	const auto SimulatingPieces = [World]()
	{
		int32 Count = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			TInlineComponentArray<UStaticMeshComponent*> Meshes(*It);
			for (const UStaticMeshComponent* Piece : Meshes)
			{
				Count += Piece->IsSimulatingPhysics() ? 1 : 0;
			}
		}
		return Count;
	};
	Prop->SetActorLocation(FVector(0.f, 0.f, 200.f));
	Prop->Launch(FVector(300.f, 0.f, -800.f));
	for (int32 Tick = 0; Tick < 20 && IsValid(Prop); ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	TestFalse(TEXT("breaks on the floor"), IsValid(Prop));
	TestEqual(TEXT("into its two pieces, simulating"), SimulatingPieces(), 2);
	for (int32 Tick = 0; Tick < 25; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	double Lowest = TNumericLimits<double>::Max();
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		TInlineComponentArray<UStaticMeshComponent*> Meshes(*It);
		for (const UStaticMeshComponent* Piece : Meshes)
		{
			Lowest = Piece->IsSimulatingPhysics() ? FMath::Min(Lowest, Piece->Bounds.GetBox().Min.Z) : Lowest;
		}
	}
	TestTrue(FString::Printf(TEXT("no piece sinks through the floor (lowest at %.1f cm)"), Lowest), Lowest > -5.0);
	bool bTraceStopsOnPiece = false;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		TInlineComponentArray<UStaticMeshComponent*> Meshes(*It);
		for (const UStaticMeshComponent* Piece : Meshes)
		{
			FHitResult Hit;
			const FVector Over = Piece->Bounds.Origin + FVector(0.0, 0.0, 300.0);
			bTraceStopsOnPiece |= Piece->IsSimulatingPhysics() && World->LineTraceSingleByChannel(Hit, Over, Piece->Bounds.Origin, ECC_WorldDynamic)
				&& Hit.GetComponent() == Piece;
		}
	}
	TestFalse(TEXT("pieces take no traces or sweeps (a later throw passes them)"), bTraceStopsOnPiece);
	for (int32 Tick = 0; Tick < 350; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	TestEqual(TEXT("the pieces are gone after their life span"), SimulatingPieces(), 0);

	// A real prop mesh has its pivot at its bottom: tumbling, it must still turn about the flight sphere's centre.
	UARThrowPropData* Crate = LoadObject<UARThrowPropData>(nullptr, TEXT("/Game/Props/Throwables/Crate/DA_ThrowProp_Crate.DA_ThrowProp_Crate"));
	if (TestNotNull(TEXT("small crate data"), Crate))
	{
		AARThrowable* Flying = SpawnThrowTestActor<AARThrowable>(World, FVector(0.f, 0.f, 3000.f));
		Flying->SetProp(Crate);
		Flying->Launch(FVector(800.f, 0.f, 600.f));
		double WorstCm = 0.0;
		for (int32 Tick = 0; Tick < 30 && IsValid(Flying); ++Tick)
		{
			WorldWrapper.TickTestWorld(0.02f);
			const UStaticMeshComponent* Shown = Flying->FindComponentByClass<UStaticMeshComponent>();
			WorstCm = FMath::Max(WorstCm, FVector::Dist(Shown->Bounds.Origin, Flying->GetActorLocation()));
		}
		TestTrue(FString::Printf(TEXT("tumbling about its middle (mesh centre at most %.1f cm off)"), WorstCm), WorstCm < 3.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARAimCameraTest, "ActionRoguelike.Throw.AimMovesCameraAndFacesIt", AR_TEST_FLAGS)
bool FARAimCameraTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnFloor(World);
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	UARThrowComponent* Hand = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	USpringArmComponent* Boom = Player ? Player->FindComponentByClass<USpringArmComponent>() : nullptr;
	if (!TestNotNull(TEXT("player with a throw component and a camera boom"), Hand) || !Boom)
	{
		return false;
	}
	const UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	const float FollowLength = Boom->TargetArmLength;
	const FVector FollowOffset = Boom->SocketOffset;

	WorldWrapper.TickTestWorld(0.05f);
	TestEqual(TEXT("not aiming: the camera stays at the follow distance"), Boom->TargetArmLength, FollowLength);
	TestTrue(TEXT("not aiming: the body follows the move direction"),
		Movement->bOrientRotationToMovement && !Movement->bUseControllerDesiredRotation);

	Hand->StartAim();
	for (int32 i = 0; i < 60; ++i)
	{
		WorldWrapper.TickTestWorld(1.f / 60.f);
	}
	TestTrue(TEXT("aiming: the camera comes closer"), Boom->TargetArmLength < FollowLength - 100.f);
	TestTrue(TEXT("aiming: the camera sits over the right shoulder"), Boom->SocketOffset.Y > FollowOffset.Y + 40.f);
	TestTrue(TEXT("aiming: the body faces the camera"),
		!Movement->bOrientRotationToMovement && Movement->bUseControllerDesiredRotation);

	Hand->StopAim();
	for (int32 i = 0; i < 60; ++i)
	{
		WorldWrapper.TickTestWorld(1.f / 60.f);
	}
	TestTrue(TEXT("aim over: the camera is back at the follow distance"), FMath::IsNearlyEqual(Boom->TargetArmLength, FollowLength, 1.f));
	TestTrue(TEXT("aim over: the camera offset is back"), Boom->SocketOffset.Equals(FollowOffset, 1.f));
	TestTrue(TEXT("aim over: the body follows the move direction again"),
		Movement->bOrientRotationToMovement && !Movement->bUseControllerDesiredRotation);

	// A throw may stand only while (or after) an aim stays on its standing hold.
	UARThrowStyle* Standing = NewObject<UARThrowStyle>();
	Standing->HoldStandingMontage = NewObject<UAnimMontage>();
	Hand->SetStyle(Standing);
	// No controller drives this pawn, so its movement never enters walking by itself.
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	if (!TestTrue(TEXT("player stands still on the ground"), UARThrowComponent::IsStandingStill(Player, 10.f)))
	{
		return false;
	}
	Hand->StartAim();
	WorldWrapper.TickTestWorld(1.f / 60.f);
	TestTrue(TEXT("standing still mid-aim: the throw may stand"), Hand->ThrowMayStand());
	Hand->StopAim();
	TestTrue(TEXT("aim stood still to the end: the throw may stand"), Hand->ThrowMayStand());
	Hand->StartAim();
	Player->SetActorRotation(Player->GetActorRotation() + FRotator(0.f, 30.f, 0.f));
	WorldWrapper.TickTestWorld(1.f / 60.f);
	TestFalse(TEXT("turned mid-aim: the throw stays on the upper body"), Hand->ThrowMayStand());
	Hand->StopAim();
	TestFalse(TEXT("aim turned past the tolerance: the throw stays on the upper body"), Hand->ThrowMayStand());

	// A throw keeps the prop until its release frame: the camera stays close until the prop leaves.
	SpawnThrowTestActor<AARThrowable>(World, FVector(200.f, 0.f, 15.f));
	if (!TestTrue(TEXT("pulls the prop"), Hand->GrabTarget()))
	{
		return false;
	}
	Hand->StartAim();
	for (int32 i = 0; i < 60; ++i)
	{
		WorldWrapper.TickTestWorld(1.f / 60.f);
	}
	Hand->StopAim();
	for (int32 i = 0; i < 30; ++i)
	{
		WorldWrapper.TickTestWorld(1.f / 60.f);
	}
	TestTrue(TEXT("aim over, prop not released yet: the camera stays close"), Boom->TargetArmLength < FollowLength - 100.f);
	Hand->DropHeld();
	for (int32 i = 0; i < 60; ++i)
	{
		WorldWrapper.TickTestWorld(1.f / 60.f);
	}
	TestTrue(TEXT("prop gone: the camera is back at the follow distance"), FMath::IsNearlyEqual(Boom->TargetArmLength, FollowLength, 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowAbilityTest, "ActionRoguelike.Throw.LaunchCostsEnergyAndKeepsCrouch", AR_TEST_FLAGS)
bool FARThrowAbilityTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnFloor(World);
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	UARThrowComponent* Hand = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	UAbilitySystemComponent* ASC = Player ? Player->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
	if (!TestNotNull(TEXT("throw component"), Hand) || !TestNotNull(TEXT("ability system"), ASC))
	{
		return false;
	}
	const FVector Target(800.f, 0.f, 0.f);

	// Nothing in reach: no throw.
	Player->ARThrowAt(Target.X, Target.Y, Target.Z);
	TestFalse(TEXT("nothing to pull: no throw"), ASC->HasMatchingGameplayTag(TAG_State_Throwing.GetTag()));

	// Crouched with a prop in reach: the throw keeps the crouch.
	UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Walking);
	Player->ARCrouch();
	Movement->Crouch(false);
	AARThrowable* Prop = SpawnThrowTestActor<AARThrowable>(World, FVector(200.f, 0.f, 15.f));
	const FVector Expected = Hand->GetLaunchVelocity(Target);
	Player->ARThrowAt(Target.X, Target.Y, Target.Z);
	TestTrue(TEXT("throwing"), ASC->HasMatchingGameplayTag(TAG_State_Throwing.GetTag()));
	TestTrue(TEXT("held until the release"), Hand->GetHeld() == Prop);
	TestEqual(TEXT("no energy taken before the release"), Energy(ASC), 100.f);

	// Timers fire a tick or two late in the test world: well past the 0.2 s release.
	for (int32 Tick = 0; Tick < 6; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	TestNull(TEXT("the hand is empty"), Hand->GetHeld());
	TestEqual(TEXT("the launch took 25 energy"), Energy(ASC), 75.f);
	TestFalse(TEXT("the throw ended"), ASC->HasMatchingGameplayTag(TAG_State_Throwing.GetTag()));
	TestTrue(TEXT("still crouching"), Movement->bWantsToCrouch);
	if (TestTrue(TEXT("the prop flies"), IsValid(Prop) && !Prop->IsResting()))
	{
		TestTrue(TEXT("flies the previewed arc: horizontal direction"), Prop->GetVelocity().GetSafeNormal2D().Equals(Expected.GetSafeNormal2D(), 1e-3));
	}

	// Too little energy: the prop is not launched and goes back.
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UARGE_EnergyChange::StaticClass(), 1.f, ASC->MakeEffectContext());
	Spec.Data->SetSetByCallerMagnitude(TAG_Data_Energy.GetTag(), -60.f);
	ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	AARThrowable* Second = SpawnThrowTestActor<AARThrowable>(World, FVector(200.f, 100.f, 15.f));
	Player->ARThrowAt(Target.X, Target.Y, Target.Z);
	TestFalse(TEXT("15 energy: no throw"), ASC->HasMatchingGameplayTag(TAG_State_Throwing.GetTag()));
	TestTrue(TEXT("the prop is left lying"), Second->IsResting() && !Hand->GetHeld());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowLandsWhereAimedTest, "ActionRoguelike.Throw.LandsWhereAimedOnAStraightLine", AR_TEST_FLAGS)
bool FARThrowLandsWhereAimedTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	// 60 m long: the far target is beyond what the old 1500 cm/s reached (22.5 m).
	SpawnBlock(World, FVector(2500.f, 0.f, -50.f), FVector(60.f, 20.f, 1.f));
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	UARThrowComponent* Hand = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	if (!TestNotNull(TEXT("player with a throw component"), Hand))
	{
		return false;
	}
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	// The crosshair on the floor 10, 20 and 40 m ahead; GetAimTarget lifts it by the prop's radius so its side touches there.
	for (const float Ahead : {1000.f, 2000.f, 4000.f})
	{
		Player->SetActorLocation(FVector(0.f, 0.f, 96.f));
		Player->SetActorRotation(FRotator::ZeroRotator);
		AARThrowable* Prop = SpawnThrowTestActor<AARThrowable>(World, FVector(200.f, 0.f, 15.f));
		const FVector Spot(Ahead, 0.f, 0.f);
		const FVector Target = Spot + FVector(0.f, 0.f, Prop->GetCollisionRadius());
		Player->ARThrowAt(Target.X, Target.Y, Target.Z);
		TOptional<FVector> Start;
		FVector Last = Prop->GetActorLocation();
		double Above = 0.0;
		// Short ticks: at 60 m/s a 0.02 s tick would leave the last seen position up to 120 cm short of the hit.
		for (int32 Tick = 0; Tick < 800 && IsValid(Prop); ++Tick)
		{
			WorldWrapper.TickTestWorld(0.005f);
			if (!IsValid(Prop))
			{
				break;
			}
			Last = Prop->GetActorLocation();
			if (!Start && !Hand->GetHeld())
			{
				Start = Last;
			}
			if (Start)
			{
				// Height off the straight line from the release to the target, where the prop is now.
				const double Along = FMath::Clamp((Last.X - Start->X) / (Target.X - Start->X), 0.0, 1.0);
				Above = FMath::Max(Above, FMath::Abs(Last.Z - FMath::Lerp(Start->Z, static_cast<double>(Target.Z), Along)));
			}
		}
		TestFalse(FString::Printf(TEXT("%.0f m: it breaks"), Ahead / 100.f), IsValid(Prop));
		TestTrue(FString::Printf(TEXT("%.0f m: lands where aimed (%.0f cm off)"), Ahead / 100.f, FVector::Dist2D(Last, Spot)), FVector::Dist2D(Last, Spot) < 60.0);
		TestTrue(FString::Printf(TEXT("%.0f m: flies on the straight line like a bullet (at most %.1f cm off it)"), Ahead / 100.f, Above), Above < 5.0);
		for (int32 Tick = 0; Tick < 30; ++Tick)
		{
			WorldWrapper.TickTestWorld(0.05f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowSideMeetsReticleTest, "ActionRoguelike.Throw.BigPropTouchesDownAtTheReticlePoint", AR_TEST_FLAGS)
bool FARThrowSideMeetsReticleTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnBlock(World, FVector(2500.f, 0.f, -50.f), FVector(60.f, 20.f, 1.f));
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	UARThrowComponent* Hand = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	AAIController* Brain = World->SpawnActor<AAIController>();
	// The 100 cm engine cube (50 cm flight sphere): aimed by its centre at a shallow angle it would touch down metres short.
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	AARThrowable* Prop = SpawnThrowTestActor<AARThrowable>(World, FVector(200.f, 0.f, 50.f));
	if (!TestNotNull(TEXT("player with a throw component"), Hand) || !Brain || !Cube || !Prop)
	{
		return false;
	}
	// A controller gives the pawn a view point (its eyes) for the aim trace.
	Brain->Possess(Player);
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	UARThrowPropData* Data = NewObject<UARThrowPropData>();
	Data->Mesh = Cube;
	Prop->SetProp(Data);
	if (!TestTrue(TEXT("pulls the cube"), Hand->GrabTarget()))
	{
		return false;
	}
	for (int32 Tick = 0; Tick < 20; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}

	Brain->SetControlRotation(FRotator(-6.f, 0.f, 0.f));
	FVector Eye;
	FRotator View;
	Brain->GetPlayerViewPoint(Eye, View);
	FHitResult Under;
	FCollisionQueryParams Params(NAME_None, false, Player);
	Params.AddIgnoredActor(Prop);
	if (!TestTrue(TEXT("the reticle points at the floor"), World->LineTraceSingleByChannel(Under, Eye, Eye + View.Vector() * 5000.f, ECC_Visibility, Params)))
	{
		return false;
	}
	const FVector Target = Hand->GetAimTarget();
	TestTrue(TEXT("aims the centre one radius above the reticle point"), Target.Equals(Under.ImpactPoint + FVector(0.f, 0.f, Prop->GetCollisionRadius()), 1.0));

	Player->ARThrowAt(Target.X, Target.Y, Target.Z);
	FVector Last = Prop->GetActorLocation();
	// Short ticks: at 40 m/s the last position seen before the hit stays within 20 cm of it.
	for (int32 Tick = 0; Tick < 1000 && IsValid(Prop); ++Tick)
	{
		WorldWrapper.TickTestWorld(0.005f);
		if (IsValid(Prop))
		{
			Last = Prop->GetActorLocation();
		}
	}
	TestFalse(TEXT("it breaks"), IsValid(Prop));
	const double Off = FVector::Dist2D(Last, Under.ImpactPoint);
	TestTrue(FString::Printf(TEXT("touches down at the reticle point (%.0f cm off, %.0f m away)"), Off, FVector::Dist2D(Eye, Under.ImpactPoint) / 100.0), Off < 60.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowFollowsReticleTest, "ActionRoguelike.Throw.AimedThrowGoesWhereTheReticleIsAtRelease", AR_TEST_FLAGS)
bool FARThrowFollowsReticleTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnBlock(World, FVector(1000.f, 0.f, -50.f), FVector(30.f, 30.f, 1.f));
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	UARThrowComponent* Hand = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	UAbilitySystemComponent* ASC = Player ? Player->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
	AAIController* Brain = World->SpawnActor<AAIController>();
	AARThrowable* Prop = SpawnThrowTestActor<AARThrowable>(World, FVector(200.f, 0.f, 15.f));
	if (!TestNotNull(TEXT("player with a throw component"), Hand) || !ASC || !Brain || !Prop)
	{
		return false;
	}
	Brain->Possess(Player);
	// An AI controller turns its view to the body's facing every tick; this test turns the view itself.
	Brain->bSetControlRotationFromPawnOrientation = false;
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	if (!TestTrue(TEXT("pulls the prop"), Hand->GrabTarget()))
	{
		return false;
	}
	for (int32 Tick = 0; Tick < 20; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}

	// Released while the reticle is straight ahead; the view turns 25 degrees right before the prop leaves the hand.
	Brain->SetControlRotation(FRotator(-8.f, 0.f, 0.f));
	const FVector AtPress = Hand->GetAimTarget();
	Hand->SetPendingTarget(AtPress, true);
	if (!TestTrue(TEXT("the throw starts"), ASC->TryActivateAbilitiesByTag(FGameplayTagContainer(TAG_Ability_Throw.GetTag()))))
	{
		return false;
	}
	Brain->SetControlRotation(FRotator(-8.f, 25.f, 0.f));
	const FVector AtRelease = Hand->GetAimTarget();
	for (int32 Tick = 0; Tick < 12 && Hand->GetHeld(); ++Tick)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	if (!TestTrue(TEXT("the prop flies"), IsValid(Prop) && !Hand->GetHeld()))
	{
		return false;
	}
	const FVector Heading = Prop->GetVelocity().GetSafeNormal2D();
	const auto DegreesTo = [&](const FVector& Point)
	{
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Heading | (Point - Prop->GetActorLocation()).GetSafeNormal2D(), -1.0, 1.0)));
	};
	TestTrue(FString::Printf(TEXT("heads for the reticle at the release (%.1f deg off)"), DegreesTo(AtRelease)), DegreesTo(AtRelease) < 3.0);
	TestTrue(FString::Printf(TEXT("not for where it was at the press (%.1f deg off)"), DegreesTo(AtPress)), DegreesTo(AtPress) > 10.0);

	// A throw at a given point (ARThrowAt, no reticle) keeps its point.
	Hand->SetPendingTarget(FVector(500.f, -300.f, 0.f));
	TestTrue(TEXT("a given target stays"), Hand->GetReleaseTarget().Equals(FVector(500.f, -300.f, 0.f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowEarlyReleaseTest, "ActionRoguelike.Throw.ReleasedMidPullDoesNotJumpToTheHand", AR_TEST_FLAGS)
bool FARThrowEarlyReleaseTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnBlock(World, FVector(1000.f, 0.f, -50.f), FVector(30.f, 30.f, 1.f));
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	UARThrowComponent* Hand = Player ? Player->FindComponentByClass<UARThrowComponent>() : nullptr;
	// 8 m away: a 0.8 s pull, thrown at once, so the 0.2 s release comes long before the pull would end.
	AARThrowable* Prop = SpawnThrowTestActor<AARThrowable>(World, FVector(800.f, 0.f, 15.f));
	if (!TestNotNull(TEXT("player with a throw component"), Hand) || !Prop)
	{
		return false;
	}
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	Player->ARThrowAt(2000.f, 0.f, 0.f);
	if (!TestTrue(TEXT("pulls the prop"), Hand->GetHeld() == Prop))
	{
		return false;
	}
	FVector LastHeld = Prop->GetActorLocation();
	double BiggestStep = 0.0;
	TOptional<double> ReleaseStep;
	for (int32 Tick = 0; Tick < 200 && !ReleaseStep && IsValid(Prop); ++Tick)
	{
		WorldWrapper.TickTestWorld(0.005f);
		const double Step = FVector::Dist(Prop->GetActorLocation(), LastHeld);
		if (Hand->GetHeld())
		{
			BiggestStep = FMath::Max(BiggestStep, Step);
			LastHeld = Prop->GetActorLocation();
		}
		else
		{
			ReleaseStep = Step;
		}
	}
	if (!TestTrue(TEXT("it is thrown"), ReleaseStep.IsSet()))
	{
		return false;
	}
	// A 5 ms tick moves the launched prop 30 cm; a jump from halfway along the pull would be metres.
	TestTrue(FString::Printf(TEXT("no jump at the release (%.0f cm from the last held spot)"), *ReleaseStep), *ReleaseStep < 80.0);
	// The normal pull peaks near 31 cm a tick here; sped up at most twice.
	TestTrue(FString::Printf(TEXT("the sped-up pull moves smoothly (at most %.0f cm a tick)"), BiggestStep), BiggestStep < 70.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrownBottleTest, "ActionRoguelike.Throw.BottleFollowsArcAndBreaks", AR_TEST_FLAGS)
bool FARThrownBottleTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	SpawnFloor(World);

	const FVector Start(0.f, 0.f, 150.f);
	const FVector Velocity = ARThrow::LaunchToward(Start, FVector(700.f, 0.f, 0.f), 1500.0, World->GetGravityZ());
	AARThrowable* Bottle = SpawnThrowTestActor<AARThrowable>(World, Start);
	if (!TestNotNull(TEXT("bottle"), Bottle))
	{
		return false;
	}
	Bottle->Launch(Velocity);

	// Mid-flight it is where the preview formula puts it.
	double Elapsed = 0.0;
	for (int32 Tick = 0; Tick < 10; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
		Elapsed += 0.02;
	}
	if (TestTrue(TEXT("still flying after 0.2 s"), IsValid(Bottle)))
	{
		const FVector Predicted = ARThrow::PointAt(Start, Velocity, World->GetGravityZ(), Elapsed);
		TestTrue(FString::Printf(TEXT("within 10 cm of the preview (off by %.1f cm)"), FVector::Dist(Bottle->GetActorLocation(), Predicted)),
			FVector::Dist(Bottle->GetActorLocation(), Predicted) <= 10.0);
	}

	for (int32 Tick = 0; Tick < 100 && IsValid(Bottle); ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	TestFalse(TEXT("breaks on the floor"), IsValid(Bottle));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowDamageTest, "ActionRoguelike.Throw.HitDamagesHostileOnly", AR_TEST_FLAGS)
bool FARThrowDamageTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	World->CreateAISystem();
	SpawnFloor(World);
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	AAREnemyCharacter* Enemy = SpawnThrowTestActor<AAREnemyCharacter>(World, FVector(400.f, 0.f, 96.f));
	AAREnemyCharacter* Other = SpawnThrowTestActor<AAREnemyCharacter>(World, FVector(400.f, 600.f, 96.f));
	if (!TestNotNull(TEXT("player"), Player) || !TestNotNull(TEXT("enemy"), Enemy) || !TestNotNull(TEXT("second enemy"), Other))
	{
		return false;
	}
	AAREnemyAIController* EnemyAI = Cast<AAREnemyAIController>(Enemy->GetController());
	UBlackboardData* BlackboardData = NewObject<UBlackboardData>(GetTransientPackage());
	UARAIAssetLibrary::SetupEnemyBlackboard(BlackboardData);
	UBlackboardComponent* Blackboard = nullptr;
	if (!TestNotNull(TEXT("enemy AI"), EnemyAI) || !TestTrue(TEXT("blackboard in use"), EnemyAI->UseBlackboard(BlackboardData, Blackboard)))
	{
		return false;
	}
	// Grounded before the hit, so the push is measured from rest.
	for (int32 Tick = 0; Tick < 10; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	const FVector EnemyStart = Enemy->GetActorLocation();
	const auto Health = [](const AARCharacterBase* Character) { return Character->GetAttributeSet()->GetHealth(); };
	const auto FlyUntilGone = [&WorldWrapper](const AARThrowable* Prop)
	{
		for (int32 Tick = 0; Tick < 100 && IsValid(Prop); ++Tick)
		{
			WorldWrapper.TickTestWorld(0.02f);
		}
		return !IsValid(Prop);
	};

	AARThrowable* Prop = SpawnThrowTestActor<AARThrowable>(World, FVector(100.f, 0.f, 96.f));
	Prop->Grab(Player);
	Prop->Launch(FVector(1500.f, 0.f, 0.f));
	TestTrue(TEXT("breaks on the enemy"), FlyUntilGone(Prop));
	TestEqual(TEXT("the player's prop takes 40 health from an enemy"), Health(Enemy), 60.f);
	const float Hitstop = UGameplayStatics::GetGlobalTimeDilation(World);
	TestTrue(FString::Printf(TEXT("an enemy hit slows the game (dilation %.2f)"), Hitstop), Hitstop < 0.5f);
	// 0.05 s of real time; timers fire a tick or two late.
	for (int32 Tick = 0; Tick < 5; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	TestEqual(TEXT("then back to full speed"), UGameplayStatics::GetGlobalTimeDilation(World), 1.f);

	TestTrue(TEXT("the hit staggers the enemy"), Enemy->IsStunned());
	for (int32 Tick = 0; Tick < 25; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	const FVector Pushed = Enemy->GetActorLocation() - EnemyStart;
	TestTrue(FString::Printf(TEXT("pushed along the flight (%.0f cm forward, %.0f cm sideways)"), Pushed.X, Pushed.Y), Pushed.X > 30.f && Pushed.X < 250.f && FMath::Abs(Pushed.Y) < 5.f);
	TestTrue(TEXT("still staggered at 0.6 s"), Enemy->IsStunned());
	const FVector HitFrom = Blackboard->GetValueAsVector(ARBlackboard::LastKnownLocation);
	TestTrue(FString::Printf(TEXT("the hit enemy searches where the throw came from (%s)"), *HitFrom.ToCompactString()),
		Blackboard->IsVectorValueSet(ARBlackboard::LastKnownLocation) && FVector::Dist2D(HitFrom, Player->GetActorLocation()) < 1.f);
	for (int32 Tick = 0; Tick < 30; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	TestFalse(TEXT("the stagger ends after a second"), Enemy->IsStunned());

	// One enemy's prop does not hurt another enemy.
	AARThrowable* Friendly = SpawnThrowTestActor<AARThrowable>(World, FVector(400.f, 150.f, 96.f));
	Friendly->Grab(Enemy);
	Friendly->Launch(FVector(0.f, 1500.f, 0.f));
	TestTrue(TEXT("breaks on the second enemy"), FlyUntilGone(Friendly));
	TestEqual(TEXT("no damage inside a team"), Health(Other), 100.f);
	TestFalse(TEXT("nor a stagger"), Other->IsStunned());
	TestEqual(TEXT("no slow-down without an enemy hit"), UGameplayStatics::GetGlobalTimeDilation(World), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARThrowExplosionTest, "ActionRoguelike.Throw.GasTankExplodesAndSetsOffItsNeighbour", AR_TEST_FLAGS)
bool FARThrowExplosionTest::RunTest(const FString& Parameters)
{
	UARThrowPropData* GasTank = LoadObject<UARThrowPropData>(nullptr, TEXT("/Game/Props/Throwables/GasTank/DA_ThrowProp_GasTank.DA_ThrowProp_GasTank"));
	if (!TestNotNull(TEXT("gas tank data"), GasTank))
	{
		return false;
	}
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = WorldWrapper.GetTestWorld();
	World->CreateAISystem();
	SpawnFloor(World);
	// The thrown tank lands at (600, 0); a second tank rests 2.5 m to its side, a wall stands between the blast and one enemy.
	AARPlayerCharacter* Player = SpawnThrowTestActor<AARPlayerCharacter>(World, FVector(0.f, 0.f, 96.f));
	AAREnemyCharacter* Near = SpawnThrowTestActor<AAREnemyCharacter>(World, FVector(600.f, 200.f, 96.f));
	AAREnemyCharacter* Walled = SpawnThrowTestActor<AAREnemyCharacter>(World, FVector(400.f, 100.f, 96.f));
	AAREnemyCharacter* PastNeighbour = SpawnThrowTestActor<AAREnemyCharacter>(World, FVector(600.f, -500.f, 96.f));
	SpawnBlock(World, FVector(500.f, 0.f, 100.f), FVector(0.2f, 2.f, 2.f));
	AARThrowable* Neighbour = SpawnThrowTestActor<AARThrowable>(World, FVector(600.f, -250.f, 40.f));
	AARThrowable* Bottle = SpawnThrowTestActor<AARThrowable>(World, FVector(600.f, -100.f, 15.f));
	if (!TestNotNull(TEXT("player"), Player) || !TestNotNull(TEXT("enemies"), Near) || !Walled || !PastNeighbour || !Neighbour || !Bottle)
	{
		return false;
	}
	Neighbour->SetProp(GasTank);
	for (int32 Tick = 0; Tick < 10; ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	const auto Health = [](const AARCharacterBase* Character) { return Character->GetAttributeSet()->GetHealth(); };

	AARThrowable* Thrown = SpawnThrowTestActor<AARThrowable>(World, FVector(600.f, 0.f, 300.f));
	Thrown->SetProp(GasTank);
	TestTrue(TEXT("a gas tank is explosive"), Thrown->IsExplosive() && !Bottle->IsExplosive());
	Thrown->Grab(Player);
	Thrown->Launch(FVector(0.f, 0.f, -800.f));
	for (int32 Tick = 0; Tick < 60 && IsValid(Thrown); ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	if (!TestFalse(TEXT("the thrown tank goes off on the floor"), IsValid(Thrown)))
	{
		return false;
	}
	TestEqual(TEXT("an enemy 2 m from the blast takes 80"), Health(Near), 20.f);
	TestTrue(TEXT("and is thrown off balance"), Near->IsStunned());
	TestEqual(TEXT("a wall shields the enemy behind it"), Health(Walled), 100.f);
	TestEqual(TEXT("the enemy past the neighbour is not reached yet"), Health(PastNeighbour), 100.f);
	TestTrue(TEXT("the neighbour's fuse is lit: it stays a moment and can no longer be pulled"), IsValid(Neighbour) && !Neighbour->IsResting());

	for (int32 Tick = 0; Tick < 40 && IsValid(Neighbour); ++Tick)
	{
		WorldWrapper.TickTestWorld(0.02f);
	}
	TestFalse(TEXT("then the neighbour goes off too"), IsValid(Neighbour));
	TestEqual(TEXT("its blast reaches the enemy past it"), Health(PastNeighbour), 20.f);
	TestEqual(TEXT("the second blast does not reach the first enemy"), Health(Near), 20.f);
	TestTrue(TEXT("a prop that does not explode is left where it lay"), IsValid(Bottle) && Bottle->IsResting());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
