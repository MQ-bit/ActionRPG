// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "AIController.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "Character/ARFirstPersonViewComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/ARFirstPerson.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "UI/ARCrosshairWidget.h"

#define AR_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** How far (cm) the view still moves up and down when the head bobs by 4 cm at RunSpeed. */
	double SteadiedBob(float FramesPerSecond, double RunSpeed)
	{
		ARFirstPerson::FSteadyHead Steady;
		const float DeltaTime = 1.f / FramesPerSecond;
		double Lowest = TNumericLimits<double>::Max();
		double Highest = TNumericLimits<double>::Lowest();
		for (double Time = 0.0; Time < 4.0; Time += DeltaTime)
		{
			const FVector Feet(RunSpeed * Time, 0.0, 0.0);
			const FVector Head = Feet + FVector(20.0, 0.0, 160.0 + 4.0 * FMath::Sin(Time * 2.0 * UE_DOUBLE_PI * 3.0));
			const FVector View = Steady.Update(Head, Feet, 180.0, ARFirstPerson::ERide::OnFoot, DeltaTime);
			if (Time > 2.0)
			{
				Lowest = FMath::Min(Lowest, View.Z);
				Highest = FMath::Max(Highest, View.Z);
			}
		}
		return Highest - Lowest;
	}

	/** The hardest push (cm/s in one frame) the eyes get from a head that swings to and fro by 45 cm on a bar. */
	double SwingJolt(ARFirstPerson::ERide Ride)
	{
		constexpr float DeltaTime = 1.f / 60.f;
		ARFirstPerson::FSteadyHead Steady;
		double LastX = 0.0;
		double LastAlong = 0.0;
		double Jolt = 0.0;
		for (int32 Frame = 0; Frame < 180; ++Frame)
		{
			const double X = Steady.Update(FVector(45.0 * FMath::Sin(Frame * DeltaTime * 8.0), 0.0, 150.0), FVector::ZeroVector, 180.0, Ride, DeltaTime).X;
			const double Along = (X - LastX) / DeltaTime;
			Jolt = Frame > 30 ? FMath::Max(Jolt, FMath::Abs(Along - LastAlong)) : 0.0;
			LastX = X;
			LastAlong = Along;
		}
		return Jolt;
	}

	/** The setting is global: a test must not leave it on for the next one. */
	struct FScopedThirdPerson
	{
		IConsoleVariable* Setting = IConsoleManager::Get().FindConsoleVariable(TEXT("ar.FirstPerson"));
		~FScopedThirdPerson() { Setting->Set(false, ECVF_SetByConsole); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARFirstPersonEyesTest, "ActionRoguelike.FirstPerson.Eyes", AR_TEST_FLAGS)
bool FARFirstPersonEyesTest::RunTest(const FString& Parameters)
{
	using ARFirstPerson::EyeOffset;
	TestTrue(TEXT("level view: in front of and above the neck"), EyeOffset(FRotator::ZeroRotator, 10.0, 8.0).Equals(FVector(10.0, 0.0, 8.0), 0.01));
	TestTrue(TEXT("they turn with the view"), EyeOffset(FRotator(0.0, 90.0, 0.0), 10.0, 8.0).Equals(FVector(0.0, 10.0, 8.0), 0.01));
	TestTrue(TEXT("a roll does not move them"), EyeOffset(FRotator(0.0, 0.0, 30.0), 10.0, 8.0).Equals(FVector(10.0, 0.0, 8.0), 0.01));
	const FVector Down = EyeOffset(FRotator(-80.0, 0.0, 0.0), 10.0, 8.0);
	TestTrue(TEXT("looking down they stay above the neck"), Down.Z > -1.0 && Down.X > 10.0);
	TestTrue(TEXT("the same for a pitch given as 280 degrees"), EyeOffset(FRotator(280.0, 0.0, 0.0), 10.0, 8.0).Equals(Down, 0.01));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARFirstPersonSteadyHeadTest, "ActionRoguelike.FirstPerson.SteadyHead", AR_TEST_FLAGS)
bool FARFirstPersonSteadyHeadTest::RunTest(const FString& Parameters)
{
	using namespace ARFirstPerson;
	const double AtSixty = SteadiedBob(60.f, 500.0);
	TestTrue(FString::Printf(TEXT("8 cm of bobbing shrink to %.2f cm"), AtSixty), AtSixty < 2.0);
	for (const float Rate : {30.f, 144.f})
	{
		const double Bob = SteadiedBob(Rate, 500.0);
		TestTrue(FString::Printf(TEXT("about the same at %.0f fps: %.2f cm"), Rate, Bob), FMath::IsNearlyEqual(Bob, AtSixty, 0.3));
	}

	constexpr float DeltaTime = 1.f / 60.f;
	FSteadyHead Steady;
	FVector Feet = FVector::ZeroVector;
	FVector Neck(0.0, 0.0, 160.0);
	double Tall = 180.0;
	FVector View;
	FVector Speed = FVector::ZeroVector;
	double Jolt = 0.0;
	double Farthest = 0.0;
	const auto Off = [&] { return FVector::Dist(View, Feet + Neck); };
	const auto Run = [&](int32 Frames, const FVector& Move, bool bOnFoot = true)
	{
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			Feet += Move;
			const FVector Before = View;
			View = Steady.Update(Feet + Neck, Feet, Tall, bOnFoot ? ERide::OnFoot : ERide::InMove, DeltaTime);
			const FVector NewSpeed = (View - Before) / DeltaTime;
			Jolt = FMath::Max(Jolt, FMath::Abs(NewSpeed.Z - Speed.Z));
			Speed = NewSpeed;
			Farthest = FMath::Max(Farthest, Off());
		}
	};
	const auto Measure = [&] { Jolt = Farthest = 0.0; };

	Run(30, FVector::ZeroVector);
	Measure();
	Run(60, FVector(8.0, 0.0, 0.0));
	TestTrue(FString::Printf(TEXT("the eyes start and run with the feet: %.2f cm off at most"), Farthest), Farthest < 1.0);

	Measure();
	Neck.Z = 120.0;
	Run(15, FVector(8.0, 0.0, 0.0));
	Neck.Z = 160.0;
	TestTrue(FString::Printf(TEXT("a head that ducks for a quarter of a second leaves the view at %.0f"), View.Z), View.Z > 145.0);
	Run(120, FVector(8.0, 0.0, 0.0));

	Tall = 120.0;
	Neck.Z = 100.0;
	Run(24, FVector::ZeroVector);
	TestTrue(FString::Printf(TEXT("crouched in 0.4 s: %.0f cm"), View.Z), View.Z < 115.0);
	Tall = 180.0;
	Neck.Z = 160.0;
	Run(180, FVector::ZeroVector);

	Measure();
	for (int32 Stair = 0; Stair < 8; ++Stair)
	{
		Run(1, FVector(8.0, 0.0, 20.0));
		Run(4, FVector(8.0, 0.0, 0.0));
	}
	TestTrue(FString::Printf(TEXT("stairs, each taken in one frame at 1200 cm/s, jolt the view by %.0f"), Jolt), Jolt < 60.0);
	TestTrue(FString::Printf(TEXT("and it stays within %.0f cm of the head"), Farthest), Farthest < 50.0);
	Run(180, FVector(8.0, 0.0, 0.0));
	TestTrue(FString::Printf(TEXT("then finds it again: %.2f cm"), Off()), Off() < 1.0);

	Measure();
	Run(1, FVector(8.0, 0.0, 7.0), false);
	TestTrue(FString::Printf(TEXT("a take-off at 420 cm/s jolts the view by %.0f"), Jolt), Jolt < 210.0);
	Run(90, FVector(8.0, 0.0, 7.0), false);
	TestTrue(FString::Printf(TEXT("a climb carries the view: %.2f cm off"), Off()), Off() < 1.0);

	Run(1, FVector(5000.0, 0.0, 0.0));
	TestTrue(TEXT("a teleport does not fly the view there"), Off() < 0.01);

	TestEqual(TEXT("far from a wall the eyes stay in the head"), BackFromWall(130.0, 10.0), 0.0);
	TestEqual(TEXT("with the nose at it they go back, but not out of the body"), BackFromWall(5.0, 10.0), 25.0);
	for (double Distance = 25.0; Distance < 100.0; Distance += 1.0)
	{
		const double Eyes = Distance - 10.0 + BackFromWall(Distance, 10.0);
		TestTrue(FString::Printf(TEXT("a head %.0f cm from the wall keeps the eyes %.1f away"), Distance, Eyes), Eyes >= 32.0);
	}
	Steady = {};
	Jolt = 0.0;
	double LastX = 0.0;
	double LastAlong = 0.0;
	for (int32 Frame = 0; Frame < 90; ++Frame)
	{
		const double Thrown = Frame < 60 ? 0.0 : Frame == 60 ? 7.0 : 15.0;
		const double X = Steady.Update(FVector(20.0 - Thrown, 0.0, 160.0), FVector::ZeroVector, 180.0, ERide::InMove, DeltaTime).X;
		const double Along = (X - LastX) / DeltaTime;
		Jolt = Frame > 1 ? FMath::Max(Jolt, FMath::Abs(Along - LastAlong)) : 0.0;
		LastX = X;
		LastAlong = Along;
	}
	TestTrue(FString::Printf(TEXT("a clip that throws the head back by 15 cm in two frames jolts the view by %.0f"), Jolt), Jolt < 100.0);
	const double Close = SwingJolt(ERide::InMove);
	const double Trailing = SwingJolt(ERide::OnBar);
	TestTrue(FString::Printf(TEXT("on a bar the eyes trail the head: %.0f instead of %.0f"), Trailing, Close), Trailing < Close * 0.7);

	Steady = {};
	double Sunk = 0.0;
	for (int32 Frame = 0; Frame < 90; ++Frame)
	{
		const double Height = 142.0 + 47.0 * FMath::Clamp((Frame - 60) / 5.0, 0.0, 1.0);
		Sunk = FMath::Max(Sunk, Height - Steady.Update(FVector(0.0, 0.0, Height), FVector::ZeroVector, 180.0, ERide::OnHolds, DeltaTime).Z);
	}
	TestTrue(FString::Printf(TEXT("on holds a head that shoots up by 47 cm in five frames leaves the eyes at most %.1f cm below"), Sunk), Sunk < 22.0);
	FRoomToWall Room;
	TestTrue(TEXT("a wall that appears in one frame does not throw the eyes back"), Room.Update(25.0, DeltaTime) < 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARFirstPersonTiltTest, "ActionRoguelike.FirstPerson.TiltsWithTheBody", AR_TEST_FLAGS)
bool FARFirstPersonTiltTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a head over the chest does not lean"), ARFirstPerson::SideLean(FVector::ZeroVector, FVector(20.0, 0.0, 30.0), FVector::ForwardVector), 0.0);
	TestTrue(TEXT("a head to the right leans right"), ARFirstPerson::SideLean(FVector::ZeroVector, FVector(0.0, 10.0, 30.0), FVector::ForwardVector) > 15.0);

	// A sprint leans by 10 degrees to each side, twice a second.
	const auto RunSwing = [](float FramesPerSecond)
	{
		ARFirstPerson::FTilt Tilt;
		double Most = 0.0;
		for (float Time = 0.f; Time < 4.f; Time += 1.f / FramesPerSecond)
		{
			const double Degrees = Tilt.Update(10.0 * FMath::Sin(Time * 2.0 * UE_DOUBLE_PI * 2.0), false, 1.f / FramesPerSecond);
			Most = Time > 2.f ? FMath::Max(Most, Degrees) : 0.0;
		}
		return Most * 2.0;
	};
	TestTrue(FString::Printf(TEXT("each stride shows: %.2f degrees"), RunSwing(60.f)), RunSwing(60.f) > 0.7 && RunSwing(60.f) < 1.5);
	TestTrue(TEXT("at any frame rate"), FMath::Abs(RunSwing(30.f) - RunSwing(144.f)) < 0.1);

	ARFirstPerson::FTilt Tilt;
	double Most = 0.0;
	double Fastest = 0.0;
	double Last = 0.0;
	for (int32 Frame = 0; Frame < 180; ++Frame)
	{
		const double Degrees = Tilt.Update(Frame < 60 ? 70.0 : 0.0, Frame < 60, 1.f / 60.f);
		Most = FMath::Max(Most, Degrees);
		Fastest = FMath::Max(Fastest, FMath::Abs(Degrees - Last) * 60.0);
		Last = Degrees;
	}
	TestTrue(FString::Printf(TEXT("a body flung over a fence tilts the view by %.1f degrees"), Most), Most > 6.0 && Most <= 12.0);
	TestTrue(FString::Printf(TEXT("without a flick: %.0f degrees/s"), Fastest), Fastest < 60.0);
	TestTrue(TEXT("and it is level again"), FMath::Abs(Last) < 0.05);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARFirstPersonNodTest, "ActionRoguelike.FirstPerson.NodsWithTheBody", AR_TEST_FLAGS)
bool FARFirstPersonNodTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("an upright head does not lean"), ARFirstPerson::ForwardLean(FVector::ZeroVector, FVector(0.0, 10.0, 30.0), FVector::ForwardVector), 0.0);
	TestTrue(TEXT("a head in front of the chest leans forward"), ARFirstPerson::ForwardLean(FVector::ZeroVector, FVector(30.0, 0.0, 30.0), FVector::ForwardVector) > 40.0);

	// A run leans 40 degrees, a few more at each step. It jumps after two seconds, is in the air for 0.8 and bows by 40 more for 0.3 at the landing.
	struct FRun
	{
		double Steps = 0.0;
		double Up = 0.0;
		double Down = 0.0;
		double Fastest = 0.0;
		double Last = 0.0;
	};
	const auto Run = [](float FramesPerSecond, bool bLevel)
	{
		const float Step = 1.f / FramesPerSecond;
		ARFirstPerson::FNod Nod;
		FRun Out;
		for (float Time = 0.f; Time < 5.f; Time += Step)
		{
			const bool bInAir = Time >= 2.f && Time < 2.8f;
			const double Bow = Time >= 2.8f && Time < 3.1f ? 40.0 : 0.0;
			const double Before = Out.Last;
			Out.Last = Nod.Update(40.0 + 4.0 * FMath::Sin(Time * 2.0 * UE_DOUBLE_PI * 3.0) + Bow, bInAir ? 400.0 - 1000.0 * (Time - 2.0) : 0.0, false, bInAir, bLevel, Step);
			Out.Fastest = FMath::Max(Out.Fastest, FMath::Abs(Out.Last - Before) * FramesPerSecond);
			Out.Steps = Time > 1.f && Time < 2.f ? FMath::Max(Out.Steps, FMath::Abs(Out.Last)) : Out.Steps;
			Out.Up = bInAir ? FMath::Max(Out.Up, Out.Last) : Out.Up;
			Out.Down = Time >= 2.8f ? FMath::Max(Out.Down, -Out.Last) : Out.Down;
		}
		return Out;
	};
	const FRun Jump = Run(60.f, false);
	TestTrue(FString::Printf(TEXT("the steps hardly rock it: %.2f degrees"), Jump.Steps), Jump.Steps < 0.3);
	TestTrue(FString::Printf(TEXT("it looks up on the way up: %.1f"), Jump.Up), Jump.Up > 2.0);
	TestTrue(FString::Printf(TEXT("and bows at the landing: %.1f"), Jump.Down), Jump.Down > 5.0 && Jump.Down <= 12.0);
	TestTrue(FString::Printf(TEXT("without a flick: %.0f degrees/s"), Jump.Fastest), Jump.Fastest <= 90.0);
	TestTrue(TEXT("and comes back up by itself"), FMath::Abs(Jump.Last) < 0.5);
	TestTrue(TEXT("at any frame rate"), FMath::Abs(Run(30.f, false).Down - Run(144.f, false).Down) < 1.0);
	TestEqual(TEXT("aiming, the view stays where the player points it"), Run(60.f, true).Down, 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARFirstPersonHandsTest, "ActionRoguelike.FirstPerson.HandsInView", AR_TEST_FLAGS)
bool FARFirstPersonHandsTest::RunTest(const FString& Parameters)
{
	// At 95 degrees across, 16:9.
	const auto IsSeen = [](const ARFirstPerson::FSeenHand& Hand)
	{
		constexpr double FingersCm = 15.0;
		const FVector Tip = Hand.Wrist + Hand.Fingers.GetSafeNormal() * FingersCm;
		return Tip.X > 0.0 && FMath::Abs(Tip.Y) < 1.09 * Tip.X && FMath::Abs(Tip.Z) < 0.61 * Tip.X;
	};
	const auto OnTheRun = [](double FromMiddle)
	{
		const double Swing = ARFirstPerson::RunSwing(FromMiddle);
		return ARFirstPerson::HandInView(Swing, Swing, 0.0, FVector::ZeroVector);
	};
	const auto InTheAir = [](double ClipX, double OtherClipX, double FallSpeed)
	{
		const double Swing = ARFirstPerson::AirSwing(ClipX, OtherClipX, FallSpeed);
		return ARFirstPerson::HandInView(Swing, Swing, 1.0, FVector::ZeroVector);
	};
	const ARFirstPerson::FSeenHand Forward = OnTheRun(27.0);
	TestTrue(TEXT("a hand that swings forward is seen"), IsSeen(Forward));
	TestFalse(TEXT("one that swings back is not"), IsSeen(OnTheRun(-33.0)));
	TestFalse(TEXT("nor one on its way: it only flicks up at the end of the swing"), IsSeen(OnTheRun(2.0)));
	const auto SwingsBetween = [](double BackCm, double FrontCm)
	{
		constexpr double StridesPerSecond = 1.5;
		ARFirstPerson::FHandSwing Hand;
		FVector2D Range(1.0, 0.0);
		for (int32 Frame = 0; Frame < 360; ++Frame)
		{
			const double Share = 0.5 + 0.5 * FMath::Sin(Frame / 60.0 * StridesPerSecond * UE_DOUBLE_TWO_PI);
			const double Swing = ARFirstPerson::RunSwing(Hand.Update(FMath::Lerp(BackCm, FrontCm, Share), 1.0 / 60.0));
			Range = Frame < 240 ? Range : FVector2D(FMath::Min(Range.X, Swing), FMath::Max(Range.Y, Swing));
		}
		return Range;
	};
	for (const FVector2D Clip : {FVector2D(-45.0, 12.0), FVector2D(4.0, 31.0), FVector2D(-35.0, 5.0)})
	{
		const FVector2D Swing = SwingsBetween(Clip.X, Clip.Y);
		TestTrue(FString::Printf(TEXT("a hand between %.0f and %.0f cm comes up and goes down again (%.2f to %.2f)"), Clip.X, Clip.Y, Swing.X, Swing.Y), Swing.X < 0.2 && Swing.Y > 0.8);
	}
	const ARFirstPerson::FSeenHand Leading = InTheAir(10.0, -30.0, 0.0);
	TestTrue(TEXT("in the air the hand in front is seen"), IsSeen(Leading));
	TestFalse(TEXT("the one behind is not"), IsSeen(InTheAir(-30.0, 10.0, 0.0)));
	TestTrue(TEXT("until a fast fall, which brings up both"), InTheAir(-30.0, 10.0, 600.0).Wrist.Z > InTheAir(-30.0, 10.0, 0.0).Wrist.Z + 10.0);
	TestTrue(TEXT("its fingers point ahead and up"), Forward.Fingers.X > 0.5 && Forward.Fingers.Z > 0.3);
	const auto FacesEyes = [](const ARFirstPerson::FSeenHand& Hand) { return (Hand.Back.GetSafeNormal() | -Hand.Wrist.GetSafeNormal()) > 0.6; };
	TestTrue(TEXT("the back of the hand faces the eyes on the run"), FacesEyes(Forward));
	TestTrue(TEXT("and in the air"), FacesEyes(Leading));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FARFirstPersonSwitchTest, "ActionRoguelike.FirstPerson.SwitchThereAndBack", AR_TEST_FLAGS)
bool FARFirstPersonSwitchTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		WorldWrapper.ForwardErrorMessages(this);
		return false;
	}
	const FScopedThirdPerson Restore;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	UWorld* World = WorldWrapper.GetTestWorld();
	AARPlayerCharacter* Player = World->SpawnActor<AARPlayerCharacter>(FVector(0.0, 0.0, 500.0), FRotator::ZeroRotator, Params);
	AAIController* Controller = World->SpawnActor<AAIController>(Params);
	USkeletalMesh* Body = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP"));
	if (!TestNotNull(TEXT("player"), Player) || !TestNotNull(TEXT("controller"), Controller) || !TestNotNull(TEXT("a body with a head"), Body))
	{
		return false;
	}
	USkeletalMeshComponent* Mesh = Player->GetMesh();
	Mesh->SetSkeletalMeshAsset(Body);
	Controller->Possess(Player);
	// After Possess, which puts it back to the default mode: a fall nods the view.
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Flying);

	constexpr float DeltaTime = 1.f / 60.f;
	const auto Look = [&](float Seconds)
	{
		FMinimalViewInfo View;
		for (float Time = 0.f; Time < Seconds; Time += DeltaTime)
		{
			WorldWrapper.TickTestWorld(DeltaTime);
			View = FMinimalViewInfo();
			Player->CalcCamera(DeltaTime, View);
		}
		return View;
	};
	const auto FromHead = [&](const FMinimalViewInfo& View) { return FVector::Dist(View.Location, Mesh->GetBoneLocation(TEXT("head"))); };

	const FMinimalViewInfo Behind = Look(1.f);
	TestTrue(TEXT("starts behind the body"), FromHead(Behind) > 200.0);
	TestFalse(TEXT("with its head on"), Mesh->IsBoneHiddenByName(TEXT("head")));
	TestTrue(TEXT("without a dot"), Player->GetReticle() == EARReticle::Hidden);

	Player->ARToggleView();
	const FMinimalViewInfo Halfway = Look(0.1f);
	TestTrue(TEXT("the camera travels"), FromHead(Halfway) < FromHead(Behind) - 20.0 && FromHead(Halfway) > 40.0);
	const FMinimalViewInfo Eyes = Look(0.5f);
	TestTrue(TEXT("and arrives at the eyes"), FromHead(Eyes) < 25.0);
	TestTrue(TEXT("looking the same way"), Eyes.Rotation.Equals(Behind.Rotation, 0.01));
	TestTrue(TEXT("the head is out of the way"), Mesh->IsBoneHiddenByName(TEXT("head")));
	TestTrue(TEXT("the body is not"), Mesh->IsVisible());
	TestTrue(TEXT("a dot to hold on to"), Player->GetReticle() == EARReticle::Dot);
	TestTrue(TEXT("the body faces the view"), Player->GetCharacterMovement()->bUseControllerDesiredRotation);

	UARFirstPersonViewComponent* EyesOnBody = Player->FindComponentByClass<UARFirstPersonViewComponent>();
	const auto PutEyes = [&](double Forward, double Up)
	{
		const UClass* Class = UARFirstPersonViewComponent::StaticClass();
		FindFProperty<FFloatProperty>(Class, TEXT("EyeForward"))->SetPropertyValue_InContainer(EyesOnBody, Forward);
		FindFProperty<FFloatProperty>(Class, TEXT("EyeUp"))->SetPropertyValue_InContainer(EyesOnBody, Up);
		Look(0.1f);
	};
	const FVector ToShoulder = Mesh->GetBoneLocation(TEXT("clavicle_l")) - Mesh->GetBoneLocation(TEXT("head"));
	PutEyes(ToShoulder | Player->GetActorForwardVector(), ToShoulder.Z);
	TestFalse(TEXT("eyes that are inside a shoulder do not show it"), Mesh->IsVisible());
	TestTrue(TEXT("the hidden body keeps moving"), Mesh->VisibilityBasedAnimTickOption == EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones);
	PutEyes(10.0, 10.0);
	TestTrue(TEXT("out of it the body is there again"), Mesh->IsVisible());

	Player->ARToggleView();
	const FMinimalViewInfo Back = Look(0.5f);
	const double Off = FVector::Dist(Back.Location, Player->FindComponentByClass<UCameraComponent>()->GetComponentLocation());
	TestTrue(FString::Printf(TEXT("back at the third-person camera: %.2f cm off"), Off), Off < 0.01);
	TestEqual(TEXT("with its field of view"), Back.FOV, Behind.FOV);
	TestEqual(TEXT("and near plane"), Back.PerspectiveNearClipPlane, Behind.PerspectiveNearClipPlane);
	TestFalse(TEXT("the head is back"), Mesh->IsBoneHiddenByName(TEXT("head")));
	TestTrue(TEXT("and casts its own shadow"), Mesh->CastShadow);
	TestTrue(TEXT("the body turns to its way again"), Player->GetCharacterMovement()->bOrientRotationToMovement);
	return true;
}

#endif
