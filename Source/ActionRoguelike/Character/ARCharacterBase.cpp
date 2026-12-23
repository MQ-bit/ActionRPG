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
	// The tree of a dying AI must not restart.
	bStunStoppedBrain = false;
	// A body that lies unconscious stays down.
	if (IsStunned() && !IsKnockedOut())
	{
		EndStun();
	}

	AbilitySystemComponent->AddLooseGameplayTag(TAG_State_Dead.GetTag());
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
	}

	OnDeath();
	OnDied.Broadcast(this);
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