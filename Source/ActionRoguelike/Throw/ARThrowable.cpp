// Copyright Epic Games, Inc. All Rights Reserved.

#include "Throw/ARThrowable.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Character/ARCharacterBase.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ARNoise.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GAS/ARGameplayTags.h"
#include "GAS/ARGE_Damage.h"
#include "GenericTeamAgentInterface.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Materials/MaterialInterface.h"
#include "Throw/ARThrowPropData.h"
#include "Throw/ARThrowShakes.h"
#include "TimerManager.h"
#include "Perception/AISense_Damage.h"
#include "Perception/AISense_Hearing.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** A held prop this close to where it lay has barely left it: a drop puts it back instead of letting it fall. */
	constexpr float StillAtRestCm = 10.f;
	constexpr float MaxFallSeconds = 3.f;

	void Hitstop(UWorld* World, float Dilation, float RealSeconds)
	{
		if (!World || RealSeconds <= 0.f)
		{
			return;
		}
		UGameplayStatics::SetGlobalTimeDilation(World, Dilation);
		FTimerHandle Handle;
		// Timers run on dilated time. Back to 1, not to a saved value: nothing else in the game changes time dilation.
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(World, [World]() { UGameplayStatics::SetGlobalTimeDilation(World, 1.f); }),
			RealSeconds * Dilation, false);
	}
}

AARThrowable::AARThrowable()
{
	// Saved maps keep each placed prop's location on its root under the name "Trigger" (it was the pick-up trigger): renaming it moves them to the origin.
	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Trigger"));
	Collision->InitSphereRadius(5.f);
	Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Collision->SetNotifyRigidBodyCollision(true);
	Collision->OnComponentHit.AddDynamic(this, &AARThrowable::OnHit);
	RootComponent = Collision;

	// shortcut: an engine cylinder stands in for a bottle mesh; set a real one in a Blueprint subclass or on the placed actor.
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Collision);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetRelativeScale3D(FVector(0.08f, 0.08f, 0.25f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cylinder.Succeeded())
	{
		Mesh->SetStaticMesh(Cylinder.Object);
	}

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->UpdatedComponent = Collision;
	Movement->InitialSpeed = 0.f;
	// The mesh tumbles instead (Tick).
	Movement->bRotationFollowsVelocity = false;
	Movement->bShouldBounce = false;
	Movement->Bounciness = 0.25f;
	Movement->Friction = 0.6f;
	Movement->bAutoActivate = false;
	Movement->OnProjectileStop.AddDynamic(this, &AARThrowable::OnFallStopped);

	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	EnemyHitShake = UARThrowEnemyHitShake::StaticClass();
	SurfaceHitShake = UARThrowSurfaceHitShake::StaticClass();

	static ConstructorHelpers::FObjectFinder<USoundBase> Break(TEXT("/Game/Audio/Throw/S_Throw_Break.S_Throw_Break"));
	static ConstructorHelpers::FObjectFinder<USoundBase> EnemyHit(TEXT("/Game/Audio/Throw/S_Throw_HitEnemy.S_Throw_HitEnemy"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Dropped(TEXT("/Game/Audio/Throw/S_Throw_Drop.S_Throw_Drop"));
	BreakSound = Break.Object;
	EnemyHitSound = EnemyHit.Object;
	DropSound = Dropped.Object;
	static ConstructorHelpers::FObjectFinder<USoundBase> Blast(TEXT("/Game/Audio/Throw/S_Throw_Explode.S_Throw_Explode"));
	ExplosionSound = Blast.Object;
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> Impact(TEXT("/Game/VFX/Throw/NS_Throw_Impact.NS_Throw_Impact"));
	ImpactEffect = Impact.Object;
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> Explosion(TEXT("/Game/VFX/Throw/NS_Throw_Explosion.NS_Throw_Explosion"));
	ExplosionEffect = Explosion.Object;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Highlight(TEXT("/Game/VFX/Throw/M_Throw_GrabHighlight.M_Throw_GrabHighlight"));
	GrabHighlightMaterial = Highlight.Object;
}

void AARThrowable::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyProp();
}

void AARThrowable::BeginPlay()
{
	Super::BeginPlay();
	if (Prop)
	{
		StandOnFloor();
	}
	MeshRestRotation = Mesh->GetRelativeRotation().Quaternion();
	FlightRadius = Collision->GetUnscaledSphereRadius();
}

void AARThrowable::SetProp(UARThrowPropData* NewProp)
{
	Prop = NewProp;
	ApplyProp();
	if (HasActorBegunPlay())
	{
		StandOnFloor();
		MeshRestRotation = Mesh->GetRelativeRotation().Quaternion();
		FlightRadius = Collision->GetUnscaledSphereRadius();
	}
}

void AARThrowable::ApplyProp()
{
	if (!Prop || !Prop->Mesh)
	{
		return;
	}
	Mesh->SetStaticMesh(Prop->Mesh);
	Mesh->SetRelativeScale3D(FVector::OneVector);
	Mesh->SetRelativeRotation(FRotator::ZeroRotator);
	// Centred on the root: it tumbles about its middle and the flight sphere sits on it.
	const FBox Box = Prop->Mesh->GetBoundingBox();
	Mesh->SetRelativeLocation(-Box.GetCenter());
	const FVector Half = Box.GetExtent();
	Collision->SetSphereRadius(static_cast<float>(Half.X + Half.Y + Half.Z) / 3.f, false);
	TumbleDegreesPerSecond = Prop->TumbleDegreesPerSecond;
}

void AARThrowable::SetHighlighted(bool bOn)
{
	bHighlighted = bOn;
	Mesh->SetOverlayMaterial(bOn ? GrabHighlightMaterial.Get() : nullptr);
}

void AARThrowable::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (State == EState::Flying)
	{
		const FVector Axis = FVector::CrossProduct(Movement->Velocity.GetSafeNormal(), FVector::UpVector).GetSafeNormal();
		if (!Axis.IsNearlyZero())
		{
			// About the flight sphere's centre, not the mesh pivot: a prop mesh's pivot is usually at its bottom.
			const FQuat Turn(Axis, FMath::DegreesToRadians(TumbleDegreesPerSecond * DeltaSeconds));
			const FVector Centre = Collision->GetComponentLocation();
			Mesh->SetWorldLocationAndRotation(Centre + Turn.RotateVector(Mesh->GetComponentLocation() - Centre), Turn * Mesh->GetComponentQuat());
		}
	}
	else if (State == EState::Falling && (FallSeconds += DeltaSeconds) > MaxFallSeconds)
	{
		// A prop that keeps rolling (a slope) rests where it is.
		Settle();
	}
}

bool AARThrowable::Grab(APawn* Holder)
{
	if (State != EState::Resting)
	{
		return false;
	}
	RestTransform = GetActorTransform();
	SetInstigator(Holder);
	State = EState::Held;
	return true;
}

void AARThrowable::Drop()
{
	if (State != EState::Held)
	{
		return;
	}
	APawn* Holder = GetInstigator();
	auto IsStuckAt = [this, Holder](float Radius)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ARThrowableDrop), false, this);
		Params.AddIgnoredActor(Holder);
		return GetWorld() && GetWorld()->OverlapBlockingTestByChannel(GetActorLocation(), FQuat::Identity, ECC_WorldDynamic,
			FCollisionShape::MakeSphere(Radius), Params);
	};
	// Falling on a sphere as tall as the prop keeps it from sinking into the floor; one that only fits small falls small.
	const float TallRadius = Mesh->Bounds.BoxExtent.Z;
	const bool bFitsTall = !IsStuckAt(TallRadius);
	// Released inside a wall or table (a pull passes through them), it could not fall: it goes back to where it lay.
	// Half the radius: a hold point pulled in short of a wall leaves the prop touching it, which is no reason to put it back.
	if (FVector::Dist(GetActorLocation(), RestTransform.GetLocation()) < StillAtRestCm || (!bFitsTall && IsStuckAt(FlightRadius * 0.5f)))
	{
		SetActorTransform(RestTransform);
		SetInstigator(nullptr);
		State = EState::Resting;
		return;
	}
	if (bFitsTall)
	{
		Collision->SetSphereRadius(TallRadius / Collision->GetShapeScale(), false);
	}
	State = EState::Falling;
	FallSeconds = 0.f;
	bFallHeard = false;
	Collision->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
	if (Holder)
	{
		Collision->IgnoreActorWhenMoving(Holder, true);
	}
	Movement->bShouldBounce = true;
	Movement->ProjectileGravityScale = 1.f;
	// A projectile at rest may not start simulating: a slight push down.
	Movement->Velocity = FVector(0.0, 0.0, -50.0);
	Movement->Activate(true);
	SetActorTickEnabled(true);
}

void AARThrowable::OnFallStopped(const FHitResult& /*Hit*/)
{
	if (State == EState::Falling)
	{
		Settle();
	}
}

void AARThrowable::Settle()
{
	Movement->StopMovementImmediately();
	Movement->Deactivate();
	// A projectile that stops by itself lets go of the component it moves.
	Movement->SetUpdatedComponent(Collision);
	Movement->bShouldBounce = false;
	Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Collision->SetSphereRadius(FlightRadius, false);
	Collision->ClearMoveIgnoreComponents();
	Collision->ClearMoveIgnoreActors();
	SetActorRotation(RestTransform.GetRotation());
	Mesh->SetRelativeRotation(MeshRestRotation);
	StandOnFloor();
	RestTransform = GetActorTransform();
	SetInstigator(nullptr);
	SetActorTickEnabled(false);
	State = EState::Resting;
}

void AARThrowable::StandOnFloor()
{
	// By its mesh's lowest point, so a prop of any mesh neither floats nor sinks.
	FHitResult Floor;
	const FVector At = GetActorLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ARThrowableSettle), false, this);
	// Static and dynamic objects only: a prop must not come to rest on a character who then walks away.
	const FCollisionObjectQueryParams Ground(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic));
	if (GetWorld() && GetWorld()->LineTraceSingleByObjectType(Floor, At, At - FVector(0.0, 0.0, 200.0), Ground, Params))
	{
		AddActorWorldOffset(FVector(0.0, 0.0, Floor.ImpactPoint.Z - Mesh->Bounds.GetBox().Min.Z));
	}
}

void AARThrowable::BreakIntoPieces(const FHitResult& Hit, const FVector& Velocity, float BurstSpeed) const
{
	UWorld* World = GetWorld();
	if (!Prop || Prop->Pieces.IsEmpty() || !World)
	{
		return;
	}
	// The flight sphere is rounder than the mesh: at the hit a corner may already be inside the surface, and a piece starting there falls through.
	FTransform At = Mesh->GetComponentTransform();
	const FVector Normal = Hit.ImpactNormal.GetSafeNormal();
	const FVector Extent = Mesh->Bounds.BoxExtent;
	const double Depth = FVector::DotProduct(Hit.ImpactPoint - Mesh->Bounds.Origin, Normal)
		+ FMath::Abs(Extent.X * Normal.X) + FMath::Abs(Extent.Y * Normal.Y) + FMath::Abs(Extent.Z * Normal.Z);
	At.AddToTranslation(Normal * FMath::Max(Depth, 0.0));

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Debris = World->SpawnActor<AActor>(AActor::StaticClass(), At, Params);
	if (!Debris)
	{
		return;
	}
	const FVector Middle = Collision->GetComponentLocation() + (At.GetLocation() - Mesh->GetComponentLocation());
	for (UStaticMesh* PieceMesh : Prop->Pieces)
	{
		if (!PieceMesh)
		{
			continue;
		}
		UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(Debris);
		Piece->SetMobility(EComponentMobility::Movable);
		Piece->SetStaticMesh(PieceMesh);
		Piece->SetWorldTransform(At);
		Piece->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
		// Physics only: no trace or sweep (the next throw, its preview, sight, the camera) ever stops on a piece.
		Piece->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
		// The pieces start fitted together: colliding with each other would blast them apart; with characters, trip them.
		Piece->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
		Piece->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		if (!Debris->GetRootComponent())
		{
			Debris->SetRootComponent(Piece);
		}
		Piece->RegisterComponent();
		Piece->SetSimulatePhysics(true);
		const FVector Out = (Piece->Bounds.Origin - Middle).GetSafeNormal();
		Piece->SetPhysicsLinearVelocity(Velocity * PieceCarryShare + (Out + FVector(0.0, 0.0, 0.5)) * BurstSpeed);
		Piece->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * FMath::FRandRange(90.f, 360.f));
	}
	Debris->SetLifeSpan(PieceLifeSeconds);
}

float AARThrowable::GetCollisionRadius() const
{
	return Collision->GetScaledSphereRadius();
}

void AARThrowable::Launch(const FVector& Velocity, float GravityScale)
{
	Movement->ProjectileGravityScale = GravityScale;
	State = EState::Flying;
	Collision->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
	LaunchOrigin = GetActorLocation();
	if (APawn* Thrower = GetInstigator())
	{
		Collision->IgnoreActorWhenMoving(Thrower, true);
		LaunchOrigin = Thrower->GetActorLocation();
	}
	Movement->Velocity = Velocity;
	Movement->Activate();
	SetActorTickEnabled(true);
	// A prop that never lands (thrown off the map) still goes away.
	SetLifeSpan(10.f);
}

void AARThrowable::OnHit(UPrimitiveComponent* /*HitComponent*/, AActor* OtherActor, UPrimitiveComponent* /*OtherComp*/, FVector /*NormalImpulse*/, const FHitResult& Hit)
{
	if (State == EState::Falling && !bFallHeard)
	{
		bFallHeard = true;
		UAISense_Hearing::ReportNoiseEvent(this, Hit.ImpactPoint, ARNoise::LoudnessForRadius(DropNoiseRadius), GetInstigator());
		UGameplayStatics::PlaySoundAtLocation(this, DropSound, Hit.ImpactPoint, 1.f, FMath::FRandRange(0.92f, 1.08f));
		return;
	}
	if (State != EState::Flying)
	{
		return;
	}
	State = EState::Broken;
	if (IsExplosive())
	{
		// Off the surface, so the wall check from the blast does not start inside it.
		Explode(Hit.ImpactPoint + Hit.ImpactNormal * 20.0);
		BreakIntoPieces(Hit, Movement->Velocity, ExplosionPieceSpeed);
		Destroy();
		return;
	}

	// Enemy hearing only takes noises from the other team, so the noise is the thrower's.
	UAISense_Hearing::ReportNoiseEvent(this, Hit.ImpactPoint, ARNoise::LoudnessForRadius(NoiseRadius), GetInstigator());

	FVector Push = Movement->Velocity.GetSafeNormal2D();
	if (Push.IsNearlyZero() && OtherActor)
	{
		Push = (OtherActor->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	}
	const bool bHitEnemy = DamageIfHostile(OtherActor, Damage, Push * KnockbackSpeed + FVector(0.0, 0.0, KnockbackLiftSpeed), Hit.ImpactPoint);
	if (bHitEnemy)
	{
		Hitstop(GetWorld(), HitstopDilation, HitstopSeconds);
	}
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ImpactEffect, Hit.ImpactPoint, Hit.ImpactNormal.Rotation());
	UGameplayStatics::PlaySoundAtLocation(this, BreakSound, Hit.ImpactPoint, 1.f, FMath::FRandRange(0.92f, 1.08f));
	if (bHitEnemy)
	{
		UGameplayStatics::PlaySoundAtLocation(this, EnemyHitSound, Hit.ImpactPoint, 1.f, FMath::FRandRange(0.92f, 1.08f));
	}
	if (const TSubclassOf<UCameraShakeBase> Shake = bHitEnemy ? EnemyHitShake : SurfaceHitShake)
	{
		const float ShakeInner = bHitEnemy ? EnemyShakeInnerRadius : SurfaceShakeInnerRadius;
		UGameplayStatics::PlayWorldCameraShake(this, Shake, Hit.ImpactPoint, ShakeInner, ShakeInner * 2.f);
	}
	BreakIntoPieces(Hit, Movement->Velocity, PieceBurstSpeed);
	Destroy();
}

bool AARThrowable::DamageIfHostile(AActor* Victim, float Amount, const FVector& Push, const FVector& At) const
{
	APawn* Thrower = GetInstigator();
	UAbilitySystemComponent* SourceASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Thrower);
	UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Victim);
	if (Amount <= 0.f || !SourceASC || !TargetASC || FGenericTeamId::GetAttitude(Thrower, Victim) != ETeamAttitude::Hostile)
	{
		return false;
	}
	FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(UARGE_Damage::StaticClass(), 1.f, SourceASC->MakeEffectContext());
	if (Spec.IsValid())
	{
		Spec.Data->SetSetByCallerMagnitude(TAG_Data_Damage.GetTag(), -Amount);
		SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
	}
	if (AARCharacterBase* HitCharacter = Cast<AARCharacterBase>(Victim))
	{
		HitCharacter->Stagger(Push, StunSeconds);
	}
	// Only the hit enemy learns where the throw came from (not where the thrower has moved since); the others only hear the impact.
	UAISense_Damage::ReportDamageEvent(GetWorld(), Victim, Thrower, Amount, LaunchOrigin, At);
	return true;
}

bool AARThrowable::IsExplosive() const
{
	return Prop && Prop->ExplosionRadius > 0.f;
}

void AARThrowable::Explode(const FVector& Centre)
{
	UWorld* World = GetWorld();
	if (!World || !IsExplosive())
	{
		return;
	}
	const float Radius = Prop->ExplosionRadius;
	UAISense_Hearing::ReportNoiseEvent(this, Centre, ARNoise::LoudnessForRadius(ExplosionNoiseRadius), GetInstigator());

	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Centre, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Radius));
	TSet<AActor*> Reached;
	bool bHitEnemy = false;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Victim = Overlap.GetActor();
		bool bAlreadyReached = false;
		Reached.Add(Victim, &bAlreadyReached);
		if (!Victim || bAlreadyReached)
		{
			continue;
		}
		// Walls shield; a character behind another does not.
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ARThrowableBlast), false, this);
		Params.AddIgnoredActor(Victim);
		if (World->LineTraceTestByObjectType(Centre, Victim->GetActorLocation(), FCollisionObjectQueryParams(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic)), Params))
		{
			continue;
		}
		const FVector Away = (Victim->GetActorLocation() - Centre).GetSafeNormal2D();
		bHitEnemy |= DamageIfHostile(Victim, Prop->ExplosionDamage, Away * ExplosionKnockbackSpeed + FVector(0.0, 0.0, KnockbackLiftSpeed), Centre);
	}

	// Resting props have no collision, so no overlap finds them.
	for (TActorIterator<AARThrowable> It(World); It; ++It)
	{
		AARThrowable* Next = *It;
		if (Next == this || !Next->IsExplosive() || (Next->State != EState::Resting && Next->State != EState::Falling)
			|| FVector::Dist(Next->Collision->GetComponentLocation(), Centre) > Radius)
		{
			continue;
		}
		// Lit: it can no longer be pulled, and a second blast does not light it again.
		Next->State = EState::Broken;
		Next->SetInstigator(GetInstigator());
		Next->LaunchOrigin = LaunchOrigin;
		FTimerHandle Fuse;
		World->GetTimerManager().SetTimer(Fuse, FTimerDelegate::CreateUObject(Next, &AARThrowable::GoOff), ChainDelaySeconds, false);
	}

	UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ExplosionEffect, Centre, FRotator::ZeroRotator, FVector(ExplosionEffectScale));
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ImpactEffect, Centre);
	UGameplayStatics::PlaySoundAtLocation(this, ExplosionSound, Centre, 1.f, FMath::FRandRange(0.92f, 1.08f));
	UGameplayStatics::PlayWorldCameraShake(this, EnemyHitShake, Centre, EnemyShakeInnerRadius, EnemyShakeInnerRadius * 2.f);
	if (bHitEnemy)
	{
		Hitstop(World, HitstopDilation, HitstopSeconds);
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AActor* Flash = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(Centre), SpawnParams))
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(Flash);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(FlashCandelas);
		Light->SetLightColor(FLinearColor(1.f, 0.55f, 0.2f));
		Light->SetAttenuationRadius(Radius * 2.f);
		Light->SetCastShadows(false);
		Light->SetWorldLocation(Centre);
		Flash->SetRootComponent(Light);
		Light->RegisterComponent();
		Flash->SetLifeSpan(FlashSeconds);
	}
}

void AARThrowable::GoOff()
{
	FHitResult Floor;
	Floor.ImpactNormal = FVector::UpVector;
	Floor.ImpactPoint = Mesh->Bounds.Origin - FVector(0.0, 0.0, Mesh->Bounds.BoxExtent.Z);
	Explode(Collision->GetComponentLocation());
	BreakIntoPieces(Floor, FVector::ZeroVector, ExplosionPieceSpeed);
	Destroy();
}
