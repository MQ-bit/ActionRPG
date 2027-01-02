// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARParkourIKAnimInstance.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "BonePose.h"
#include "Character/ARCharacterMovementComponent.h"
#include "Character/ARFirstPersonViewComponent.h"
#include "Character/ARParkourIKComponent.h"
#include "Character/ARPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ARCatch.h"
#include "Core/ARFirstPerson.h"
#include "Core/ARLedgeHang.h"
#include "Core/ARMovement.h"
#include "Core/ARParkour.h"
#include "Core/ARTurnSteps.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GAS/ARGameplayTags.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Throw/ARThrowComponent.h"
#include "TwoBoneIK.h"

namespace
{
	DEFINE_LOG_CATEGORY_STATIC(LogParkourClearance, Log, All);

	// Switches for comparing the extra IK against the plain animation (jitter and penetration checks).
	// HandPush is off: it is judged from last frame's final pose, so an IK that misses its target feeds back into the push (jitter, ADR-24).
	TAutoConsoleVariable<int32> CVarHandPush(TEXT("ar.Parkour.HandPush"), 0, TEXT("1 keeps the hands out of the parkour obstacle (jitters, see the source), 0 leaves them to the animation."));
	TAutoConsoleVariable<int32> CVarHandReach(TEXT("ar.Parkour.HandReach"), 1, TEXT("1 lets go of a hand whose goal is out of the arm's reach, 0 pulls it all through its window."));
	TAutoConsoleVariable<int32> CVarFingerClear(TEXT("ar.Parkour.FingerClear"), 1, TEXT("1 turns a hand about its wrist until the fingers are out of the parkour obstacle, 0 only keeps the wrist out."));
	TAutoConsoleVariable<int32> CVarFootWall(TEXT("ar.Parkour.FootWall"), 1, TEXT("1 puts the feet against the wall face while the hands hold the ledge, 0 leaves them dangling."));
	TAutoConsoleVariable<int32> CVarFootLift(TEXT("ar.Parkour.FootLift"), 1, TEXT("1 lifts the feet onto the ledge top of a parkour move, 0 leaves them to the animation."));
	TAutoConsoleVariable<int32> CVarFootLookAhead(TEXT("ar.Parkour.FootLookAhead"), 0, TEXT("Off by default: the one-frame lift bends the ankle past its range (ADR-26). 1 also lifts a foot whose animated step carries it into the ledge this frame, 0 leaves that to the lift's reach (a fast foot gets in for a frame)."));

	// shortcut: mannequin bone names (the heights of the joints above the sole are properties, set per character in the Blueprint).
	const FName FootBone[2] = {TEXT("foot_l"), TEXT("foot_r")};
	const FName BallBone[2] = {TEXT("ball_l"), TEXT("ball_r")};
	constexpr float MaxFootLiftCm = 20.f;
	const FName HandBone[2] = {TEXT("hand_l"), TEXT("hand_r")};
	/** The hand is kept this far outside the obstacle: its thickness plus a margin, because the push shows one frame late. */
	constexpr float HandClearanceCm = 10.f;
	constexpr float HandPushSpeed = 80.f;
	/** Fastest full grip and release by reach (s). Letting go is slower: an air catch swings the body out of reach for about 0.1 s before the hand settles. */
	constexpr float HandGripSeconds = 0.1f;
	constexpr float HandReleaseSeconds = 0.25f;
	// Full weight from a tiny push on: a partial weight moves the hand less than the push, which skews the estimate of where the animation has it and feeds back (jitter).
	constexpr float FullPushWeightCm = 0.25f;
	// Fast: the lift has to keep up with a foot crossing the edge in a few frames at 60 fps (a slow interpolation shows as a penetration).
	constexpr float FootLiftSpeed = 40.f;
	constexpr float LedgeMarginCm = 12.f;
	/** In the last part of the montage a foot hovering above the ledge top (retargeted clips end with the feet above it) is pulled down onto it, by at most this much. */
	constexpr float MaxFootPlantCm = 15.f;
	/** Feet within this distance of the wall face (and below the top) are put against it, at FootWallRadiusCm from the face (the ball joint is about that far above the sole). */
	constexpr float FootWallReachCm = 60.f;
	constexpr float FootWallRadiusCm = 6.f;
	/** The ankle joint is this far from the wall face when the foot is against it (cm): the ankle is about as high as the calf is thick. */
	constexpr float FootWallAnkleRadiusCm = 9.f;
	/** cm per second, at a constant speed: a rate-style interpolation this fast covers the whole distance in one frame. */
	constexpr float FootWallSpeed = 150.f;
	/** The feet only go to the wall while a hand holds the ledge with at least this weight. */
	constexpr float FootWallHandWeight = 0.3f;
	constexpr float FootPlantPhaseSeconds = 0.5f;
	/** A foot counts as over the top surface when it is this far inside the box outline. */
	constexpr float FootPlantInsetCm = 10.f;
	// The lift counts as a full IK weight from this many cm up (same reason as the hand push); below it the leg blends back to the animation.
	constexpr float FullWeightLiftCm = 0.25f;

	TAutoConsoleVariable<bool> CVarWallClearance(TEXT("ar.Movement.WallClearance"), true,
		TEXT("Keeps the head, arms and legs out of a wall during ground locomotion (0 = off, for A/B measurements)."));
	// Head: the head body of PHYS_Survival_Character (radius 10.6 cm) plus a margin, measured from its centre (HeadCentre).
	// Lower arm and hand: 4 cm radius (the motion regression's mannequin radii) plus a margin.
	constexpr float HeadWallGapCm = 13.f;
	constexpr float ArmWallGapCm = 6.f;
	// A shoulder joint closer than this leaves the upper arm (about 5 cm thick) no room to hang clear of the wall.
	constexpr float ShoulderWallGapCm = 14.f;
	const FName PelvisBone = TEXT("pelvis");
	// Calf 6.5 and ball 3 cm radii plus a margin; the ankle is as thick as the calf there.
	constexpr float KneeWallGapCm = 9.f;
	constexpr float AnkleWallGapCm = 9.f;
	constexpr float BallWallGapCm = 5.f;
	const FName ThighBone[2] = {TEXT("thigh_l"), TEXT("thigh_r")};
	const FName CalfBone[2] = {TEXT("calf_l"), TEXT("calf_r")};
	constexpr float MaxWallLeanDegrees = 45.f;
	/** How far past the capsule a wall is looked for (cm): a pivot leans the head about this far out. */
	constexpr float WallSearchCm = 50.f;
	constexpr float WallBlendSeconds = 0.25f;
	const FName SpineBone[5] = {TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05")};
	const FName UpperArmBone[2] = {TEXT("upperarm_l"), TEXT("upperarm_r")};
	const FName LowerArmBone[2] = {TEXT("lowerarm_l"), TEXT("lowerarm_r")};
	const FName HeadBone = TEXT("head");
	const FName NeckBone[3] = {TEXT("neck_01"), TEXT("neck_02"), HeadBone};

	TAutoConsoleVariable<bool> CVarUnfold(TEXT("ar.Parkour.Unfold"), true,
		TEXT("1 spreads the unfolding of a jumping body over its way to a hang, 0 leaves it to the blend into the grab clip."));
	/** How fast (cm/s) the pelvis goes back to the animation when a grab is broken off. */
	constexpr float UnfoldReleaseSpeed = 150.f;
	/** A foot that leaves the wall goes back to the animation in this time (s), and gets onto it no faster. */
	constexpr float FootPinReleaseSeconds = 0.12f;
	constexpr float FootPinCatchSeconds = 0.05f;
	/** Share of the leg's length up to which a pinned foot keeps its point: then it leaves the wall instead of a straight leg pulling it. */
	constexpr float FootPinReach = 0.98f;
	/** The knee of that leg folds up and forwards: the clip's own knee may be under the line from the hip to the wall. */
	constexpr float FootPinKneeCm = 50.f;
	/** A foot higher than the clip has it bends the knee more, into the wall in front: it goes this much (cm) more to the side. */
	constexpr float FootPinKneeBackCm = 10.f;
	/** The foot swings to the wall no faster than this (cm/s, seen from the hip): pressed late, it takes the wall a moment after the body is there. */
	constexpr float FootPinMaxSpeed = 1500.f;

	TAutoConsoleVariable<bool> CVarAirLegSmoothing(TEXT("ar.Movement.AirLegSmoothing"), true,
		TEXT("Low-passes the legs while falling fast (0 = off, for A/B measurements)."));
	// Time constant of the leg low-pass: the fall loop kicks at about 1.2 Hz, which this cuts to about 40%; slow pose changes pass.
	constexpr float AirLegSmoothSeconds = 0.3f;
	// A jump from flat ground lands at about 420 cm/s; the smoothing fades in from just above that, so jumps keep their legs.
	constexpr float AirLegStartFallSpeed = 500.f;
	constexpr float AirLegFullFallSpeed = 800.f;
	// Feet this far above the floor (cm): higher than a jump from flat ground gets, so only drops turn it on early.
	constexpr float AirLegStartFloorGapCm = 150.f;
	constexpr float AirLegFullFloorGapCm = 250.f;
	constexpr float AirLegReleaseSeconds = 0.1f;
	const FName AirLegBone[2][4] = {{TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("ball_l")}, {TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), TEXT("ball_r")}};
	TAutoConsoleVariable<bool> CVarCrouchedFeet(TEXT("ar.Movement.CrouchedFeet"), true,
		TEXT("Puts the soles on the floor while crouched and lifts them out of it after a landing (0 = off, for A/B measurements)."));
	constexpr float CrouchedFeetBlendSeconds = 0.2f;
	// How long after a landing no sole goes under the floor; at a sprint it comes back up within 0.2 s.
	constexpr float LandedFeetSeconds = 0.5f;
	constexpr float LandedFeetBlendSeconds = 0.05f;
	// A crouched foot goes up onto a step by this much at most: lifted further, the bent leg folds the wrong way.
	constexpr float CrouchedFootStepCm = 25.f;
	// The floor under a foot follows an edge at this speed (cm/s).
	constexpr float CrouchedFloorSpeed = 150.f;
	// Points of the left sole in the space of the ankle and the ball bone, on the ground in the reference pose; the right foot's are negated.
	const FVector HeelSole(-8.4, -4.7, -0.2);
	const FVector BallSole(0.0, 0.75, 0.0);
	const FVector ToeSole(7.0, 0.5, 0.25);
	TAutoConsoleVariable<bool> CVarTwistLimit(TEXT("ar.Movement.TwistLimit"), true,
		TEXT("Limits the chest's twist off the hips while a throw aims, holds or throws, and while a pistol is aimed (0 = off, for A/B measurements)."));
	// A person twists the chest about 40-45 degrees off the hips; the Launch clips' own twist (up to ~43) stays almost untouched.
	constexpr float TwistKneeDegrees = 35.f;
	constexpr float TwistMaxDegrees = 45.f;
	// How fast (s) and how far (degrees) the pistol's own direction is brought onto the aim; see UpdateWaistTwist.
	constexpr float PistolTrimSeconds = 0.4f;
	constexpr float PistolTrimMaxDegrees = 25.f;
	// The pistol comes up during this time (s); its direction means nothing until then.
	constexpr float PistolRaiseSeconds = 0.5f;
	constexpr double PistolSwingMaxDegrees = 35.0;
	// The diagonal pistol walk clips twist the chest 45-69 degrees off the hips, the others up to 36.
	TAutoConsoleVariable<float> CVarPistolTwistMax(TEXT("ar.Movement.PistolTwistMax"), 20.f,
		TEXT("Most the chest may twist off the hips while a pistol is aimed (degrees); it eases in from half of that."));
	constexpr float TwistBlendSeconds = 0.2f;
	constexpr float TurnStepBlendSeconds = 0.15f;
	const FName ClavicleBone[2] = {TEXT("clavicle_l"), TEXT("clavicle_r")};
	// The head bone sits at the jaw; the head body's centre is this far from it in bone space (10 cm up, 3 cm forward).
	const FVector HeadCentreOffset(10.1, 3.3, 0.0);
	FVector HeadCentre(const FTransform& HeadTransform) { return HeadTransform.TransformPosition(HeadCentreOffset); }

	TAutoConsoleVariable<bool> CVarWallTouch(TEXT("ar.Movement.WallTouch"), true,
		TEXT("Puts both hands on a wall the pawn stands at and pushes into (0 = off, for A/B measurements)."));
	/** How far past the capsule the wall may be (cm): the arm (55 cm) still reaches it from the shoulder. */
	constexpr float TouchReachCm = 15.f;
	// The hand bone sits at the wrist, about this far off the wall when the palm lies on it.
	constexpr float TouchOffCm = 3.f;
	constexpr float TouchDropCm = 10.f;
	constexpr float TouchInwardCm = 5.f;
	constexpr float TouchFingerTiltDegrees = 15.f;
	/** Upper body lean into the wall while both hands are on it: the weight goes onto the arms. */
	constexpr float TouchLeanDegrees = 12.f;
	/** Share of the arm's length a hand on (or reaching for) the wall goes out to: the elbow stays bent about 130 degrees at most. */
	constexpr float TouchMaxReach = 0.9f;
	/** The second hand sets off once the first is this far in (about 0.1 s): two hands moving as one look mechanical. */
	constexpr float TrailStartFraction = 0.33f;
	/** Extra lean at a running hit: the elbows give under it and straighten again (ARMovement::ImpactBump). */
	constexpr float ImpactLeanDegrees = 8.f;
	constexpr float ImpactPeakSeconds = 0.1f;
	/** Closing speed of a full impact: the GASP pawn's sprint. */
	constexpr float ImpactFullSpeed = 720.f;
	/** How far a joint may be inside its wall gap before the limb bends fully away (cm); less bends it only partly, so the knee does not jump. */
	constexpr float PoleRampCm = 6.f;
	constexpr float TouchInSeconds = 0.3f;
	constexpr float TouchOutSeconds = 0.2f;
	// Hand bone axes of the mannequin: fingers along +X (left) / -X (right), palm towards -Y (left) / +Y (right).
	const FVector PalmAxis[2] = {FVector(0.f, -1.f, 0.f), FVector(0.f, 1.f, 0.f)};
	const FVector FingerAxis[2] = {FVector(1.f, 0.f, 0.f), FVector(-1.f, 0.f, 0.f)};
	const FName FingerBone[2] = {TEXT("middle_03_l"), TEXT("middle_03_r")};
	const FName OpenFingerBone[2][4][3] = {
		{{TEXT("index_01_l"), TEXT("index_02_l"), TEXT("index_03_l")}, {TEXT("middle_01_l"), TEXT("middle_02_l"), TEXT("middle_03_l")},
			{TEXT("ring_01_l"), TEXT("ring_02_l"), TEXT("ring_03_l")}, {TEXT("pinky_01_l"), TEXT("pinky_02_l"), TEXT("pinky_03_l")}},
		{{TEXT("index_01_r"), TEXT("index_02_r"), TEXT("index_03_r")}, {TEXT("middle_01_r"), TEXT("middle_02_r"), TEXT("middle_03_r")},
			{TEXT("ring_01_r"), TEXT("ring_02_r"), TEXT("ring_03_r")}, {TEXT("pinky_01_r"), TEXT("pinky_02_r"), TEXT("pinky_03_r")}}};
	const FName ThumbBone[2][3] = {{TEXT("thumb_01_l"), TEXT("thumb_02_l"), TEXT("thumb_03_l")}, {TEXT("thumb_01_r"), TEXT("thumb_02_r"), TEXT("thumb_03_r")}};
	/** From the last joint of the middle finger to its tip. */
	constexpr float FingertipCm = 2.5f;
	/** Leaves a wrist that lies exactly on a face of the ledge outside it after the conversion back to local rotations. */
	constexpr float FingerBoxInsetCm = 0.1f;

	FCompactPoseBoneIndex FindBone(const FCompactPose& Local, FName Name)
	{
		const FBoneContainer& Bones = Local.GetBoneContainer();
		const int32 Index = Bones.GetPoseBoneIndexForBoneName(Name);
		return Index == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index));
	}

	/**
	 * Two-bone IK in component space: moves the end to Target with the joint on Pole's side and gives the end EndRotation, then blends
	 * each bone's rotation from the animation by Alpha. Blending rotations swings the hand round the shoulder; blending the target
	 * would draw it straight from a swung-back arm through the chest.
	 */
	void SolveLimb(FCompactPose& Local, FCSPose<FCompactPose>& Pose, FCompactPoseBoneIndex Upper, FCompactPoseBoneIndex Joint,
		FCompactPoseBoneIndex End, const FVector& Target, const FVector& Pole, const FQuat& EndRotation, float Alpha = 1.f)
	{
		const FTransform A = Pose.GetComponentSpaceTransform(Upper);
		const FTransform B = Pose.GetComponentSpaceTransform(Joint);
		const FTransform C = Pose.GetComponentSpaceTransform(End);
		const FVector Root = A.GetLocation();
		const FVector Bend = B.GetLocation();
		const FVector Effector = C.GetLocation();
		FVector NewBend;
		FVector NewEffector;
		AnimationCore::SolveTwoBoneIK(Root, Bend, Effector, Pole, Target, NewBend, NewEffector, false, 1.0, 1.0);
		const FQuat UpperSolved = FQuat::FindBetweenNormals((Bend - Root).GetSafeNormal(), (NewBend - Root).GetSafeNormal()) * A.GetRotation();
		const FQuat LowerSolved = FQuat::FindBetweenNormals((Effector - Bend).GetSafeNormal(), (NewEffector - NewBend).GetSafeNormal()) * B.GetRotation();
		const FQuat UpperRotation = FQuat::Slerp(A.GetRotation(), UpperSolved, Alpha);
		const FQuat LowerRotation = FQuat::Slerp(B.GetRotation(), LowerSolved, Alpha);
		const FQuat AnchorRotation = Pose.GetComponentSpaceTransform(Local.GetParentBoneIndex(Upper)).GetRotation();
		Local[Upper].SetRotation(AnchorRotation.Inverse() * UpperRotation);
		Local[Joint].SetRotation(UpperRotation.Inverse() * LowerRotation);
		Local[End].SetRotation(LowerRotation.Inverse() * FQuat::Slerp(C.GetRotation(), EndRotation, Alpha));
	}

	/** spine_01..spine_05 if the pose has all of them (none of them the root). */
	bool FindSpine(const FCompactPose& Local, FCompactPoseBoneIndex (&Spine)[5])
	{
		for (int32 Index = 0; Index < 5; ++Index)
		{
			Spine[Index] = FindBone(Local, SpineBone[Index]);
			if (!Spine[Index].IsValid() || Spine[Index].GetInt() == 0)
			{
				return false;
			}
		}
		return true;
	}

	/** Turns a chain of bones, each the parent of the next, about the component-space Axis by Angle in all, spread evenly, and refreshes Pose. */
	void TurnChain(FCompactPose& Local, FCSPose<FCompactPose>& Pose, TConstArrayView<FCompactPoseBoneIndex> Chain, const FVector& Axis, float Angle)
	{
		const FQuat Step(Axis, Angle / Chain.Num());
		FQuat ParentRotation = Pose.GetComponentSpaceTransform(Local.GetParentBoneIndex(Chain[0])).GetRotation();
		FQuat Turn = FQuat::Identity;
		for (const FCompactPoseBoneIndex& Bone : Chain)
		{
			Turn = Step * Turn;
			const FQuat Rotation = Turn * Pose.GetComponentSpaceTransform(Bone).GetRotation();
			Local[Bone].SetRotation(ParentRotation.Inverse() * Rotation);
			ParentRotation = Rotation;
		}
		Pose.InitPose(Local);
	}

	// The rig can drive a bent knee through the corner even when the foot is on the face.
	// Resolve residual intersections on this evaluation's pose, after the rig (ADR-30).
	struct FParkourIKProxy final : FAnimInstanceProxy
	{
		using FAnimInstanceProxy::FAnimInstanceProxy;

		FBox LedgeBox{ForceInit};
		FVector Axis = FVector::ZeroVector;
		FVector FootDelta[2] = {FVector::ZeroVector, FVector::ZeroVector};
		/** Whether the hands turn off the ledge (set on the game thread), and each hand's turn about its wrist (world); see ClearFingers. */
		bool bClearFingers = false;
		FQuat HandTurn[2] = {FQuat::Identity, FQuat::Identity};
		/** Locomotion wall (world point and horizontal normal out of it) and the clearance weight; set on the game thread. */
		FVector WallPoint = FVector::ZeroVector;
		FVector WallNormal = FVector::ZeroVector;
		float WallAlpha = 0.f;
		/** Hands on the wall (world): wall normal, and per hand the wrist target, finger and elbow directions and weight; the lean into it (radians). */
		FVector TouchNormal = FVector::ZeroVector;
		FVector TouchTarget[2] = {FVector::ZeroVector, FVector::ZeroVector};
		FVector TouchFingers[2] = {FVector::ZeroVector, FVector::ZeroVector};
		FVector TouchElbow[2] = {FVector::ZeroVector, FVector::ZeroVector};
		float HandAlpha[2] = {0.f, 0.f};
		float LeanAngle = 0.f;
		/** The way to a hang (set on the game thread; see UpdateUnfold), and the upward shift (cm) of the pelvis last frame. */
		TOptional<float> UnfoldShare;
		float UnfoldSeconds = 0.f;
		float UnfoldWeight = 0.f;
		/** Height (cm) of the pelvis over the feet in the last frame before that way, how fast it changed, and how long (s) that frame was. */
		float PelvisHeight = 0.f;
		float PelvisSpeed = 0.f;
		float PoseSeconds = 0.f;
		float UnfoldShift = 0.f;
		struct FPinnedFoot
		{
			/** See FARFootPin and FARFootWay (with Stands); set on the game thread. */
			FVector Point = FVector::ZeroVector;
			TArray<FARFootStand> Stands;
			float Time = 0.f;
			float Alpha = 0.f;
			/** Where the foot was in the last frame, seen from the hip. */
			TOptional<FVector> Ankle;
		};
		FPinnedFoot Pins[2];
		/** Weight of the smoothed legs (set on the game thread), and the low-passed local rotations of AirLegBone. */
		float AirLegAlpha = 0.f;
		FQuat AirLeg[2][4];
		bool bHasAirLeg = false;
		/** Weights of the waist twist limits (set on the game thread); see LimitWaistTwist. */
		float TwistAlpha = 0.f;
		float PistolTwistAlpha = 0.f;
		/** Where the hands should aim, in component space. */
		FVector PistolAim = FVector::RightVector;
		/** Weight of the steps while the body turns on the spot (set on the game thread); see StepFeet. */
		float TurnStepAlpha = 0.f;
		FARTurnSteps TurnSteps;
		/** Per foot: weight of its sole on the floor while crouched, and the floor under it (world); set on the game thread. */
		float SoleAlpha[2] = {0.f, 0.f};
		FPlane SoleFloor[2] = {FPlane(FVector::UpVector, 0.0), FPlane(FVector::UpVector, 0.0)};
		/** Only out of the floor, never down onto it. */
		bool bOnlyLiftsSoles = false;
		/** The eyes (component space) the hands come into view of, with what weight, and how much (0 to 1) of a jump it is; set on the game thread. */
		FTransform Eyes;
		float EyeHandAlpha = 0.f;
		float EyeHandAir = 0.f;
		/** How fast the body falls (cm/s). */
		float EyeHandFall = 0.f;
		ARFirstPerson::FHandSwing HandSwing[2];
		/** Per hand: its swing a moment ago. */
		double HandTrail[2] = {0.0, 0.0};
		/** Per hand: how far it is up in the air. */
		double HandAir[2] = {0.0, 0.0};
		double HandSeconds = 0.0;

		virtual bool Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode) override
		{
			FootDelta[0] = FootDelta[1] = FVector::ZeroVector;
			if (!InRootNode)
			{
				return false;
			}
			if (!LedgeBox.IsValid)
			{
				const bool bClear = WallAlpha > 0.f && !WallNormal.IsNearlyZero();
				if (!bClear && EyeHandAlpha <= 0.f && HandAlpha[0] <= 0.f && HandAlpha[1] <= 0.f && LeanAngle <= 0.f && AirLegAlpha <= 0.f && TwistAlpha <= 0.f && PistolTwistAlpha <= 0.f && TurnStepAlpha <= 0.f && SoleAlpha[0] <= 0.f && SoleAlpha[1] <= 0.f
					&& HandTurn[0].IsIdentity(0.f) && HandTurn[1].IsIdentity(0.f) && !UnfoldShare && UnfoldShift == 0.f && Pins[0].Alpha <= 0.f && Pins[1].Alpha <= 0.f)
				{
					bHasAirLeg = false;
					Pins[0].Ankle.Reset();
					Pins[1].Ankle.Reset();
					TurnSteps.Reset();
					return false;
				}
				EvaluateAnimationNode_WithRoot(Output, InRootNode);
				Unfold(Output.Pose);
				SmoothAirLegs(Output.Pose);
				PinFeet(Output.Pose);
				LimitWaistTwists(Output.Pose);
				StepFeet(Output.Pose);
				PutSolesOnFloor(Output.Pose);
				BringHandsIntoView(Output.Pose);
				// The lean into the wall first, so the clearance can still take the head back out of it.
				LeanIntoWall(Output.Pose);
				if (bClear)
				{
					ClearWall(Output.Pose);
				}
				TouchWall(Output.Pose);
				ClearFingers(Output.Pose);
				return true;
			}
			EvaluateAnimationNode_WithRoot(Output, InRootNode);
			Unfold(Output.Pose);
			// A catch from the air: the smoothed legs ease out into it instead of snapping.
			SmoothAirLegs(Output.Pose);
			// After that, or the smoothing holds the kicking foot back and lets go of it halfway to the wall.
			PinFeet(Output.Pose);
			TurnSteps.Reset();
			PutSolesOnFloor(Output.Pose);
			// A move started holding a prop or a pistol: the twist limit eases out instead of snapping off.
			LimitWaistTwists(Output.Pose);
			BringHandsIntoView(Output.Pose);
			// A parkour move started with the hands on the wall: they ease out into it instead of snapping.
			LeanIntoWall(Output.Pose);
			TouchWall(Output.Pose);
			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Output.Pose);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				ClearChain(Output.Pose, Pose, HandBone[Side], nullptr);
				ClearChain(Output.Pose, Pose, BallBone[Side], &FootDelta[Side]);
			}
			ClearFingers(Output.Pose);
			return true;
		}

		void Unfold(FCompactPose& Local)
		{
			const FCompactPoseBoneIndex Pelvis = FindBone(Local, PelvisBone);
			if ((!UnfoldShare && UnfoldShift == 0.f) || !Pelvis.IsValid() || Pelvis.GetInt() == 0)
			{
				return;
			}
			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Local);
			UnfoldShift = UnfoldShare
				? UnfoldWeight * ARCatch::UnfoldShift(Pose.GetComponentSpaceTransform(Pelvis).GetLocation().Z, PelvisHeight, PelvisSpeed, ARLedgeHang::PelvisAboveFeet, UnfoldSeconds, *UnfoldShare)
				: FMath::FInterpConstantTo(UnfoldShift, 0.f, GetDeltaSeconds(), UnfoldReleaseSpeed);
			const FTransform Parent = Pose.GetComponentSpaceTransform(Local.GetParentBoneIndex(Pelvis));
			Local[Pelvis].AddToTranslation(Parent.InverseTransformVectorNoScale(FVector::UpVector * UnfoldShift));
		}

		void PinFeet(FCompactPose& Local)
		{
			FCompactPoseBoneIndex Leg[2][3];
			const bool bHasLegs = FindLegs(Local, Leg);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FCompactPoseBoneIndex Ball = FindBone(Local, BallBone[Side]);
				if (Pins[Side].Alpha > 0.f && bHasLegs && Ball.IsValid())
				{
					PinFoot(Local, Leg, Side, Ball);
				}
				else
				{
					Pins[Side].Ankle.Reset();
				}
			}
		}

		void PinFoot(FCompactPose& Local, const FCompactPoseBoneIndex (&Legs)[2][3], int32 Side, FCompactPoseBoneIndex Ball)
		{
			FPinnedFoot& Pin = Pins[Side];
			const FCompactPoseBoneIndex(&Leg)[3] = Legs[Side];
			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Local);
			const FVector Hip = Pose.GetComponentSpaceTransform(Leg[0]).GetLocation();
			const FVector Knee = Pose.GetComponentSpaceTransform(Leg[1]).GetLocation();
			const FTransform Foot = Pose.GetComponentSpaceTransform(Leg[2]);
			const FVector Animated = Pose.GetComponentSpaceTransform(Ball).GetLocation();
			const bool bStands = !Pin.Stands.IsEmpty();
			const FVector Point = bStands ? ARFootStands::Place(Pin.Stands, Pin.Time, GetComponentTransform().TransformPosition(Animated)) : Pin.Point;
			const FVector Ankle = GetComponentTransform().InverseTransformPosition(Point) + Foot.GetLocation() - Animated;
			const double Reach = FootPinReach * (FVector::Dist(Hip, Knee) + FVector::Dist(Knee, Foot.GetLocation()));
			const FVector HipsForward = ARMovement::ChestForward(Pose.GetComponentSpaceTransform(Legs[0][0]).GetLocation(), Pose.GetComponentSpaceTransform(Legs[1][0]).GetLocation());
			const FVector Pole = bStands ? Knee - HipsForward * FootPinKneeBackCm : (Hip + Ankle) * 0.5 + (HipsForward + FVector::UpVector) * FootPinKneeCm;
			SolveLimb(Local, Pose, Leg[0], Leg[1], Leg[2], Hip + (Ankle - Hip).GetClampedToMaxSize(Reach), Pole, Foot.GetRotation(), Pin.Alpha);

			FCSPose<FCompactPose> Pinned;
			Pinned.InitPose(Local);
			const FTransform Swung = Pinned.GetComponentSpaceTransform(Leg[2]);
			const FVector Before = Pin.Ankle.Get(Foot.GetLocation() - Hip);
			const FVector Step = Swung.GetLocation() - Hip - Before;
			const FVector Allowed = Step.GetClampedToMaxSize(FootPinMaxSpeed * GetDeltaSeconds());
			Pin.Ankle = Before + Allowed;
			if (Allowed != Step)
			{
				SolveLimb(Local, Pinned, Leg[0], Leg[1], Leg[2], Hip + *Pin.Ankle, Pinned.GetComponentSpaceTransform(Leg[1]).GetLocation(), Swung.GetRotation());
			}
		}

		void SmoothAirLegs(FCompactPose& Local)
		{
			if (AirLegAlpha <= 0.f)
			{
				bHasAirLeg = false;
				return;
			}
			const FBoneContainer& Bones = Local.GetBoneContainer();
			const float Follow = 1.f - FMath::Exp(-GetDeltaSeconds() / AirLegSmoothSeconds);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				for (int32 Joint = 0; Joint < 4; ++Joint)
				{
					const int32 Index = Bones.GetPoseBoneIndexForBoneName(AirLegBone[Side][Joint]);
					const FCompactPoseBoneIndex Bone = Index != INDEX_NONE ? Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)) : FCompactPoseBoneIndex(INDEX_NONE);
					if (!Bone.IsValid())
					{
						continue;
					}
					const FQuat Animated = Local[Bone].GetRotation();
					FQuat& Smoothed = AirLeg[Side][Joint];
					Smoothed = bHasAirLeg ? FQuat::Slerp(Smoothed, Animated, Follow).GetNormalized() : Animated;
					Local[Bone].SetRotation(FQuat::Slerp(Animated, Smoothed, AirLegAlpha).GetNormalized());
				}
			}
			bHasAirLeg = true;
		}

		/** Standing with a pistol the body turns without a clip: the feet stay on the ground and step after it (FARTurnSteps) instead of sliding round. */
		void StepFeet(FCompactPose& Local)
		{
			FCompactPoseBoneIndex Leg[2][3];
			if (TurnStepAlpha <= 0.f || !FindLegs(Local, Leg))
			{
				TurnSteps.Reset();
				return;
			}
			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Local);
			const FTransform& Component = GetComponentTransform();
			const FTransform Animated[2] = {Pose.GetComponentSpaceTransform(Leg[0][2]) * Component, Pose.GetComponentSpaceTransform(Leg[1][2]) * Component};
			TurnSteps.Update(Animated, GetDeltaSeconds());
			const FTransform Feet[2] = {TurnSteps.Foot[0].GetRelativeTransform(Component), TurnSteps.Foot[1].GetRelativeTransform(Component)};
			PlaceFeet(Local, Pose, Leg, Feet, TurnStepAlpha);
		}

		/** Moves each foot up or down until its lowest point is where ARMovement::CrouchSoleHeight has it; the knee keeps its plane. */
		void PutSolesOnFloor(FCompactPose& Local) const
		{
			FCompactPoseBoneIndex Leg[2][3];
			if ((SoleAlpha[0] <= 0.f && SoleAlpha[1] <= 0.f) || !FindLegs(Local, Leg))
			{
				return;
			}
			TRACE_CPUPROFILER_EVENT_SCOPE(ARPose_CrouchedFeet);
			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Local);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FCompactPoseBoneIndex Ball = FindBone(Local, BallBone[Side]);
				if (SoleAlpha[Side] <= 0.f || !Ball.IsValid())
				{
					continue;
				}
				const FPlane Floor = SoleFloor[Side].TransformBy(GetComponentTransform().ToInverseMatrixWithScale());
				const double Mirror = Side == 0 ? 1.0 : -1.0;
				const FTransform Foot = Pose.GetComponentSpaceTransform(Leg[Side][2]);
				const FTransform BallAt = Pose.GetComponentSpaceTransform(Ball);
				const double Height = FMath::Min3(Floor.PlaneDot(Foot.TransformPosition(HeelSole * Mirror)),
					Floor.PlaneDot(BallAt.TransformPosition(BallSole * Mirror)), Floor.PlaneDot(BallAt.TransformPosition(ToeSole * Mirror)));
				const double Target = bOnlyLiftsSoles ? FMath::Max(Height, 0.0) : ARMovement::CrouchSoleHeight(Height);
				const FVector Move = Floor.GetNormal() * (SoleAlpha[Side] * (Target - Height));
				const FVector Knee = Pose.GetComponentSpaceTransform(Leg[Side][1]).GetLocation();
				SolveLimb(Local, Pose, Leg[Side][0], Leg[Side][1], Leg[Side][2], Foot.GetLocation() + Move, Knee, Foot.GetRotation());
			}
		}

		static bool FindLegs(const FCompactPose& Local, FCompactPoseBoneIndex (&Leg)[2][3])
		{
			bool bAll = true;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				Leg[Side][0] = FindBone(Local, ThighBone[Side]);
				Leg[Side][1] = FindBone(Local, CalfBone[Side]);
				Leg[Side][2] = FindBone(Local, FootBone[Side]);
				bAll &= Leg[Side][0].IsValid() && Leg[Side][1].IsValid() && Leg[Side][2].IsValid();
			}
			return bAll;
		}

		/** Solves both legs to Feet (component space). Knees towards where the hips face: a nearly straight knee has no bend of its own to keep. */
		static void PlaceFeet(FCompactPose& Local, FCSPose<FCompactPose>& Pose, const FCompactPoseBoneIndex (&Leg)[2][3], const FTransform (&Feet)[2], float Alpha = 1.f)
		{
			const FVector HipsForward = ARMovement::ChestForward(Pose.GetComponentSpaceTransform(Leg[0][0]).GetLocation(), Pose.GetComponentSpaceTransform(Leg[1][0]).GetLocation());
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FVector Knee = Pose.GetComponentSpaceTransform(Leg[Side][1]).GetLocation();
				SolveLimb(Local, Pose, Leg[Side][0], Leg[Side][1], Leg[Side][2], Feet[Side].GetLocation(), Knee + HipsForward * 30.f, Feet[Side].GetRotation(), Alpha);
			}
		}

		/** Within the ledge's width: past its ends there is nothing to keep out of. */
		bool IsWithinLedgeWidth(const FVector& Point) const
		{
			const FVector Across = FVector::CrossProduct(Axis, FVector::UpVector);
			return FMath::Abs((Point - LedgeBox.GetCenter()).Dot(Across)) <= FMath::Abs(LedgeBox.GetExtent().Dot(Across));
		}

		void ClearChain(FCompactPose& Local, FCSPose<FCompactPose>& Pose, FName TipName, FVector* OutFootDelta) const
		{
			const FBoneContainer& Bones = Local.GetBoneContainer();
			const int32 Index = Bones.GetPoseBoneIndexForBoneName(TipName);
			if (Index == INDEX_NONE)
			{
				return;
			}
			const FCompactPoseBoneIndex Tip = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index));
			if (!Tip.IsValid())
			{
				return;
			}
			// Mannequin hierarchy: thigh/calf/foot/ball or upperarm/lowerarm/hand.
			auto Parent = [&](FCompactPoseBoneIndex Bone)
			{
				return Bone.GetInt() > 0 ? Local.GetParentBoneIndex(Bone) : FCompactPoseBoneIndex(INDEX_NONE);
			};
			const FCompactPoseBoneIndex End = OutFootDelta ? Parent(Tip) : Tip;
			const FCompactPoseBoneIndex Joint = Parent(End);
			const FCompactPoseBoneIndex Base = Parent(Joint);
			const FCompactPoseBoneIndex Anchor = Parent(Base);
			if (!Anchor.IsValid())
			{
				return;
			}
			const FTransform& Component = GetComponentTransform();
			auto World = [&](FCompactPoseBoneIndex Bone)
			{
				return Pose.GetComponentSpaceTransform(Bone) * Component;
			};
			const FTransform A = World(Base);
			const FTransform B = World(Joint);
			const FTransform C = World(End);
			const FVector Root = A.GetLocation();
			const FVector Bend = B.GetLocation();
			const FVector Effector = C.GetLocation();
			const FVector Toe = World(Tip).GetLocation();
			if (!IsWithinLedgeWidth(Root))
			{
				return;
			}
			const FVector NewBend = OutFootDelta
				? ARParkour::ClearThigh(LedgeBox, Axis, Root, Bend)
				: ARParkour::ClearLedge(LedgeBox, Axis, Root, Bend);
			// Keep the effector as close to its planted position as the lower bone length allows.
			const FVector Reach = NewBend + (Effector - NewBend).GetSafeNormal() * (Effector - Bend).Size();
			FVector Target = ARParkour::ClearLedge(LedgeBox, Axis, NewBend, Reach);
			const FVector BallOffset = Toe - Effector;
			if (OutFootDelta && !ARParkour::ClearLedge(LedgeBox, Axis, Target, Target + BallOffset).Equals(Target + BallOffset))
			{
				Target = ARParkour::ClearLedge(LedgeBox, Axis, NewBend, Reach, BallOffset);
			}
			const double BendMove = (NewBend - Bend).Size();
			const double EndMove = (Target - Effector).Size();
			if (!ARParkour::ShouldApplyClearance(OutFootDelta != nullptr, BendMove, EndMove, MaxFootLiftCm))
			{
				return;
			}
			if (OutFootDelta && BendMove >= UE_KINDA_SMALL_NUMBER)
			{
				UE_LOG(LogParkourClearance, Verbose, TEXT("%s top %.1f knee %.2f ankle %.2f cm, hip %s knee %s -> %s"),
					*TipName.ToString(), LedgeBox.Max.Z, BendMove, EndMove, *Root.ToString(), *Bend.ToString(), *NewBend.ToString());
			}
			// Only rotations change. Preserve the world orientation of the hand or foot.
			const FQuat Upper = FQuat::FindBetweenNormals((Bend - Root).GetSafeNormal(), (NewBend - Root).GetSafeNormal()) * A.GetRotation();
			const FQuat Lower = FQuat::FindBetweenNormals((Effector - Bend).GetSafeNormal(), (Target - NewBend).GetSafeNormal()) * B.GetRotation();
			Local[Base].SetRotation(World(Anchor).GetRotation().Inverse() * Upper);
			Local[Joint].SetRotation(Upper.Inverse() * Lower);
			Local[End].SetRotation(Lower.Inverse() * C.GetRotation());
			if (OutFootDelta)
			{
				*OutFootDelta = Component.InverseTransformVector(Target - Effector);
			}
		}

		/** The fingers reach past a wrist that is clear: turns each hand about its wrist until the fingertips are out of the ledge too. */
		void ClearFingers(FCompactPose& Local)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(ARPose_ClearFingers);
			const FTransform& Component = GetComponentTransform();
			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Local);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FCompactPoseBoneIndex Hand = FindBone(Local, HandBone[Side]);
				const FCompactPoseBoneIndex Finger = FindBone(Local, FingerBone[Side]);
				if (!Hand.IsValid() || !Finger.IsValid())
				{
					HandTurn[Side] = FQuat::Identity;
					continue;
				}
				const FTransform HandAt = Pose.GetComponentSpaceTransform(Hand) * Component;
				const FVector Wrist = HandAt.GetLocation();
				const FTransform FingerAt = Pose.GetComponentSpaceTransform(Finger) * Component;
				FQuat Needed = FQuat::Identity;
				if (bClearFingers && LedgeBox.IsValid && IsWithinLedgeWidth(Wrist))
				{
					const FVector Tip = FingerAt.TransformPosition(FingerAxis[Side] * FingertipCm);
					Needed = FQuat::FindBetweenVectors(Tip - Wrist, ARParkour::ClearLedge(LedgeBox.ExpandBy(-FingerBoxInsetCm), Axis, Wrist, Tip) - Wrist);
				}
				HandTurn[Side] = ARParkour::EaseHandTurn(HandTurn[Side], Needed, GetDeltaSeconds());
				const FTransform Forearm = Pose.GetComponentSpaceTransform(Local.GetParentBoneIndex(Hand)) * Component;
				const FQuat Turn = ARParkour::LimitWristBend(Wrist - Forearm.GetLocation(), FingerAt.GetLocation() - Wrist, HandTurn[Side]);
				Local[Hand].SetRotation(Forearm.GetRotation().Inverse() * Turn * HandAt.GetRotation());
			}
		}

		/**
		 * A shoulder closer to the wall than ShoulderWallGapCm (a turn can swing the body that far over the capsule's edge): the pelvis,
		 * and with it the whole body, moves out by the difference, and each leg is solved back to where its foot stood.
		 */
		template <typename FGapFunction>
		void MoveBodyOffWall(FCompactPose& Local, const FVector& Normal, const FGapFunction& Gap) const
		{
			const FCompactPoseBoneIndex Pelvis = FindBone(Local, PelvisBone);
			const FCompactPoseBoneIndex Shoulder[2] = {FindBone(Local, UpperArmBone[0]), FindBone(Local, UpperArmBone[1])};
			if (!Pelvis.IsValid() || Pelvis.GetInt() == 0 || !Shoulder[0].IsValid() || !Shoulder[1].IsValid())
			{
				return;
			}
			FCSPose<FCompactPose> Before;
			Before.InitPose(Local);
			const float Nearest = FMath::Min(Gap(Before.GetComponentSpaceTransform(Shoulder[0]).GetLocation()), Gap(Before.GetComponentSpaceTransform(Shoulder[1]).GetLocation()));
			const float Push = WallAlpha * FMath::Max(ShoulderWallGapCm - Nearest, 0.f);
			if (Push <= UE_KINDA_SMALL_NUMBER)
			{
				return;
			}
			FCompactPoseBoneIndex Leg[2][3];
			FTransform FootBefore[2];
			const bool bLegs = FindLegs(Local, Leg);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				FootBefore[Side] = bLegs ? Before.GetComponentSpaceTransform(Leg[Side][2]) : FTransform::Identity;
			}
			const FTransform Parent = Before.GetComponentSpaceTransform(Local.GetParentBoneIndex(Pelvis));
			Local[Pelvis].AddToTranslation(Parent.InverseTransformVectorNoScale(Normal * Push));
			if (!bLegs)
			{
				return;
			}
			FCSPose<FCompactPose> Moved;
			Moved.InitPose(Local);
			PlaceFeet(Local, Moved, Leg, FootBefore);
		}

		/** Leans the spine back until the head is HeadWallGapCm out of the wall, then pulls each arm and leg out of it (two-bone IK). */
		void ClearWall(FCompactPose& Local) const
		{
			auto Find = [&](FName Name) { return FindBone(Local, Name); };
			// Component space throughout: the mesh only turns about Z, so Z stays up.
			const FTransform& Component = GetComponentTransform();
			const FVector Point = Component.InverseTransformPosition(WallPoint);
			const FVector Normal = Component.InverseTransformVectorNoScale(WallNormal).GetSafeNormal2D();
			auto Gap = [&](const FVector& Location) { return static_cast<float>(FVector::DotProduct(Location - Point, Normal)); };

			MoveBodyOffWall(Local, Normal, Gap);

			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Local);
			FCompactPoseBoneIndex Spine[5];
			const FCompactPoseBoneIndex Head = Find(HeadBone);
			if (Head.IsValid() && FindSpine(Local, Spine))
			{
				const FVector HeadAt = HeadCentre(Pose.GetComponentSpaceTransform(Head));
				// The middle of the chain stands for the five pivots the lean is spread over.
				const FVector Pivot = Pose.GetComponentSpaceTransform(Spine[2]).GetLocation();
				// The limit counts from the animated pose, before LeanIntoWall.
				const float Lean = WallAlpha * ARMovement::LeanAwayFromWall(HeadAt - Pivot, Normal, HeadWallGapCm - Gap(HeadAt),
					FMath::DegreesToRadians(MaxWallLeanDegrees) + LeanAngle);
				if (Lean > UE_KINDA_SMALL_NUMBER)
				{
					TurnChain(Local, Pose, Spine, FVector::CrossProduct(FVector::UpVector, Normal).GetSafeNormal(), Lean);
				}
			}

			// Each limb: upper bone, joint, end bone, an optional tip carried by the end (the ball of the foot), and the gaps they keep.
			struct FLimb { FName Upper, Joint, End, Tip; float EndGap, JointGap, TipGap; };
			const FLimb Limbs[4] = {
				{UpperArmBone[0], LowerArmBone[0], HandBone[0], NAME_None, ArmWallGapCm, ArmWallGapCm, 0.f},
				{UpperArmBone[1], LowerArmBone[1], HandBone[1], NAME_None, ArmWallGapCm, ArmWallGapCm, 0.f},
				{ThighBone[0], CalfBone[0], FootBone[0], BallBone[0], AnkleWallGapCm, KneeWallGapCm, BallWallGapCm},
				{ThighBone[1], CalfBone[1], FootBone[1], BallBone[1], AnkleWallGapCm, KneeWallGapCm, BallWallGapCm}};
			for (const FLimb& Limb : Limbs)
			{
				const FCompactPoseBoneIndex Upper = Find(Limb.Upper);
				const FCompactPoseBoneIndex Joint = Find(Limb.Joint);
				const FCompactPoseBoneIndex End = Find(Limb.End);
				const FCompactPoseBoneIndex Tip = Limb.Tip.IsNone() ? FCompactPoseBoneIndex(INDEX_NONE) : Find(Limb.Tip);
				if (!Upper.IsValid() || !Joint.IsValid() || !End.IsValid() || Upper.GetInt() == 0)
				{
					continue;
				}
				const FVector Bend = Pose.GetComponentSpaceTransform(Joint).GetLocation();
				const FTransform C = Pose.GetComponentSpaceTransform(End);
				const float TipIn = Tip.IsValid() ? Limb.TipGap - Gap(Pose.GetComponentSpaceTransform(Tip).GetLocation()) : 0.f;
				const float EndIn = FMath::Max(Limb.EndGap - Gap(C.GetLocation()), TipIn);
				const float JointIn = Limb.JointGap - Gap(Bend);
				if (EndIn <= 0.f && JointIn <= 0.f)
				{
					continue;
				}
				if (Tip.IsValid())
				{
					// Legs turn whole about the hip: a two-bone solve flips a nearly straight knee from frame to frame.
					const FTransform A = Pose.GetComponentSpaceTransform(Upper);
					const FQuat Swing = ARMovement::SwingOutOfWall(Bend - A.GetLocation(), C.GetLocation() - A.GetLocation(), Normal,
						FMath::Max(JointIn, 0.f) * WallAlpha, FMath::Max(EndIn, 0.f) * WallAlpha);
					const FQuat UpperRotation = Swing * A.GetRotation();
					const FQuat JointRotation = Swing * Pose.GetComponentSpaceTransform(Joint).GetRotation();
					Local[Upper].SetRotation(Pose.GetComponentSpaceTransform(Local.GetParentBoneIndex(Upper)).GetRotation().Inverse() * UpperRotation);
					Local[End].SetRotation(JointRotation.Inverse() * C.GetRotation());
					continue;
				}
				const FVector Target = C.GetLocation() + Normal * (FMath::Max(EndIn, 0.f) * WallAlpha);
				// A joint in the wall bends the limb away from it, more the deeper it is; otherwise the limb keeps its plane.
				const FVector Pole = Bend + Normal * (30.f * WallAlpha * FMath::Clamp(JointIn / PoleRampCm, 0.f, 1.f));
				// The hand or foot keeps its orientation, so the ball moves with the foot.
				SolveLimb(Local, Pose, Upper, Joint, End, Target, Pole, C.GetRotation());
			}
		}

		/**
		 * The upper-body slot blends in mesh space, so a power clip's chest facing shows over whatever the legs do (a fast turn, a stop):
		 * the chest's twist off the hips (clavicle line against thigh line) is held to ARMovement::LimitTwist, turned back over the spine.
		 * With a pistol (bPistol) the head stays where it was and both hands turn to the camera's aim. Otherwise only the right arm keeps its
		 * direction: it points at the held prop and pushes the throw.
		 */
		void LimitWaistTwist(FCompactPose& Local, float Alpha, float KneeDegrees, float MaxDegrees, bool bPistol) const
		{
			FCompactPoseBoneIndex Spine[5];
			const FCompactPoseBoneIndex Thigh[2] = {FindBone(Local, ThighBone[0]), FindBone(Local, ThighBone[1])};
			const FCompactPoseBoneIndex Clavicle[2] = {FindBone(Local, ClavicleBone[0]), FindBone(Local, ClavicleBone[1])};
			const FCompactPoseBoneIndex ThrowArm = FindBone(Local, UpperArmBone[1]);
			if (Alpha <= 0.f || !FindSpine(Local, Spine) || !Thigh[0].IsValid() || !Thigh[1].IsValid() || !Clavicle[0].IsValid() || !Clavicle[1].IsValid())
			{
				return;
			}
			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Local);
			auto LineYaw = [&](FCompactPoseBoneIndex Left, FCompactPoseBoneIndex Right)
			{
				const FVector Across = Pose.GetComponentSpaceTransform(Right).GetLocation() - Pose.GetComponentSpaceTransform(Left).GetLocation();
				return FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(Across.Y, Across.X)));
			};
			const float Twist = FMath::FindDeltaAngleDegrees(LineYaw(Thigh[0], Thigh[1]), LineYaw(Clavicle[0], Clavicle[1]));
			const float Back = Alpha * (ARMovement::LimitTwist(Twist, KneeDegrees, MaxDegrees) - Twist);
			if (FMath::Abs(Back) < 0.01f && !bPistol)
			{
				return;
			}
			FCSPose<FCompactPose> Before = Pose;
			TurnChain(Local, Pose, Spine, FVector::UpVector, FMath::DegreesToRadians(Back));
			if (bPistol)
			{
				// The clips aim level and ahead of the root bone. While the body still turns to the camera the arms only lead it a little:
				// all the way, they would reach through the back.
				const FVector Ahead = Pose.GetComponentSpaceTransform(FCompactPoseBoneIndex(0)).GetRotation().RotateVector(FVector::RightVector).GetSafeNormal2D();
				const FRotator Aim = PistolAim.Rotation();
				const double AheadYaw = Ahead.Rotation().Yaw;
				const double Yaw = AheadYaw + FMath::Clamp(FMath::FindDeltaAngleDegrees(AheadYaw, Aim.Yaw), -PistolSwingMaxDegrees, PistolSwingMaxDegrees);
				const FQuat Swing = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Ahead, FRotator(Aim.Pitch, Yaw, 0.0).Vector()), Alpha);
				KeepAim(Local, Pose, Before, FMath::DegreesToRadians(-Back), Swing);
				return;
			}
			if (ThrowArm.IsValid() && ThrowArm.GetInt() > 0)
			{
				const FQuat Kept = FQuat(FVector::UpVector, FMath::DegreesToRadians(-Back)) * Pose.GetComponentSpaceTransform(ThrowArm).GetRotation();
				Local[ThrowArm].SetRotation(Pose.GetComponentSpaceTransform(Local.GetParentBoneIndex(ThrowArm)).GetRotation().Inverse() * Kept);
			}
		}

		void LimitWaistTwists(FCompactPose& Local) const
		{
			const float PistolMax = CVarPistolTwistMax.GetValueOnAnyThread();
			LimitWaistTwist(Local, PistolTwistAlpha, PistolMax * 0.5f, PistolMax, true);
			LimitWaistTwist(Local, TwistAlpha, TwistKneeDegrees, TwistMaxDegrees, false);
		}

		/** Turns the head back by Angle over the neck and puts both hands where they were in Before, swung about the shoulders, the elbows bent the same way. */
		void KeepAim(FCompactPose& Local, FCSPose<FCompactPose>& Pose, FCSPose<FCompactPose>& Before, float Angle, const FQuat& Swing) const
		{
			const FCompactPoseBoneIndex Neck[3] = {FindBone(Local, NeckBone[0]), FindBone(Local, NeckBone[1]), FindBone(Local, NeckBone[2])};
			if (Neck[0].IsValid() && Neck[1].IsValid() && Neck[2].IsValid())
			{
				TurnChain(Local, Pose, Neck, FVector::UpVector, Angle);
			}
			const FCompactPoseBoneIndex Shoulder[2] = {FindBone(Local, UpperArmBone[0]), FindBone(Local, UpperArmBone[1])};
			if (!Shoulder[0].IsValid() || !Shoulder[1].IsValid())
			{
				return;
			}
			const FVector Pivot = (Before.GetComponentSpaceTransform(Shoulder[0]).GetLocation() + Before.GetComponentSpaceTransform(Shoulder[1]).GetLocation()) * 0.5;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FCompactPoseBoneIndex Upper = Shoulder[Side];
				const FCompactPoseBoneIndex Lower = FindBone(Local, LowerArmBone[Side]);
				const FCompactPoseBoneIndex Hand = FindBone(Local, HandBone[Side]);
				if (!Lower.IsValid() || !Hand.IsValid())
				{
					continue;
				}
				auto Swung = [&](FCompactPoseBoneIndex Bone) { return Pivot + Swing.RotateVector(Before.GetComponentSpaceTransform(Bone).GetLocation() - Pivot); };
				const FTransform Kept(Swing * Before.GetComponentSpaceTransform(Hand).GetRotation(), Swung(Hand));
				const FVector Bend = (Swung(Lower) - (Swung(Upper) + Kept.GetLocation()) * 0.5).GetSafeNormal();
				const FVector NewMiddle = (Pose.GetComponentSpaceTransform(Upper).GetLocation() + Kept.GetLocation()) * 0.5;
				SolveLimb(Local, Pose, Upper, Lower, Hand, Kept.GetLocation(), NewMiddle + Bend * 30.0, Kept.GetRotation());
			}
		}

		/** Leans the upper body LeanAngle into the wall. */
		void LeanIntoWall(FCompactPose& Local) const
		{
			FCompactPoseBoneIndex Spine[5];
			if (LeanAngle <= 0.f || !FindSpine(Local, Spine))
			{
				return;
			}
			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Local);
			const FTransform& Component = GetComponentTransform();
			const FVector Normal = Component.InverseTransformVectorNoScale(TouchNormal).GetSafeNormal2D();
			float Angle = LeanAngle;
			const FCompactPoseBoneIndex Head = FindBone(Local, HeadBone);
			if (Head.IsValid())
			{
				// Only as far as the head stays HeadWallGapCm out: a running hit leans in while the clearance has barely faded in.
				const FVector HeadAt = HeadCentre(Pose.GetComponentSpaceTransform(Head));
				const FVector WallAt = Component.InverseTransformPosition(TouchTarget[0]) - Normal * TouchOffCm;
				const float Room = static_cast<float>(FVector::DotProduct(HeadAt - WallAt, Normal)) - HeadWallGapCm;
				Angle = ARMovement::LeanAwayFromWall(HeadAt - Pose.GetComponentSpaceTransform(Spine[2]).GetLocation(), -Normal, Room, LeanAngle);
			}
			if (Angle > UE_KINDA_SMALL_NUMBER)
			{
				TurnChain(Local, Pose, Spine, FVector::CrossProduct(FVector::UpVector, Normal).GetSafeNormal(), -Angle);
			}
		}

		/** The run clips swing the hands below the view, palms in: both arms are solved to ARFirstPerson::HandInView, with the back of the hand to the eyes. */
		void BringHandsIntoView(FCompactPose& Local)
		{
			if (EyeHandAlpha <= 0.f)
			{
				HandSwing[0] = HandSwing[1] = {};
				return;
			}
			constexpr double MostReach = 0.92;
			constexpr double TrailSpeed = 11.0;
			constexpr double AirSwingsPerSecond = 10.0;
			constexpr double SwayPerSecond = 1.3;
			// Out to the side, so that the forearm comes into the picture at a slant.
			const FVector ElbowFromMiddle(0.0, 24.0, -20.0);
			HandSeconds += GetDeltaSeconds();
			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Local);
			double ClipX[2] = {0.0, 0.0};
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FCompactPoseBoneIndex End = FindBone(Local, HandBone[Side]);
				ClipX[Side] = End.IsValid() ? Eyes.InverseTransformPosition(Pose.GetComponentSpaceTransform(End).GetLocation()).X : 0.0;
			}
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FCompactPoseBoneIndex Upper = FindBone(Local, UpperArmBone[Side]);
				const FCompactPoseBoneIndex Joint = FindBone(Local, LowerArmBone[Side]);
				const FCompactPoseBoneIndex End = FindBone(Local, HandBone[Side]);
				if (!Upper.IsValid() || !Joint.IsValid() || !End.IsValid() || Upper.GetInt() == 0)
				{
					continue;
				}
				const FVector Outward(1.0, Side == 0 ? -1.0 : 1.0, 1.0);
				const FVector Root = Pose.GetComponentSpaceTransform(Upper).GetLocation();
				const FVector Bend = Pose.GetComponentSpaceTransform(Joint).GetLocation();
				const FTransform Hand = Pose.GetComponentSpaceTransform(End);
				const double Arm = FVector::Dist(Root, Bend) + FVector::Dist(Bend, Hand.GetLocation());
				const double Run = ARFirstPerson::RunSwing(HandSwing[Side].Update(ClipX[Side], GetDeltaSeconds() * (1.0 - EyeHandAir)));
				const double Air = ARFirstPerson::AirSwing(ClipX[Side], ClipX[1 - Side], EyeHandFall);
				HandAir[Side] = EyeHandAir > 0.f ? FMath::FInterpConstantTo(HandAir[Side], Air, GetDeltaSeconds(), AirSwingsPerSecond) : Run;
				const double Swing = FMath::Lerp(Run, HandAir[Side], double(EyeHandAir));
				HandTrail[Side] = FMath::FInterpTo(HandTrail[Side], Swing, GetDeltaSeconds(), TrailSpeed);
				// The clip repeats itself to the millimetre, which looks mechanical this near.
				const float SwayAt = HandSeconds * SwayPerSecond + Side * 20.0;
				const FVector Sway(FMath::PerlinNoise1D(SwayAt + 100.f), FMath::PerlinNoise1D(SwayAt), FMath::PerlinNoise1D(SwayAt + 50.f));
				const ARFirstPerson::FSeenHand Seen = ARFirstPerson::HandInView(Swing, HandTrail[Side], EyeHandAir, Sway);
				// The hand is blended and not the turns of the arm: those take it round in a wide arc.
				const FVector Target = FMath::Lerp(Hand.GetLocation(), Root + (Eyes.TransformPosition(Seen.Wrist * Outward) - Root).GetClampedToMaxSize(MostReach * Arm), EyeHandAlpha);
				const FVector Pole = FMath::Lerp(Bend, (Root + Target) * 0.5 + Eyes.TransformVectorNoScale(ElbowFromMiddle * Outward), EyeHandAlpha);
				const FQuat Turned = ARMovement::PalmOnWall(PalmAxis[Side], FingerAxis[Side], Eyes.TransformVectorNoScale(Seen.Back * Outward), Eyes.TransformVectorNoScale(Seen.Fingers * Outward));
				SolveLimb(Local, Pose, Upper, Joint, End, Target, Pole, FQuat::Slerp(Hand.GetRotation(), Turned, EyeHandAlpha));
				OpenFingers(Local, Side, HandTrail[Side]);
			}
		}

		/** The clips run with half-closed hands, which look like claws from this near: these open on the way up (Trail, 0 to 1). */
		void OpenFingers(FCompactPose& Local, int32 Side, double Trail) const
		{
			// The rest keeps a little of the clip's life in the fingers.
			constexpr float OpenShare = 0.9f;
			// Degrees per joint, from the knuckle out. The fingers of the reference pose are slightly bent: this much straightens them.
			constexpr double Straighten[3] = {20.0, 12.0, 6.0};
			constexpr double LowCurl[3] = {10.0, 14.0, 6.0};
			// A relaxed hand bends each finger more than the one before, most at the middle joint.
			constexpr double Curl[4][3] = {{6.0, 11.0, 4.0}, {8.0, 15.0, 6.0}, {11.0, 19.0, 8.0}, {14.0, 23.0, 10.0}};
			// The fingers of the reference pose are spread: this much from one to the next brings them together.
			const double TogetherDegrees = FMath::Lerp(6.0, 3.0, double(EyeHandAir));
			// The thumb towards the first finger, then bent a little: standing off, it makes pincers of the hand.
			const double ThumbTurn[3] = {FMath::Lerp(-20.0, -10.0, double(EyeHandAir)), -6.0, -3.0};
			const auto Open = [&](FName Name, const FQuat& Turn)
			{
				const FCompactPoseBoneIndex Bone = FindBone(Local, Name);
				if (Bone.IsValid())
				{
					const FQuat Opened = Local.GetBoneContainer().GetRefPoseTransform(Bone).GetRotation() * Turn;
					Local[Bone].SetRotation(FQuat::Slerp(Local[Bone].GetRotation(), Opened, EyeHandAlpha * OpenShare));
				}
			};
			for (int32 Part = 0; Part < 3; ++Part)
			{
				Open(ThumbBone[Side][Part], FQuat(Part == 0 ? FVector::YAxisVector : FVector::ZAxisVector, FMath::DegreesToRadians(ThumbTurn[Part])));
				for (int32 Finger = 0; Finger < 4; ++Finger)
				{
					const double Aside = Part == 0 ? (Finger - 1.5) * TogetherDegrees : 0.0;
					const double Bend = Straighten[Part] - Curl[Finger][Part] - LowCurl[Part] * (1.0 - Trail);
					Open(OpenFingerBone[Side][Finger][Part], FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Bend)) * FQuat(FVector::YAxisVector, FMath::DegreesToRadians(Aside)));
				}
			}
		}

		/** Puts each hand flat on the wall at TouchTarget, the elbow towards TouchElbow, blended by its HandAlpha. */
		void TouchWall(FCompactPose& Local) const
		{
			const FTransform& Component = GetComponentTransform();
			const FVector Normal = Component.InverseTransformVectorNoScale(TouchNormal);
			FCSPose<FCompactPose> Pose;
			Pose.InitPose(Local);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const float Alpha = HandAlpha[Side];
				const FCompactPoseBoneIndex Upper = FindBone(Local, UpperArmBone[Side]);
				const FCompactPoseBoneIndex Joint = FindBone(Local, LowerArmBone[Side]);
				const FCompactPoseBoneIndex End = FindBone(Local, HandBone[Side]);
				if (Alpha <= 0.f || !Upper.IsValid() || !Joint.IsValid() || !End.IsValid() || Upper.GetInt() == 0)
				{
					continue;
				}
				const FTransform C = Pose.GetComponentSpaceTransform(End);
				const FVector Root = Pose.GetComponentSpaceTransform(Upper).GetLocation();
				const FVector Bend = Pose.GetComponentSpaceTransform(Joint).GetLocation();
				// A wall still out of reach gets the hands up with the elbows bent, not the arms thrust out straight.
				const double MaxReach = TouchMaxReach * ((Bend - Root).Size() + (C.GetLocation() - Bend).Size());
				const FVector Target = Root + (Component.InverseTransformPosition(TouchTarget[Side]) - Root).GetClampedToMaxSize(MaxReach);
				const FQuat Flat = ARMovement::PalmOnWall(PalmAxis[Side], FingerAxis[Side], Normal, Component.InverseTransformVectorNoScale(TouchFingers[Side]));
				// The elbow goes out and down from the shoulder, wherever the animation has it this frame.
				const FVector Pole = Root + Component.InverseTransformVectorNoScale(TouchElbow[Side]) * 40.f + (Target - Root) * 0.5;
				SolveLimb(Local, Pose, Upper, Joint, End, Target, Pole, Flat, Alpha);
			}
		}
	};
}

FAnimInstanceProxy* UARParkourIKAnimInstance::CreateAnimInstanceProxy()
{
	return new FParkourIKProxy(this);
}

const FName UARParkourIKAnimInstance::MeshPostProcessTag(TEXT("MeshPostProcess"));

void UARParkourIKAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	// This blueprint overrides the mesh's own post process, which moves the twist and corrective bones.
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const USkeletalMesh* Asset = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
	const TSubclassOf<UAnimInstance> Own = Asset ? Asset->GetPostProcessAnimBlueprint() : nullptr;
	LinkAnimGraphByTag(MeshPostProcessTag, Own && Own->IsChildOf(StaticClass()) ? nullptr : Own);
}

void UARParkourIKAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	WeightL = 0.f;
	WeightR = 0.f;

	const AActor* Owner = GetOwningActor();
	const UARParkourIKComponent* IK = Owner ? Owner->FindComponentByClass<UARParkourIKComponent>() : nullptr;
	const USkeletalMeshComponent* Mesh = GetOwningComponent();
	// The post-process instance is not the mesh's main instance; the montage plays in the main one.
	const UAnimInstance* Main = Mesh ? Mesh->GetAnimInstance() : nullptr;

	const bool bActive = IK && IK->IsActive() && Main;
	FParkourIKProxy& Proxy = GetProxyOnGameThread<FParkourIKProxy>();
	Proxy.LedgeBox.Init();
	Proxy.bClearFingers = CVarFingerClear.GetValueOnGameThread() != 0;
	if (bActive && IK->UsesLedgeClearance() && IK->GetLedge())
	{
		const FVector Inward = IK->GetInward();
		Proxy.Axis = FMath::Abs(Inward.X) >= FMath::Abs(Inward.Y) ? FVector::ForwardVector : FVector::RightVector;
		Proxy.LedgeBox = IK->GetLedgeBox();
	}
	if (bActive)
	{
		FVector Target;
		IK->GetHand(0, Main, Target, WeightL);
		HandTargetL = FTransform(Target);
		IK->GetHand(1, Main, Target, WeightR);
		HandTargetR = FTransform(Target);
		LimitHandReach(0, DeltaSeconds);
		LimitHandReach(1, DeltaSeconds);
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		UpdateFoot(Side, bActive ? IK : nullptr, DeltaSeconds);
		UpdateHandPush(Side, bActive ? IK : nullptr, DeltaSeconds);
	}
	UpdateUnfold(IK, Main, DeltaSeconds);
	UpdateFootPin(0, IK, Main, DeltaSeconds);
	UpdateFootPin(1, IK, Main, DeltaSeconds);
	UpdateWallClearance(bActive, DeltaSeconds);
	UpdateAirLegs(bActive, DeltaSeconds);
	UpdateSoles(bActive, DeltaSeconds);
	UpdateWaistTwist(bActive, DeltaSeconds);
	UpdateHandsInView(DeltaSeconds);
}

void UARParkourIKAnimInstance::UpdateHandsInView(float DeltaSeconds)
{
	constexpr float InSeconds = 0.35f;
	constexpr float OutSeconds = 0.2f;
	constexpr float LandedSeconds = 0.6f;
	const ACharacter* Character = Cast<ACharacter>(GetOwningActor());
	const UARFirstPersonViewComponent* View = Character ? Character->FindComponentByClass<UARFirstPersonViewComponent>() : nullptr;
	const TOptional<FTransform> Eyes = View ? View->GetEyesForHands() : TOptional<FTransform>();
	FParkourIKProxy& Proxy = GetProxyOnGameThread<FParkourIKProxy>();
	Proxy.Eyes = Eyes.Get(Proxy.Eyes);
	EyeHandShare = FMath::FInterpConstantTo(EyeHandShare, Eyes ? 1.f : 0.f, DeltaSeconds, 1.f / (Eyes ? InSeconds : OutSeconds));
	Proxy.EyeHandAlpha = FMath::SmoothStep(0.f, 1.f, EyeHandShare);
	const bool bInAir = Character && Character->GetCharacterMovement()->IsFalling();
	Proxy.EyeHandFall = bInAir ? -Character->GetVelocity().Z : 0.f;
	Proxy.EyeHandAir = FMath::FInterpConstantTo(Proxy.EyeHandAir, bInAir ? 1.f : 0.f, DeltaSeconds, 1.f / (bInAir ? InSeconds : LandedSeconds));
}

void UARParkourIKAnimInstance::UpdateWaistTwist(bool bParkourActive, float DeltaSeconds)
{
	AActor* Owner = GetOwningActor();
	const UARThrowComponent* Throw = Owner ? Owner->FindComponentByClass<UARThrowComponent>() : nullptr;
	const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Owner);
	// Parkour turns the whole body itself; a prop held through a vault does not keep the limit.
	const bool bPower = CVarTwistLimit.GetValueOnGameThread() && !bParkourActive && Throw
		&& (Throw->IsAiming() || Throw->GetHeld() || (ASC && ASC->HasMatchingGameplayTag(TAG_State_Throwing.GetTag())));
	const AARPlayerCharacter* Player = Cast<AARPlayerCharacter>(Owner);
	const bool bPistol = CVarTwistLimit.GetValueOnGameThread() && !bParkourActive && Player && Player->IsInPistolStance();
	TwistAlpha = FMath::FInterpConstantTo(TwistAlpha, bPower ? 1.f : 0.f, DeltaSeconds, 1.f / TwistBlendSeconds);
	PistolTwistAlpha = FMath::FInterpConstantTo(PistolTwistAlpha, bPistol ? 1.f : 0.f, DeltaSeconds, 1.f / TwistBlendSeconds);
	FParkourIKProxy& Proxy = GetProxyOnGameThread<FParkourIKProxy>();
	Proxy.TwistAlpha = TwistAlpha;
	Proxy.PistolTwistAlpha = PistolTwistAlpha;
	const bool bStanding = bPistol && Owner->GetVelocity().Size2D() < ARMovement::CrouchStillMaxSpeed;
	Proxy.TurnStepAlpha = FMath::FInterpConstantTo(Proxy.TurnStepAlpha, bStanding ? 1.f : 0.f, DeltaSeconds, 1.f / TurnStepBlendSeconds);
	if (!bPistol)
	{
		PistolTrim = FRotator::ZeroRotator;
		PistolSeconds = 0.f;
		return;
	}
	PistolSeconds += DeltaSeconds;
	const FRotator Aim = Player->GetBaseAimRotation();
	const FRotator Off = (Aim - Player->GetPistolMesh()->GetComponentRotation()).GetNormalized();
	if (PistolSeconds >= PistolRaiseSeconds && FMath::Abs(Off.Yaw) < PistolSwingMaxDegrees)
	{
		// The clips hold the pistol up to 20 degrees off. Taken out slowly, so the recoil and the sway of the steps stay.
		PistolTrim += Off * FMath::Min(DeltaSeconds / PistolTrimSeconds, 1.f);
		PistolTrim = FRotator(FMath::Clamp(PistolTrim.Pitch, -PistolTrimMaxDegrees, PistolTrimMaxDegrees), FMath::Clamp(PistolTrim.Yaw, -PistolTrimMaxDegrees, PistolTrimMaxDegrees), 0.f);
	}
	Proxy.PistolAim = GetSkelMeshComponent()->GetComponentTransform().InverseTransformVectorNoScale((Aim + PistolTrim).Vector());
}

void UARParkourIKAnimInstance::UpdateUnfold(const UARParkourIKComponent* IK, const UAnimInstance* Main, float DeltaSeconds)
{
	FParkourIKProxy& Proxy = GetProxyOnGameThread<FParkourIKProxy>();
	if (!Proxy.UnfoldShare)
	{
		// The mesh still has last frame's pose, not yet shifted in the first frame of a grab.
		const float Height = GetOwningComponent()->GetSocketTransform(PelvisBone, RTS_Component).GetLocation().Z;
		Proxy.PelvisSpeed = Proxy.PoseSeconds > 0.f ? (Height - Proxy.PelvisHeight) / Proxy.PoseSeconds : 0.f;
		Proxy.PelvisHeight = Height;
	}
	Proxy.PoseSeconds = DeltaSeconds;
	Proxy.UnfoldShare = IK && CVarUnfold.GetValueOnGameThread() ? IK->GetUnfold().GetShare(Main) : TOptional<float>();
	Proxy.UnfoldSeconds = IK ? IK->GetUnfold().Seconds : 0.f;
	Proxy.UnfoldWeight = IK ? IK->GetUnfold().Weight : 0.f;
}

void UARParkourIKAnimInstance::UpdateFootPin(int32 Side, const UARParkourIKComponent* IK, const UAnimInstance* Main, float DeltaSeconds)
{
	FParkourIKProxy::FPinnedFoot& Pinned = GetProxyOnGameThread<FParkourIKProxy>().Pins[Side];
	float Wanted = IK && IK->GetFootPin().Side == Side ? IK->GetFootPin().GetWeight(Main) : 0.f;
	if (Wanted > 0.f)
	{
		Pinned.Point = IK->GetFootPin().Point;
		Pinned.Stands.Reset();
	}
	else if (const UAnimMontage* Montage = IK ? IK->GetFootWay(Side).Montage.Get() : nullptr; Montage && Main && Main->Montage_IsPlaying(Montage))
	{
		Wanted = 1.f;
		Pinned.Stands = IK->GetFootWay(Side).Stands;
		Pinned.Time = Main->Montage_GetPosition(Montage);
	}
	Pinned.Alpha = FMath::FInterpConstantTo(Pinned.Alpha, Wanted, DeltaSeconds, 1.f / (Wanted > Pinned.Alpha ? FootPinCatchSeconds : FootPinReleaseSeconds));
}

void UARParkourIKAnimInstance::UpdateAirLegs(bool bParkourActive, float DeltaSeconds)
{
	const ACharacter* Character = Cast<ACharacter>(GetOwningActor());
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (CVarAirLegSmoothing.GetValueOnGameThread() && !bParkourActive && Movement && Movement->IsFalling() && GetWorld())
	{
		// A drop is still slow in its first half second, when the fall loop kicks hardest: the floor far below tells it apart early.
		const float HalfHeight = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector Start = Character->GetActorLocation();
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARAirLegs), false, Character);
		FHitResult Hit;
		const float FloorGap = GetWorld()->LineTraceSingleByChannel(Hit, Start, Start - FVector(0.0, 0.0, HalfHeight + AirLegFullFloorGapCm), ECC_Visibility, Params)
			? Hit.Distance - HalfHeight : AirLegFullFloorGapCm;
		const float BySpeed = FMath::GetMappedRangeValueClamped(FVector2f(AirLegStartFallSpeed, AirLegFullFallSpeed), FVector2f(0.f, 1.f), -Movement->Velocity.Z);
		const float ByHeight = FMath::GetMappedRangeValueClamped(FVector2f(AirLegStartFloorGapCm, AirLegFullFloorGapCm), FVector2f(0.f, 1.f), FloorGap);
		// Never eased out mid-fall: the floor coming close would bring the kicking back just before the landing.
		AirLegAlpha = FMath::Max(AirLegAlpha, FMath::Max(BySpeed, ByHeight));
	}
	else
	{
		AirLegAlpha = FMath::FInterpConstantTo(AirLegAlpha, 0.f, DeltaSeconds, 1.f / AirLegReleaseSeconds);
	}
	GetProxyOnGameThread<FParkourIKProxy>().AirLegAlpha = AirLegAlpha;
}

namespace
{
	double HeightAt(const FPlane& Floor, const FVector& Point)
	{
		return FMath::RayPlaneIntersection(Point, FVector::UpVector, Floor).Z;
	}

	/** One floor per foot: on the foot of a slope or a step the feet do not share it. On an edge the foot stands on the higher side. */
	bool FindSoleFloor(const USkeletalMeshComponent& Mesh, const UCharacterMovementComponent& Movement, int32 Side, FPlane& OutFloor)
	{
		const double Mirror = Side == 0 ? 1.0 : -1.0;
		const FTransform BallAt = Mesh.GetSocketTransform(BallBone[Side]);
		const FVector Ball = BallAt.GetLocation();
		const FVector Heel = Mesh.GetSocketTransform(FootBone[Side]).TransformPosition(HeelSole * Mirror);
		const FVector Toe = BallAt.TransformPosition(ToeSole * Mirror);
		const double BaseZ = Movement.GetActorFeetLocation().Z;
		// On the edge of a high step the body is up while the foot may still be down.
		const double Highest = FMath::Min(BaseZ, FMath::Min3(Heel.Z, BallAt.TransformPosition(BallSole * Mirror).Z, Toe.Z)) + CrouchedFootStepCm;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARCrouchedFeet), false, Movement.GetOwner());
		bool bFound = false;
		for (const FVector& Point : {Heel, Ball, Toe})
		{
			FHitResult Hit;
			if (Movement.GetWorld()->LineTraceSingleByChannel(Hit, FVector(Point.X, Point.Y, Highest), FVector(Point.X, Point.Y, BaseZ - Movement.MaxStepHeight), ECC_Visibility, Params)
				&& !Hit.bStartPenetrating && Movement.IsWalkable(Hit))
			{
				const FPlane Floor(Hit.ImpactPoint, Hit.ImpactNormal);
				OutFloor = !bFound || HeightAt(Floor, Ball) > HeightAt(OutFloor, Ball) ? Floor : OutFloor;
				bFound = true;
			}
		}
		return bFound;
	}
}

void UARParkourIKAnimInstance::UpdateSoles(bool bParkourActive, float DeltaSeconds)
{
	const ACharacter* Character = Cast<ACharacter>(GetOwningActor());
	const UARCharacterMovementComponent* Movement = Character ? Cast<UARCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr;
	LandedFeetLeft = Movement && Movement->IsFalling() ? LandedFeetSeconds : FMath::Max(LandedFeetLeft - DeltaSeconds, 0.f);
	const bool bLocomotion = CVarCrouchedFeet.GetValueOnGameThread() && !bParkourActive && Movement && Movement->UsesGaspLocomotion()
		&& Movement->GetSlidePhase() == EARSlidePhase::None && GetWorld();
	const bool bCrouched = bLocomotion && Movement->IsMovingOnGround() && Character->bIsCrouched;
	// From just before the touchdown: the weight has to be in by then.
	const bool bLanding = bLocomotion && Movement->IsFalling() && Movement->Velocity.Z < 0.0;
	const bool bLanded = bLanding || (bLocomotion && Movement->IsMovingOnGround() && !bCrouched && LandedFeetLeft > 0.f);
	TRACE_CPUPROFILER_EVENT_SCOPE_CONDITIONAL(ARPose_CrouchedFeetFloor, bCrouched || bLanded);
	FParkourIKProxy& Proxy = GetProxyOnGameThread<FParkourIKProxy>();
	if (bCrouched || bLanded)
	{
		Proxy.bOnlyLiftsSoles = bLanded;
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		bool bFloor = false;
		if (bCrouched || bLanded)
		{
			FPlane Floor;
			const FVector Ball = GetOwningComponent()->GetSocketLocation(BallBone[Side]);
			// A falling body passes the edge it came from: only what is under it is a floor to land on.
			bFloor = FindSoleFloor(*GetOwningComponent(), *Movement, Side, Floor) && (!bLanding || HeightAt(Floor, Ball) <= Movement->GetActorFeetLocation().Z);
			if (bFloor)
			{
				// Last frame's plane, not its height: a slope is followed at once, only an edge is eased.
				const double Height = HeightAt(Floor, Ball);
				const double Eased = Proxy.SoleAlpha[Side] > 0.f ? FMath::FInterpConstantTo(HeightAt(Proxy.SoleFloor[Side], Ball), Height, DeltaSeconds, CrouchedFloorSpeed) : Height;
				Proxy.SoleFloor[Side] = FPlane(FVector(Ball.X, Ball.Y, Eased), Floor.GetNormal());
			}
		}
		Proxy.SoleAlpha[Side] = FMath::FInterpConstantTo(Proxy.SoleAlpha[Side], bFloor ? 1.f : 0.f, DeltaSeconds, 1.f / (bLanded ? LandedFeetBlendSeconds : CrouchedFeetBlendSeconds));
	}
}

void UARParkourIKAnimInstance::UpdateWallClearance(bool bParkourActive, float DeltaSeconds)
{
	FParkourIKProxy& Proxy = GetProxyOnGameThread<FParkourIKProxy>();
	const ACharacter* Character = Cast<ACharacter>(GetOwningActor());
	const UARCharacterMovementComponent* Movement = Character ? Cast<UARCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr;
	const USkeletalMeshComponent* Mesh = GetOwningComponent();
	const UAnimInstance* Main = Mesh ? Mesh->GetAnimInstance() : nullptr;
	const bool bInAir = Movement && Movement->IsFalling();
	const bool bLocomotion = CVarWallClearance.GetValueOnGameThread() && !bParkourActive && Movement && Movement->UsesGaspLocomotion()
		&& (Movement->IsMovingOnGround() || bInAir) && Movement->GetSlidePhase() == EARSlidePhase::None && Main && !Main->IsAnyMontagePlaying();

	bool bFound = false;
	FHitResult Nearest;
	if (bLocomotion && GetWorld())
	{
		// shortcut: one wall, the nearest at head height; a corner keeps the head out of one face only.
		const FVector Center = Character->GetActorLocation();
		// A running jump spreads the legs well ahead of the body: the weight has to be in by the time it reaches the wall.
		const float Ahead = bInAir ? Character->GetVelocity().Size2D() * WallBlendSeconds : 0.f;
		const float Reach = Character->GetCapsuleComponent()->GetScaledCapsuleRadius() + WallSearchCm + Ahead;
		const FVector HeadAt = HeadCentre(Mesh->GetSocketTransform(HeadBone));
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARWallClearance), false, Character);
		for (const FName Bone : {HeadBone, HandBone[0], HandBone[1]})
		{
			FVector Direction = Mesh->GetSocketLocation(Bone) - Center;
			Direction.Z = 0.0;
			Direction = Direction.SizeSquared() > 1.0 ? Direction.GetSafeNormal() : Character->GetActorForwardVector();
			const FVector Start(Center.X, Center.Y, HeadAt.Z);
			FHitResult Hit;
			if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Direction * Reach, ECC_Visibility, Params)
				&& FMath::Abs(Hit.ImpactNormal.Z) < 0.3f && (!bFound || Hit.Distance < Nearest.Distance))
			{
				Nearest = Hit;
				bFound = true;
			}
		}
		if (bFound)
		{
			Proxy.WallPoint = Nearest.ImpactPoint;
			Proxy.WallNormal = Nearest.ImpactNormal.GetSafeNormal2D();
		}
	}
	// The last wall is kept while the weight eases out.
	WallAlpha = FMath::FInterpConstantTo(WallAlpha, bFound ? 1.f : 0.f, DeltaSeconds, 1.f / WallBlendSeconds);
	Proxy.WallAlpha = WallAlpha;

	UpdateWallTouch(bLocomotion && !bInAir && CVarWallTouch.GetValueOnGameThread() ? Character : nullptr, DeltaSeconds);
}

void UARParkourIKAnimInstance::UpdateWallTouch(const ACharacter* Character, float DeltaSeconds)
{
	FParkourIKProxy& Proxy = GetProxyOnGameThread<FParkourIKProxy>();
	const USkeletalMeshComponent* Mesh = GetOwningComponent();
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	bool bBraced = false;
	bool bApproaching = false;
	float ClosingSpeed = 0.f;
	FHitResult Hit;
	if (Movement && Mesh && GetWorld())
	{
		const FVector Center = Character->GetActorLocation();
		const float Radius = Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
		const FVector Velocity(Movement->Velocity.X, Movement->Velocity.Y, 0.0);
		const float Speed = Velocity.Size();
		const bool bMoving = Speed >= ARMovement::BraceMaxSpeed;
		// Running: look as far ahead as the hands need to be up when the body gets there.
		const FVector Direction = bMoving ? Velocity / Speed : Character->GetActorForwardVector().GetSafeNormal2D();
		const float Reach = Radius + TouchReachCm + (bMoving ? Speed * TouchInSeconds : 0.f);
		const FVector Start(Center.X, Center.Y, Mesh->GetSocketLocation(UpperArmBone[1]).Z);
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARWallTouch), false, Character);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Direction * Reach, ECC_Visibility, Params) && FMath::Abs(Hit.ImpactNormal.Z) < 0.3f)
		{
			const FVector Normal = Hit.ImpactNormal.GetSafeNormal2D();
			const FVector Push = Movement->GetCurrentAcceleration();
			const float Facing = FMath::Cos(FMath::DegreesToRadians(ARMovement::BraceConeDegrees));
			// The chest, not the capsule: the capsule turns at once and the body follows, and a hand reaching a wall the chest is
			// still turned from crosses it.
			const FVector Chest = ARMovement::ChestForward(Mesh->GetSocketLocation(UpperArmBone[0]), Mesh->GetSocketLocation(UpperArmBone[1]));
			const bool bFacing = FVector::DotProduct(Chest, -Normal) > Facing
				&& FVector::DotProduct(Push.GetSafeNormal2D(), -Normal) > Facing;
			if (bMoving)
			{
				// Only a push the wall filter keeps stops the body at the wall and braces; a slanting one slides along it.
				bApproaching = bFacing && FVector::DotProduct(Push, Normal) < 0.0 && ARMovement::WithoutPushIntoWall(Push, Normal).Equals(Push)
					&& ARMovement::SecondsToWall(Center, Velocity, Hit.ImpactPoint, Normal, Radius) <= TouchInSeconds;
				ClosingSpeed = bApproaching ? static_cast<float>(-FVector::DotProduct(Velocity, Normal)) : 0.f;
			}
			else
			{
				bBraced = bFacing && FVector::DotProduct(Center - Hit.ImpactPoint, Normal) <= Radius + TouchReachCm;
			}
		}
		if (bBraced || bApproaching)
		{
			const FVector Normal = Hit.ImpactNormal.GetSafeNormal2D();
			Proxy.TouchNormal = Normal;
			const float Tilt = FMath::DegreesToRadians(TouchFingerTiltDegrees);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FVector Shoulder = Mesh->GetSocketLocation(UpperArmBone[Side]);
				FVector Outward = Shoulder - Center;
				Outward -= Normal * FVector::DotProduct(Outward, Normal);
				Outward = Outward.GetSafeNormal2D();
				Proxy.TouchTarget[Side] = ARMovement::WallTouchPoint(Shoulder, Center, Hit.ImpactPoint, Normal, TouchOffCm, TouchDropCm, TouchInwardCm);
				Proxy.TouchFingers[Side] = FVector::UpVector * FMath::Cos(Tilt) + Outward * FMath::Sin(Tilt);
				Proxy.TouchElbow[Side] = (Outward - FVector::UpVector).GetSafeNormal();
			}
			if (LeadAlpha <= 0.f)
			{
				// The hand already nearer the wall goes first; the right one when they are about even.
				auto Gap = [&](int32 Side) { return FVector::DotProduct(Mesh->GetSocketLocation(HandBone[Side]) - Hit.ImpactPoint, Normal); };
				LeadSide = Gap(0) < Gap(1) - 2.0 ? 0 : 1;
			}
		}
	}
	if (bBraced && bWasApproaching)
	{
		ImpactSeconds = 0.f;
		ImpactAmount = FMath::Clamp(LastClosingSpeed / ImpactFullSpeed, 0.f, 1.f);
	}
	bWasApproaching = bApproaching;
	LastClosingSpeed = bApproaching ? ClosingSpeed : LastClosingSpeed;

	// The last targets are kept while the weights ease out.
	const bool bWant = bBraced || bApproaching;
	auto Ease = [&](float Alpha, bool bIn) { return FMath::FInterpConstantTo(Alpha, bIn ? 1.f : 0.f, DeltaSeconds, 1.f / (bIn ? TouchInSeconds : TouchOutSeconds)); };
	LeadAlpha = Ease(LeadAlpha, bWant);
	TrailAlpha = Ease(TrailAlpha, bWant && LeadAlpha >= TrailStartFraction);
	Proxy.HandAlpha[LeadSide] = FMath::SmoothStep(0.f, 1.f, LeadAlpha);
	Proxy.HandAlpha[1 - LeadSide] = FMath::SmoothStep(0.f, 1.f, TrailAlpha);

	float Bump = 0.f;
	if (ImpactSeconds >= 0.f)
	{
		Bump = ImpactAmount * ARMovement::ImpactBump(ImpactSeconds, ImpactPeakSeconds);
		ImpactSeconds = ImpactSeconds < 8.f * ImpactPeakSeconds ? ImpactSeconds + DeltaSeconds : -1.f;
	}
	const float Weight = FMath::SmoothStep(0.f, 1.f, 0.5f * (LeadAlpha + TrailAlpha));
	Proxy.LeanAngle = FMath::DegreesToRadians(TouchLeanDegrees + ImpactLeanDegrees * Bump) * Weight;
}

void UARParkourIKAnimInstance::LimitHandReach(int32 Side, float DeltaSeconds)
{
	float& Weight = Side == 0 ? WeightL : WeightR;
	const USkeletalMeshComponent* Mesh = GetOwningComponent();
	const USkeletalMesh* Asset = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
	if (!Asset || Weight <= 0.f || CVarHandReach.GetValueOnGameThread() == 0)
	{
		HandReach[Side] = -1.f;
		return;
	}
	// The rest pose, not the current one: the rig may have stretched the arm last frame.
	const FReferenceSkeleton& Bones = Asset->GetRefSkeleton();
	float ArmLength = 0.f;
	for (const FName Bone : {LowerArmBone[Side], HandBone[Side]})
	{
		const int32 Index = Bones.FindBoneIndex(Bone);
		ArmLength += Index != INDEX_NONE ? static_cast<float>(Bones.GetRefBonePose()[Index].GetTranslation().Size()) : 0.f;
	}
	// Component space, so the mesh's scale drops out. The IK turns the upper arm but does not move the shoulder: last frame's place does not feed back.
	const FVector Goal = Mesh->GetComponentTransform().InverseTransformPosition((Side == 0 ? HandTargetL : HandTargetR).GetLocation());
	const FVector Shoulder = Mesh->GetSocketTransform(UpperArmBone[Side], RTS_Component).GetLocation();
	const float Wanted = ARParkour::HandReachWeight(static_cast<float>(FVector::Dist(Shoulder, Goal)), ArmLength);
	const float BlendSeconds = Wanted > HandReach[Side] ? HandGripSeconds : HandReleaseSeconds;
	HandReach[Side] = HandReach[Side] < 0.f ? Wanted : FMath::FInterpConstantTo(HandReach[Side], Wanted, DeltaSeconds, 1.f / BlendSeconds);
	Weight *= HandReach[Side];
}

void UARParkourIKAnimInstance::UpdateHandPush(int32 Side, const UARParkourIKComponent* IK, float DeltaSeconds)
{
	FVector& Applied = HandPush[Side];
	float& Weight = Side == 0 ? WeightL : WeightR;
	FTransform& Target = Side == 0 ? HandTargetL : HandTargetR;

	FVector Wanted = FVector::ZeroVector;
	FVector Animated = FVector::ZeroVector;
	const USkeletalMeshComponent* Mesh = GetOwningComponent();
	const UPrimitiveComponent* Ledge = IK && CVarHandPush.GetValueOnGameThread() != 0 ? IK->GetLedge() : nullptr;
	if (Mesh && Ledge)
	{
		// The pose read here is last frame's, with last frame's push in it: taking that off gives where the animation has the hand.
		Animated = Mesh->GetSocketLocation(HandBone[Side]) - Applied;
		// shortcut: the obstacle counts as its world-aligned bounding box, like the feet; a rotated or sloped obstacle needs the real surface.
		const FBox Box = IK->GetLedgeBox().ExpandBy(HandClearanceCm);
		if (Box.IsInside(Animated))
		{
			const double Exit[5] = {Animated.X - Box.Min.X, Box.Max.X - Animated.X, Animated.Y - Box.Min.Y, Box.Max.Y - Animated.Y, Box.Max.Z - Animated.Z};
			const FVector Out[5] = {FVector(-1, 0, 0), FVector(1, 0, 0), FVector(0, -1, 0), FVector(0, 1, 0), FVector(0, 0, 1)};
			int32 Nearest = 0;
			for (int32 Face = 1; Face < 5; ++Face)
			{
				Nearest = Exit[Face] < Exit[Nearest] ? Face : Nearest;
			}
			Wanted = Out[Nearest] * Exit[Nearest];
		}
	}
	Applied = FMath::VInterpTo(Applied, Wanted, DeltaSeconds, HandPushSpeed);

	// Blended with the ledge window by weight, so the target does not jump while the window ramps in or out.
	const float PushWeight = FMath::Clamp(static_cast<float>(Applied.Size()) / FullPushWeightCm, 0.f, 1.f);
	if (PushWeight > 0.f)
	{
		const FVector WindowTarget = Target.GetLocation();
		const float Total = Weight + PushWeight;
		Target = FTransform((WindowTarget * Weight + (Animated + Applied) * PushWeight) / Total);
		Weight = FMath::Max(Weight, PushWeight);
	}
}

void UARParkourIKAnimInstance::UpdateFoot(int32 Side, const UARParkourIKComponent* IK, float DeltaSeconds)
{
	float& Applied = FootLiftCm[Side];
	FVector& Wall = FootWallCm[Side];
	float& Weight = Side == 0 ? FootWeightL : FootWeightR;
	FTransform& Target = Side == 0 ? FootTargetL : FootTargetR;

	float Wanted = 0.f;
	FVector WallWanted = FVector::ZeroVector;
	const USkeletalMeshComponent* Mesh = GetOwningComponent();
	const UPrimitiveComponent* Ledge = IK && CVarFootLift.GetValueOnGameThread() != 0 ? IK->GetLedge() : nullptr;
	if (Mesh && Ledge)
	{
		// The pose read here is last frame's, with last frame's lift in it: FootLift adds the lift on top of that.
		// Exclude the last post-rig adjustment from both the wall and lift feedback loops.
		const FVector Clearance = Mesh->GetComponentTransform().TransformVector(GetProxyOnGameThread<FParkourIKProxy>().FootDelta[Side]);
		const FVector Foot = Mesh->GetSocketLocation(FootBone[Side]) - Clearance;
		const FVector Ball = Mesh->GetSocketLocation(BallBone[Side]) - Clearance;
		// Steps are taken without last frame's lift and wall offset, so a correction does not feed its own change into the prediction.
		const FVector LastOffset(Wall.X, Wall.Y, Applied);
		const bool bHadLast = bHasLastFoot[Side];
		const FVector FootAhead = (Foot - LastOffset) * 2.0 - LastFootPos[Side];
		const FVector BallAhead = (Ball - LastOffset) * 2.0 - LastBallPos[Side];
		LastFootPos[Side] = Foot - LastOffset;
		LastBallPos[Side] = Ball - LastOffset;
		bHasLastFoot[Side] = true;
		// shortcut: the ledge counts as its world-aligned bounding box; a rotated or sloped top needs the real surface.
		const FBox Box = IK->GetLedgeBox();
		// The box is widened so the lift starts before the foot crosses the edge, not on the frame it already is inside.
		const FBox2D Over(FVector2D(Box.Min) - FVector2D(LedgeMarginCm), FVector2D(Box.Max) + FVector2D(LedgeMarginCm));
		if (Over.IsInside(FVector2D(Ball)) || Over.IsInside(FVector2D(Foot)))
		{
			const float SoleZ = FMath::Min(Foot.Z - AnkleHeightCm, Ball.Z - BallHeightCm);
			// How far below the top the animated foot is without any lift (negative: it hovers above the top).
			const float Below = Box.Max.Z - SoleZ + Applied;
			// A foot over the top surface (not just at its edge) is pulled down onto it all through the move: with the body crossing the
			// ledge the retargeted clips keep the feet above it, which reads as floating. In the last part of the montage any
			// foot over the box counts.
			const FBox2D Inner(FVector2D(Box.Min) + FVector2D(FootPlantInsetCm), FVector2D(Box.Max) - FVector2D(FootPlantInsetCm));
			const bool bOverTop = Inner.bIsValid && Inner.IsInside(FVector2D(Ball));
			const float Lowest = (bOverTop || IK->InFinalPhase(Mesh->GetAnimInstance(), FootPlantPhaseSeconds)) ? -MaxFootPlantCm : 0.f;
			if (Below <= MaxFootLiftCm && Below >= Lowest)
			{
				Wanted = ARParkour::FootLift(Applied, SoleZ, Box.Max.Z, MaxFootLiftCm, Lowest);
			}
		}

		// The feet go against the wall face instead of dangling in front of it (while a hand holds the ledge) and are never inside it (always:
		// the leg swings up into the wall before a hand has reached the ledge).
		const FVector Inward = IK->GetInward();
		const bool bHandsHold = IK->PullsFeetToWall() && FMath::Max(WeightL, WeightR) > FootWallHandWeight;
		if (CVarFootWall.GetValueOnGameThread() != 0 && !Inward.IsNearlyZero())
		{
			// The front face of the box: perpendicular to the dominant axis of the move direction.
			const bool bAlongX = FMath::Abs(Inward.X) >= FMath::Abs(Inward.Y);
			const double FaceCoord = bAlongX ? (Inward.X > 0.0 ? Box.Min.X : Box.Max.X) : (Inward.Y > 0.0 ? Box.Min.Y : Box.Max.Y);
			const FVector Axis = bAlongX ? FVector(FMath::Sign(Inward.X), 0.0, 0.0) : FVector(0.0, FMath::Sign(Inward.Y), 0.0);
			const double BallCoord = bAlongX ? Ball.X : Ball.Y;
			const double AnkleCoord = bAlongX ? Foot.X : Foot.Y;
			const double AcrossCoord = bAlongX ? Ball.Y : Ball.X;
			const double AcrossMin = bAlongX ? Box.Min.Y : Box.Min.X;
			const double AcrossMax = bAlongX ? Box.Max.Y : Box.Max.X;
			// Gap between the ball joint and the face along the move direction: positive = in front of the wall, negative = inside it.
			const double Direction = bAlongX ? FMath::Sign(Inward.X) : FMath::Sign(Inward.Y);
			const float GapBall = static_cast<float>((FaceCoord - BallCoord) * Direction);
			// The ankle is thicker than the ball joint: the foot stands against the wall by whichever of the two is nearer to it.
			const float GapAnkle = static_cast<float>((FaceCoord - AnkleCoord) * Direction) - (FootWallAnkleRadiusCm - FootWallRadiusCm);
			const float Gap = FMath::Min(GapBall, GapAnkle);
			// A foot that has gone past the back face (the landing of a vault) is behind the obstacle, not in front of or inside it.
			const double BackCoord = bAlongX ? (Inward.X > 0.0 ? Box.Max.X : Box.Min.X) : (Inward.Y > 0.0 ? Box.Max.Y : Box.Min.Y);
			const bool bBeforeBack = (BackCoord - BallCoord) * Direction > 0.0;
			const bool bOnTheFace = bBeforeBack && AcrossCoord >= AcrossMin - LedgeMarginCm && AcrossCoord <= AcrossMax + LedgeMarginCm
				&& Ball.Z < Box.Max.Z - 20.f && Ball.Z > Box.Min.Z + 25.f;
			if (bOnTheFace && ((bHandsHold && Gap <= FootWallReachCm) || Gap < FootWallRadiusCm))
			{
				WallWanted = Wall + Axis * (Gap - FootWallRadiusCm);
				// A foot in the wall comes out at once (a swinging leg is in it for only a few frames, the speed limit below would be too slow);
				// only the pull towards the wall is smoothed.
				if (Gap < FootWallRadiusCm && IK->GetMaxPushSpeed() <= 0.f)
				{
					Wall = WallWanted;
				}
			}
		}
		Applied = FMath::FInterpTo(Applied, Wanted, DeltaSeconds, FootLiftSpeed);
		Wall = FMath::VInterpConstantTo(Wall, WallWanted, DeltaSeconds, FootWallSpeed);
		// The lift sees last frame's pose and reaches only MaxFootLiftCm down: a sprint vault's toe (~15 cm a frame) gets into the face in between (ADR-25).
		const FVector BallNext = BallAhead + FVector(Wall.X, Wall.Y, 0.0);
		if (bHadLast && CVarFootLookAhead.GetValueOnGameThread() != 0 && Box.IsInsideXY(BallNext) && BallAhead.Z < Box.Max.Z)
		{
			const float BelowAhead = Box.Max.Z - FMath::Min(FootAhead.Z - AnkleHeightCm, BallAhead.Z - BallHeightCm);
			if (BelowAhead > 0.f && BelowAhead <= MaxFootLiftCm)
			{
				Applied = FMath::Max(Applied, BelowAhead);
			}
		}
		// The rig adds this offset to this frame's animated foot in component space (it reads the variable without converting it from
		// the world), so the foot keeps following the animation otherwise: the world offset is turned into the mesh's space here.
		Target = FTransform(Mesh->GetComponentTransform().InverseTransformVectorNoScale(FVector(Wall.X, Wall.Y, Applied)));
	}
	else
	{
		bHasLastFoot[Side] = false;
		Applied = FMath::FInterpTo(Applied, 0.f, DeltaSeconds, FootLiftSpeed);
		Wall = FMath::VInterpConstantTo(Wall, FVector::ZeroVector, DeltaSeconds, FootWallSpeed);
		Target = FTransform::Identity;
	}
	Weight = FMath::Clamp(FMath::Max(FMath::Abs(Applied), static_cast<float>(Wall.Size())) / FullWeightLiftCm, 0.f, 1.f);
}
