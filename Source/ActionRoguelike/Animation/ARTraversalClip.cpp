// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARTraversalClip.h"

#include "Animation/AnimMontage.h"
#include "Animation/Notifies/AnimNotifyState_MontageBlendOut.h"
#include "Animation/Skeleton.h"
#include "AnimNotifyState_MotionWarping.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "MotionWarpingComponent.h"
#include "RootMotionModifier.h"

namespace
{
	// A hand counts as on the ledge in the clip while its wrist is this close to the ledge point: in height, and along the move.
	constexpr float HandContactHeightCm = 10.f;
	constexpr float HandContactDepthCm = 20.f;
	// A hand that only brushes the ledge is left alone: a few frames of IK drag the forearm through the edge.
	constexpr float HandContactMinSeconds = 0.05f;
	// The root has finished rising once it is this close (cm) to its height at the end of the clip.
	constexpr float RiseDoneCm = 1.f;
	// A clip that ends with the ledge at most this far (cm) above the root ends standing on it.
	constexpr float EndsOnLedgeCm = 20.f;
	// Hand IK hides a climb body up to this much (cm) too high, and catching up early would only jerk it.
	constexpr float EarlyClimbMinCm = 20.f;

	const URootMotionModifier_Warp* BoneWarp(const FMotionWarpingWindowData& Window)
	{
		const URootMotionModifier_Warp* Warp = Window.AnimNotify ? Cast<URootMotionModifier_Warp>(Window.AnimNotify->RootMotionModifier) : nullptr;
		return Warp && Warp->WarpPointAnimProvider == EWarpPointAnimProvider::Bone ? Warp : nullptr;
	}
}

bool FARTraversalClip::HasHandContact(int32 Side) const
{
	return HandEnd[Side] - HandStart[Side] >= HandContactMinSeconds;
}

float FARTraversalClip::GetContactTime() const
{
	const bool bHasHold = HasHandContact(0) || HasHandContact(1);
	float Earliest = 0.f;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const float Start = HandStart[Side];
		// Two consecutive samples can time the body even when pinning the wrist would drag the arm (ADR-22/24).
		const bool bEligible = bHasHold ? HasHandContact(Side) : Start < WarpEnd && HandEnd[Side] > Start;
		if (bEligible && (Earliest <= 0.f || Start < Earliest))
		{
			Earliest = Start;
		}
	}
	return Earliest;
}

float FARTraversalClip::GetReachTime() const
{
	const float ContactTime = GetContactTime();
	return ContactTime > 0.f ? ContactTime : HandOverEdge;
}

float FARTraversalClip::GetSettleTime(float LedgeHeight) const
{
	const int32 FirstFrame = FMath::CeilToInt32(WarpEnd / ARTraversalClip::SampleSeconds);
	if (RiseEnd > 0.f)
	{
		if (LedgeAboveRootAtWarpEnd - LedgeHeight < EarlyClimbMinCm)
		{
			return RiseEnd;
		}
		int32 Frame = FMath::RoundToInt32(RiseEnd / ARTraversalClip::SampleSeconds);
		while (Frame > FirstFrame && LedgeAboveLowest.IsValidIndex(Frame - 1) && LedgeAboveLowest[Frame - 1] <= LedgeHeight)
		{
			--Frame;
		}
		return Frame * ARTraversalClip::SampleSeconds;
	}
	for (int32 Frame = FirstFrame; Frame < LedgeAboveRoot.Num(); ++Frame)
	{
		if (LedgeAboveRoot[Frame] <= LedgeHeight)
		{
			return Frame * ARTraversalClip::SampleSeconds;
		}
	}
	return 0.f;
}

float FARTraversalClip::GetApproachSpeed(float Time) const
{
	const int32 Frame = FMath::FloorToInt32(Time / ARTraversalClip::SampleSeconds);
	return LedgeAhead.IsValidIndex(Frame) && LedgeAhead.IsValidIndex(Frame + 1)
		? (LedgeAhead[Frame] - LedgeAhead[Frame + 1]) / ARTraversalClip::SampleSeconds : 0.f;
}

float FARTraversalClip::GetWarpScale(float Time, float LedgeDistance) const
{
	const float Sample = Time / ARTraversalClip::SampleSeconds;
	const int32 Frame = FMath::FloorToInt32(Sample);
	if (Time < WarpStart || Time >= WarpEnd || !LedgeAhead.IsValidIndex(Frame) || !LedgeAhead.IsValidIndex(Frame + 1))
	{
		return 1.f;
	}
	const float ClipTravel = FMath::Lerp(LedgeAhead[Frame], LedgeAhead[Frame + 1], Sample - Frame) - LedgeAheadAtWarpEnd;
	return ClipTravel > 1.f ? FMath::Max(LedgeDistance - LedgeAheadAtWarpEnd, 0.f) / ClipTravel : 1.f;
}

void ARTraversalClip::OffsetWarpTargetsForMissingBones(const ACharacter& Character, UMotionWarpingComponent& Warping, const UAnimMontage& Montage)
{
	USkeleton* Skeleton = Montage.GetSkeleton();
	const USkeletalMeshComponent* Mesh = Character.GetMesh();
	if (!Skeleton || !Mesh)
	{
		return;
	}
	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	const FTransform MeshRotationInverse(Character.GetBaseRotationOffset().Inverse());

	TArray<FMotionWarpingWindowData> Windows;
	UMotionWarpingUtilities::GetMotionWarpingWindowsFromAnimation(&Montage, Windows);
	TArray<FName, TInlineAllocator<4>> Done;
	for (const FMotionWarpingWindowData& Window : Windows)
	{
		const URootMotionModifier_Warp* Warp = BoneWarp(Window);
		if (!Warp || Done.Contains(Warp->WarpTargetName))
		{
			continue;
		}
		const int32 BoneIndex = RefSkeleton.FindBoneIndex(Warp->WarpPointAnimBoneName);
		const FMotionWarpingTarget* Target = Warping.FindWarpTarget(Warp->WarpTargetName);
		if (!Target || BoneIndex == INDEX_NONE || Mesh->GetBoneIndex(Warp->WarpPointAnimBoneName) != INDEX_NONE)
		{
			continue;
		}

		TArray<FBoneIndexType> RequiredBones = { 0, static_cast<FBoneIndexType>(BoneIndex) };
		RefSkeleton.EnsureParentsExistAndSort(RequiredBones);
		const FBoneContainer Bones(RequiredBones, UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::DisallowAll), *Skeleton);
		FMemMark Mark(FMemStack::Get());
		FCSPose<FCompactPose> Pose;
		UMotionWarpingUtilities::ExtractComponentSpacePose(&Montage, Bones, Window.EndTime, false, Pose);
		const FTransform Root = MeshRotationInverse * Pose.GetComponentSpaceTransform(FCompactPoseBoneIndex(0));
		const FTransform WarpPoint = MeshRotationInverse * Pose.GetComponentSpaceTransform(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIndex)));
		Warping.AddOrUpdateWarpTargetFromTransform(Warp->WarpTargetName, Root.GetRelativeTransform(WarpPoint) * Target->GetTargetTrasform());
		Done.Add(Warp->WarpTargetName);
	}
}

namespace
{
	void ResolveRiseEnd(FARTraversalClip& Clip)
	{
		using ARTraversalClip::SampleSeconds;
		const TArray<float>& LedgeAboveRoot = Clip.LedgeAboveRoot;
		if (LedgeAboveRoot.Last() > EndsOnLedgeCm)
		{
			return;
		}
		for (int32 Frame = FMath::CeilToInt32(Clip.WarpEnd / SampleSeconds); Frame < LedgeAboveRoot.Num(); ++Frame)
		{
			if (LedgeAboveRoot[Frame] <= LedgeAboveRoot.Last() + RiseDoneCm)
			{
				Clip.RiseEnd = Frame * SampleSeconds;
				break;
			}
		}
	}
}

// Warping and retargeting displace the hands, so IK and warp timing use the original clip (ADR-22, ADR-23, ADR-24).
FARTraversalClip ARTraversalClip::Read(const ACharacter& Character, const UAnimMontage& Montage)
{
	FARTraversalClip Clip;
	USkeleton* Skeleton = Montage.GetSkeleton();
	if (!Skeleton)
	{
		return Clip;
	}
	TArray<FMotionWarpingWindowData> Windows;
	UMotionWarpingUtilities::GetMotionWarpingWindowsFromAnimation(&Montage, Windows);
	const FMotionWarpingWindowData* LedgeWindow = Windows.FindByPredicate([](const FMotionWarpingWindowData& Window)
	{
		const URootMotionModifier_Warp* Warp = BoneWarp(Window);
		return Warp && Warp->WarpTargetName == FrontLedgeName;
	});
	if (!LedgeWindow)
	{
		return Clip;
	}

	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	enum { HandL, HandR, WarpPoint, BallL, BallR, Root, BoneCount };
	const FName BoneNames[] = {TEXT("hand_l"), TEXT("hand_r"), BoneWarp(*LedgeWindow)->WarpPointAnimBoneName, TEXT("ball_l"), TEXT("ball_r")};
	int32 BoneIndices[BoneCount] = {INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE, 0};
	TArray<FBoneIndexType> RequiredBones = {0};
	for (int32 Bone = HandL; Bone <= BallR; ++Bone)
	{
		BoneIndices[Bone] = RefSkeleton.FindBoneIndex(BoneNames[Bone]);
		if (BoneIndices[Bone] == INDEX_NONE)
		{
			return Clip;
		}
		RequiredBones.AddUnique(static_cast<FBoneIndexType>(BoneIndices[Bone]));
	}
	RefSkeleton.EnsureParentsExistAndSort(RequiredBones);
	const FBoneContainer Bones(RequiredBones, UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::DisallowAll), *Skeleton);
	// The mesh rotation must be undone to compare the pose with the warp target.
	const FTransform MeshRotationInverse(Character.GetBaseRotationOffset().Inverse());
	auto Sample = [&](float Time, FTransform (&Out)[BoneCount])
	{
		FMemMark Mark(FMemStack::Get());
		FCSPose<FCompactPose> Pose;
		UMotionWarpingUtilities::ExtractComponentSpacePose(&Montage, Bones, Time, false, Pose);
		for (int32 Bone = 0; Bone < BoneCount; ++Bone)
		{
			Out[Bone] = MeshRotationInverse * Pose.GetComponentSpaceTransform(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIndices[Bone])));
		}
	};

	FTransform AtLedge[BoneCount];
	Sample(LedgeWindow->EndTime, AtLedge);
	const FVector Forward = (AtLedge[WarpPoint].GetTranslation() - AtLedge[Root].GetTranslation()).GetSafeNormal2D();
	const auto LedgeAhead = [&Forward](const FTransform(&Pose)[BoneCount])
	{
		return FVector::DotProduct(Pose[WarpPoint].GetTranslation() - Pose[Root].GetTranslation(), Forward);
	};
	Clip.WarpStart = LedgeWindow->StartTime;
	Clip.WarpEnd = LedgeWindow->EndTime;
	Clip.LedgeAheadAtWarpEnd = LedgeAhead(AtLedge);
	Clip.WarpBone = BoneNames[WarpPoint];
	Clip.bWarpTurns = BoneWarp(*LedgeWindow)->bWarpRotation;
	Clip.LedgeAboveRootAtWarpEnd = AtLedge[WarpPoint].GetLocation().Z - AtLedge[Root].GetLocation().Z;

	int32 RunFrames[2] = {0, 0};
	FVector RunSum[2] = {FVector::ZeroVector, FVector::ZeroVector};
	int32 BestFrames[2] = {0, 0};
	const int32 Frames = FMath::FloorToInt32(Montage.GetPlayLength() / SampleSeconds);
	// One extra frame closes any contact that lasts through the final sample.
	for (int32 Frame = 0; Frame <= Frames + 1; ++Frame)
	{
		FTransform Now[BoneCount];
		const bool bInClip = Frame <= Frames;
		if (bInClip)
		{
			Sample(Frame * SampleSeconds, Now);
			const double LedgeZ = Now[WarpPoint].GetLocation().Z;
			Clip.LedgeAboveRoot.Add(LedgeZ - Now[Root].GetLocation().Z);
			Clip.LedgeAboveLowest.Add(LedgeZ - FMath::Min3(Now[Root].GetLocation().Z, Now[BallL].GetLocation().Z, Now[BallR].GetLocation().Z));
			Clip.LedgeAhead.Add(LedgeAhead(Now));
		}
		for (int32 Side = HandL; Side <= HandR; ++Side)
		{
			// The extracted root stays still, so the wrist needs the warp point from the same frame (ADR-22).
			const FVector Offset = bInClip ? Now[Side].GetTranslation() - Now[WarpPoint].GetTranslation() : FVector(BIG_NUMBER);
			const double Past = FVector::DotProduct(Offset, Forward);
			const bool bOnLedge = FMath::Abs(Offset.Z) <= HandContactHeightCm && FMath::Abs(Past) <= HandContactDepthCm;
			if (bInClip && Clip.HandOverEdge <= 0.f && Past >= 0.0 && Frame * SampleSeconds < Clip.WarpEnd)
			{
				Clip.HandOverEdge = Frame * SampleSeconds;
			}
			if (bOnLedge)
			{
				++RunFrames[Side];
				RunSum[Side] += Now[Side].GetRelativeTransform(Now[WarpPoint]).GetTranslation();
				continue;
			}
			if (RunFrames[Side] > BestFrames[Side])
			{
				BestFrames[Side] = RunFrames[Side];
				Clip.HandStart[Side] = (Frame - RunFrames[Side]) * SampleSeconds;
				Clip.HandEnd[Side] = (Frame - 1) * SampleSeconds;
				Clip.HandOffset[Side] = RunSum[Side] / RunFrames[Side];
			}
			RunFrames[Side] = 0;
			RunSum[Side] = FVector::ZeroVector;
		}
	}
	ResolveRiseEnd(Clip);
	return Clip;
}

bool ARTraversalClip::InBlendOutWindow(const UAnimMontage& Montage, float Position)
{
	return Montage.Notifies.ContainsByPredicate([Position](const FAnimNotifyEvent& Event)
	{
		return Event.NotifyStateClass && Event.NotifyStateClass->IsA<UAnimNotifyState_MontageBlendOut>()
			&& Position >= Event.GetTriggerTime() && Position <= Event.GetEndTriggerTime();
	});
}
