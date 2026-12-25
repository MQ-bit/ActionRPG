// Copyright Epic Games, Inc. All Rights Reserved.

#include "Dev/ARGunMotionTest.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/BlendSpace.h"
#include "Components/InputComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	constexpr float VelocityInterpSpeed = 8.f;

	FText GetLabel(EARGunMotion Motion)
	{
		const TCHAR* Current = Motion == EARGunMotion::None ? TEXT("1  총 없음 (지금 게임)")
			: Motion == EARGunMotion::UpperBody             ? TEXT("2  상체만 덮기 (Tactical FPS 방식)")
															: TEXT("3  온몸 동작 (Gamma 방식, 걷기와 달리기만)");
		return FText::FromString(FString::Printf(TEXT("%s\n\n키 1 / 2 / 3 : 동작 바꾸기\n왼쪽 마우스를 누른 채 : 조준 이동"), Current));
	}
}

AARGunMotionTest::AARGunMotionTest()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AARGunMotionTest::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport(); Viewport && Overlay)
	{
		Viewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
	}
	Overlay.Reset();
	Label.Reset();
	Super::EndPlay(EndPlayReason);
}

void AARGunMotionTest::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Player.IsValid() && !FindPlayer())
	{
		return;
	}
	if (Motion == EARGunMotion::UpperBody)
	{
		LoopHold();
	}
	MoveTwin(DeltaSeconds);
}

bool AARGunMotionTest::FindPlayer()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	Player = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
	if (!Player.IsValid())
	{
		return false;
	}

	USkeletalMeshComponent* Body = Player->GetMesh();
	Twin = NewObject<USkeletalMeshComponent>(Player.Get(), TEXT("GunMotionTwin"));
	Twin->SetupAttachment(Body);
	Twin->SetSkeletalMeshAsset(Body->GetSkeletalMeshAsset());
	for (int32 Index = 0; Index < Body->GetNumMaterials(); ++Index)
	{
		Twin->SetMaterial(Index, Body->GetMaterial(Index));
	}
	for (int32 LOD = 0; LOD < Body->GetNumLODs(); ++LOD)
	{
		for (int32 Index = 0; Index < Body->GetNumMaterials(); ++Index)
		{
			Twin->ShowMaterialSection(Index, INDEX_NONE, Body->IsMaterialSectionShown(Index, LOD), LOD);
		}
	}
	Twin->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// The post-process graph is the parkour IK, which follows the character's own animation.
	Twin->SetDisablePostProcessBlueprint(true);
	Twin->RegisterComponent();
	Twin->PlayAnimation(FullBodyMove, true);
	Gun = Cast<UStaticMeshComponent>(Player->GetDefaultSubobjectByName(TEXT("PistolMesh")));

	if (!InputComponent)
	{
		EnableInput(PC);
		const TPair<FKey, EARGunMotion> Keys[] = {
			{EKeys::One, EARGunMotion::None}, {EKeys::Two, EARGunMotion::UpperBody}, {EKeys::Three, EARGunMotion::FullBody}};
		for (const TPair<FKey, EARGunMotion>& Key : Keys)
		{
			FInputKeyBinding Binding(FInputChord(Key.Key), IE_Pressed);
			Binding.KeyDelegate.GetDelegateForManualSet().BindUObject(this, &AARGunMotionTest::SetMotion, Key.Value);
			InputComponent->KeyBindings.Add(Binding);
		}
	}
	if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport(); Viewport && !Overlay)
	{
		// clang-format off
		Overlay = SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(32.f).Visibility(EVisibility::HitTestInvisible)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.6f)).Padding(16.f)
			[
				SAssignNew(Label, STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 24)).ColorAndOpacity(FLinearColor::White)
			]
		];
		// clang-format on
		Viewport->AddViewportWidgetContent(Overlay.ToSharedRef());
	}
	SetMotion(Motion);
	return true;
}

void AARGunMotionTest::SetMotion(EARGunMotion NewMotion)
{
	Motion = NewMotion;
	if (Label)
	{
		Label->SetText(GetLabel(Motion));
	}
	if (!Player.IsValid() || !Twin)
	{
		return;
	}
	USkeletalMeshComponent* Body = Player->GetMesh();
	const bool bFullBody = Motion == EARGunMotion::FullBody;
	Body->SetHiddenInGame(bFullBody);
	Twin->SetHiddenInGame(!bFullBody);
	USkeletalMeshComponent* Shown = bFullBody ? Twin.Get() : Body;
	Player->ForEachComponent<USkeletalMeshComponent>(false, [this, Body, Shown](USkeletalMeshComponent* Cloth)
	{
		const USkinnedMeshComponent* Leader = Cloth->LeaderPoseComponent.Get();
		if (Leader && (Leader == Body || Leader == Twin))
		{
			Cloth->SetLeaderPoseComponent(Shown);
		}
	});
	if (Gun.IsValid())
	{
		Gun->AttachToComponent(Shown, FAttachmentTransformRules::KeepRelativeTransform, TEXT("weapon_r"));
		Gun->SetHiddenInGame(Motion == EARGunMotion::None);
	}
	if (UAnimInstance* Anim = Body->GetAnimInstance(); Anim && HoldMontage.IsValid() && Motion != EARGunMotion::UpperBody)
	{
		Anim->Montage_Stop(0.25f, HoldMontage.Get());
	}
}

void AARGunMotionTest::LoopHold()
{
	UAnimInstance* Anim = Player->GetMesh()->GetAnimInstance();
	// UpperBody shares the slot group with every action montage: the hold yields to them and comes back once none is active.
	if (!HoldAnim || !Anim || Anim->GetCurrentActiveMontage())
	{
		return;
	}
	HoldMontage = Anim->PlaySlotAnimationAsDynamicMontage(HoldAnim, TEXT("UpperBody"), 0.25f, 0.25f);
	if (HoldMontage.IsValid())
	{
		const FName Section = HoldMontage->GetSectionName(0);
		Anim->Montage_SetNextSection(Section, Section, HoldMontage.Get());
	}
}

void AARGunMotionTest::MoveTwin(float DeltaSeconds)
{
	UAnimSingleNodeInstance* Anim = Twin ? Twin->GetSingleNodeInstance() : nullptr;
	if (!Anim || !FullBodyMove)
	{
		return;
	}
	const FVector Target = Player->GetActorRotation().UnrotateVector(Player->GetVelocity());
	LocalVelocity = FMath::VInterpTo(LocalVelocity, FVector(Target.X, Target.Y, 0.0), DeltaSeconds, VelocityInterpSpeed);
	const float Speed = LocalVelocity.Size2D();
	const float Direction = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X));

	// Below half the walk clips' speed the idle blends in; from there up to it the walk itself plays slower.
	const float SlowestWalk = WalkClipSpeed * 0.5f;
	const FVector Input(Direction, Speed < SlowestWalk ? Speed * 2.f : FMath::Max(Speed, WalkClipSpeed), 0.0);
	const float StrideRate = FMath::Clamp(Speed / WalkClipSpeed, 0.5f, 1.f);

	// A blend space plays at the blended clip length, so the long idle would slow the steps down.
	TArray<FBlendSampleData> Samples;
	int32 Triangulation = INDEX_NONE;
	FullBodyMove->GetSamplesFromBlendInput(Input, Samples, Triangulation, true);
	float Length = 0.f, MoveLength = 0.f, MoveWeight = 0.f;
	for (const FBlendSampleData& Sample : Samples)
	{
		const FBlendSample& Clip = FullBodyMove->GetBlendSample(Sample.SampleDataIndex);
		const float ClipLength = Clip.Animation ? Clip.Animation->GetPlayLength() : 0.f;
		Length += Sample.TotalWeight * ClipLength;
		if (Clip.SampleValue.Y > 0.0)
		{
			MoveLength += Sample.TotalWeight * ClipLength;
			MoveWeight += Sample.TotalWeight;
		}
	}
	const float StepRate = MoveLength > 0.f ? StrideRate * Length * MoveWeight / MoveLength : 1.f;

	Anim->SetBlendSpacePosition(Input);
	Anim->SetPlayRate(MoveWeight > 0.05f ? StepRate : 1.f);
}
