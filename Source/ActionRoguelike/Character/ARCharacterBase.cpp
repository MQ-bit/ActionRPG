// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/ARCharacterBase.h"

#include "AIController.h"
#include "Character/ARCharacterMovementComponent.h"
#include "Animation/AnimMontage.h"
#include "BrainComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GAS/ARAbilitySystemComponent.h"
#include "GAS/ARAttributeSet.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARGE_Energy.h"
#include "TimerManager.h"
#include "Types/TagTypes.h"

AARCharacterBase::AARCharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UARCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	// AGASPCharacter turns ticking on; the subclasses that need it turn it on themselves.
	PrimaryActorTick.bCanEverTick = false;

	AbilitySystemComponent = CreateDefaultSubobject<UARAbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	AttributeSet = CreateDefaultSubobject<UARAttributeSet>(TEXT("AttributeSet"));
}

UAbilitySystemComponent* AARCharacterBase::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

ETeamAttitude::Type AARCharacterBase::GetTeamAttitudeTowards(const AActor& Other) const
{
	const IGenericTeamAgentInterface* OtherAgent = Cast<const IGenericTeamAgentInterface>(&Other);
	if (!OtherAgent)
	{
		return ETeamAttitude::Neutral;
	}

	const uint8 OtherTeam = OtherAgent->GetGenericTeamId().GetId();
	if (TeamId == ARTeam::NoTeam || OtherTeam == ARTeam::NoTeam)
	{
		return ETeamAttitude::Neutral;
	}
	return ARTeam::IsHostile(TeamId, OtherTeam) ? ETeamAttitude::Hostile : ETeamAttitude::Friendly;
}

void AARCharacterBase::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	for (USkeletalMesh* FollowerMesh : FollowerMeshes)
	{
		if (!FollowerMesh)
		{
			continue;
		}
		USkeletalMeshComponent* Follower = NewObject<USkeletalMeshComponent>(this);
		// The editor reruns construction on every property change; this flag lets it remove the previous followers first.
		Follower->CreationMethod = EComponentCreationMethod::UserConstructionScript;
		Follower->SetSkeletalMeshAsset(FollowerMesh);
		Follower->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Follower->bUseBoundsFromLeaderPoseComponent = true;
		Follower->SetupAttachment(GetMesh());
		Follower->SetLeaderPoseComponent(GetMesh());
		Follower->RegisterComponent();
	}
}

void AARCharacterBase::BeginPlay()
{
	Super::BeginPlay();

	// Owner and avatar are the same actor.
	AbilitySystemComponent->InitAbilityActorInfo(this, this);

	for (const TSubclassOf<UARGameplayAbility>& AbilityClass : StartupAbilities)
	{
		AbilitySystemComponent->GiveStartupAbility(AbilityClass);
	}

	AttributeSet->OnHealthChanged.AddUObject(this, &AARCharacterBase::HandleHealthChanged);
	AttributeSet->OnEnergyChanged.AddUObject(this, &AARCharacterBase::HandleEnergyChanged);
}

void AARCharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AttributeSet)
	{
		AttributeSet->OnHealthChanged.RemoveAll(this);
		AttributeSet->OnEnergyChanged.RemoveAll(this);
	}
	StopEnergyRegen();
	GetWorldTimerManager().ClearTimer(StunTimer);
	GetWorldTimerManager().ClearTimer(GetUpTimer);
	GetWorldTimerManager().ClearTimer(StandUpTimer);
	GetWorldTimerManager().ClearTimer(RagdollTimer);

	Super::EndPlay(EndPlayReason);
}

void AARCharacterBase::HandleHealthChanged(float OldValue, float NewValue, float MaxHealth)
{
	if (NewValue <= 0.f)
	{
		Die();
	}
}

void AARCharacterBase::HandleEnergyChanged(float OldValue, float NewValue, float MaxEnergy)
{
	if (NewValue < OldValue)
	{
		StopEnergyRegen();
		if (EnergyRegenPerSecond > 0.f)
		{
			GetWorldTimerManager().SetTimer(EnergyRegenTimer, this, &AARCharacterBase::StartEnergyRegen, EnergyRegenDelay, false);
		}
	}
	else if (NewValue >= MaxEnergy)
	{
		StopEnergyRegen();
	}
}

void AARCharacterBase::StartEnergyRegen()
{
	if (AttributeSet->GetEnergy() >= AttributeSet->GetMaxEnergy())
	{
		return;
	}

	FGameplayEffectSpecHandle Spec = AbilitySystemComponent->MakeOutgoingSpec(UARGE_EnergyRegen::StaticClass(), 1.f, AbilitySystemComponent->MakeEffectContext());
	if (Spec.IsValid())
	{
		Spec.Data->SetSetByCallerMagnitude(TAG_Data_Energy.GetTag(), EnergyRegenPerSecond * UARGE_EnergyRegen::PeriodSeconds);
		EnergyRegenHandle = AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}
}

void AARCharacterBase::StopEnergyRegen()
{
	GetWorldTimerManager().ClearTimer(EnergyRegenTimer);
	if (EnergyRegenHandle.IsValid())
	{
		AbilitySystemComponent->RemoveActiveGameplayEffect(EnergyRegenHandle);
		EnergyRegenHandle.Invalidate();
	}
}

void AARCharacterBase::Die()
{
	if (bDead)
	{
		return;
	}
	bDead = true;
	GetWorldTimerManager().ClearTimer(StunTimer);
	GetWorldTimerManager().ClearTimer(GetUpTimer);
	GetWorldTimerManager().ClearTimer(StandUpTimer);
	// The tree of a dying AI must not restart.
	bStunStoppedBrain = false;
	// A body that lies unconscious stays down.
	if (IsStunned() && !IsKnockedOut())
	{
		EndStun();
	}

	AbilitySystemComponent->AddLooseGameplayTag(TAG_State_Dead.GetTag());
	// Before the cancel: ending a path move can zero it.
	const FVector Velocity = GetVelocity();
	AbilitySystemComponent->CancelAllAbilities();

	GetCharacterMovement()->DisableMovement();
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// An AI controller stops its behavior tree with the pawn; a player keeps the controller but loses input.
	if (AController* PawnController = GetController())
	{
		if (Cast<AAIController>(PawnController))
		{
			DetachFromControllerPendingDestroy();
		}
		else if (APlayerController* PlayerController = Cast<APlayerController>(PawnController))
		{
			DisableInput(PlayerController);
		}
	}

	if (DeathMontage && !IsKnockedOut())
	{
		PlayAnimMontage(DeathMontage);
		// The death clips only start the fall and end on the feet: physics has to finish it, or the body blends back to idle.
		GetWorldTimerManager().SetTimer(RagdollTimer, this, &AARCharacterBase::StartRagdoll, DeathRagdollDelay, false);
	}
	else
	{
		StartRagdoll();
		GetMesh()->SetAllPhysicsLinearVelocity(Velocity);
	}

	OnDeath();
	OnDied.Broadcast(this);
}

void AARCharacterBase::StartRagdoll()
{
	if (!GetMesh()->GetPhysicsAsset())
	{
		return;
	}
	GetMesh()->SetCollisionProfileName(TEXT("Ragdoll"));
	// No queries: a corpse must not stop the camera, thrown props or parkour traces.
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	GetMesh()->SetSimulatePhysics(true);
}

void AARCharacterBase::Stagger(const FVector& LaunchVelocity, float StunSeconds)
{
	if (bDead || IsKnockedOut())
	{
		return;
	}
	if (StunSeconds > 0.f)
	{
		// Before the launch: ending a path move can zero the velocity.
		BeginStun(StunSeconds, StunMontage);
	}
	LaunchCharacter(LaunchVelocity, true, true);
}

void AARCharacterBase::KnockOut(float Seconds)
{
	if (bDead || IsKnockedOut() || Seconds <= 0.f)
	{
		return;
	}
	AbilitySystemComponent->AddLooseGameplayTag(TAG_State_KnockedOut.GetTag());
	BeginStun(Seconds, KnockOutMontage);
	GetWorldTimerManager().ClearTimer(StandUpTimer);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	if (!GetCharacterMovement()->IsFalling())
	{
		LieDownCollision();
	}
	if (GetUpMontage)
	{
		const float LyingSeconds = FMath::Max(Seconds - GetUpMontage->GetPlayLength(), UE_KINDA_SMALL_NUMBER);
		GetWorldTimerManager().SetTimer(GetUpTimer, this, &AARCharacterBase::GetUp, LyingSeconds, false);
	}
}

void AARCharacterBase::GetUp()
{
	PlayAnimMontage(GetUpMontage);
}

void AARCharacterBase::LieDownCollision()
{
	if (!GetMesh()->GetPhysicsAsset())
	{
		return;
	}
	// Floors can be of the props' type, so a capsule that ignores it would fall through them if it still moved.
	GetCharacterMovement()->DisableMovement();
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Ignore);
	GetMesh()->SetCollisionResponseToAllChannels(ECR_Ignore);
	GetMesh()->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
}

void AARCharacterBase::StandUpCollision()
{
	const AARCharacterBase* Standing = GetClass()->GetDefaultObject<AARCharacterBase>();
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_WorldDynamic, Standing->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_WorldDynamic));
	GetMesh()->SetCollisionResponseToChannels(Standing->GetMesh()->GetCollisionResponseToChannels());
	GetMesh()->SetCollisionEnabled(Standing->GetMesh()->GetCollisionEnabled());
	if (GetCharacterMovement()->MovementMode == MOVE_None)
	{
		GetCharacterMovement()->SetDefaultMovementMode();
	}
	BlockPawnsWhenClear();
}

void AARCharacterBase::BlockPawnsWhenClear()
{
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ARStandUp), false, this);
	// Blocking right away would push whoever stands here out in a single frame.
	if (GetWorld()->OverlapAnyTestByObjectType(GetActorLocation(), GetActorQuat(), FCollisionObjectQueryParams(ECC_Pawn),
			GetCapsuleComponent()->GetCollisionShape(), Params))
	{
		GetWorldTimerManager().SetTimer(StandUpTimer, this, &AARCharacterBase::BlockPawnsWhenClear, 0.1f, false);
		return;
	}
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
}

void AARCharacterBase::OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PrevMovementMode, PreviousCustomMode);
	// GASP takes flying for ground: at a grab it would play a stop and shrink the stride to nothing, which pulls the feet together in one frame.
	if (GetCharacterMovement()->MovementMode == MOVE_Flying
		&& (AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Hanging.GetTag()) || AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_HoldWall.GetTag())
			|| AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_BarSwing.GetTag())))
	{
		MovementMode = MovementModeTags::InAir;
	}
}

void AARCharacterBase::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	if (IsKnockedOut())
	{
		LieDownCollision();
	}
}

void AARCharacterBase::BeginStun(float Seconds, UAnimMontage* Montage)
{
	AAIController* AIController = Cast<AAIController>(GetController());
	if (AIController)
	{
		AIController->StopMovement();
	}
	if (!IsStunned())
	{
		AbilitySystemComponent->AddLooseGameplayTag(TAG_State_Stunned.GetTag());
	}
	AbilitySystemComponent->CancelAllAbilities();
	UBrainComponent* Brain = AIController ? AIController->GetBrainComponent() : nullptr;
	if (Brain && Brain->IsRunning())
	{
		Brain->StopLogic(TEXT("Stunned"));
		bStunStoppedBrain = true;
	}
	if (Montage)
	{
		PlayAnimMontage(Montage);
	}
	GetWorldTimerManager().SetTimer(StunTimer, this, &AARCharacterBase::EndStun, Seconds, false);
}

bool AARCharacterBase::IsStunned() const
{
	return AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_Stunned.GetTag());
}

bool AARCharacterBase::IsKnockedOut() const
{
	return AbilitySystemComponent->HasMatchingGameplayTag(TAG_State_KnockedOut.GetTag());
}

void AARCharacterBase::EndStun()
{
	if (IsKnockedOut())
	{
		StandUpCollision();
	}
	AbilitySystemComponent->SetLooseGameplayTagCount(TAG_State_Stunned.GetTag(), 0);
	AbilitySystemComponent->SetLooseGameplayTagCount(TAG_State_KnockedOut.GetTag(), 0);
	for (UAnimMontage* Montage : {StunMontage, KnockOutMontage})
	{
		if (Montage)
		{
			StopAnimMontage(Montage);
		}
	}
	if (bStunStoppedBrain)
	{
		bStunStoppedBrain = false;
		const AAIController* AIController = Cast<AAIController>(GetController());
		// Restarted from the root, so the tree acts on what the blackboard learned during the stun (e.g. where the hit came from).
		if (UBrainComponent* Brain = AIController ? AIController->GetBrainComponent() : nullptr)
		{
			Brain->RestartLogic();
		}
	}
}