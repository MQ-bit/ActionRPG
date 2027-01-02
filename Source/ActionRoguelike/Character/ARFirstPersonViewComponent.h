// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/ARFirstPerson.h"
#include "ARFirstPersonViewComponent.generated.h"

class AARPlayerCharacter;
class UPoseableMeshComponent;
struct FMinimalViewInfo;

/**
 * The view from the character's own eyes, on the same body and clips as the third-person view. The third-person camera keeps running
 * underneath, so a switch back finds it where it would have been. `ar.FirstPerson` holds the choice, so it outlives the restart after a death.
 */
UCLASS()
class UARFirstPersonViewComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** The player wants this view and is alive to have it. */
	bool IsFirstPerson() const;

	/** The camera is at the eyes, not on its way there or back. */
	bool IsAtEyes() const { return Blend >= 1.f && IsFirstPerson(); }

	void Toggle();

	/** The eyes in the space of the mesh, last frame. Only while the hands have to come into their view: on the run and in a jump. */
	TOptional<FTransform> GetEyesForHands() const;

	/** Moves the finished third-person View to the eyes. Call once a frame after the pose is final. */
	void Apply(FMinimalViewInfo& View, float DeltaTime);

private:
	void SetHeadHidden(bool bHide);
	void SetBodyHidden(bool bHide);
	void UpdateShadowBody();
	/** How far (cm) the eyes should be back from the wall in front of the head. */
	double GetWantedBackFromWall(const FVector& Head) const;
	FVector KeepOutOfWalls(const FVector& Head, const FVector& Eyes) const;
	/** The eyes would see the inside of a shoulder or an arm. */
	bool IsInBody(const FVector& Eyes) const;
	/** How far the view turns with the body, on top of where the player looks. */
	FRotator GetLean(const FVector& Head, bool bInMove, float DeltaTime);
	AARPlayerCharacter& GetCharacter() const;

	/** Horizontal, in degrees. `ar.FirstPerson.FieldOfView` overrides it. */
	UPROPERTY(EditDefaultsOnly, Category = "First Person", meta = (ClampMin = "60", ClampMax = "120"))
	float FieldOfView = 95.f;

	/** The eyes from the head bone (cm), with a level view. */
	UPROPERTY(EditDefaultsOnly, Category = "First Person")
	float EyeForward = 10.f;

	UPROPERTY(EditDefaultsOnly, Category = "First Person")
	float EyeUp = 10.f;

	/** How long (s) the camera takes from one view to the other. */
	UPROPERTY(EditDefaultsOnly, Category = "First Person", meta = (ClampMin = "0"))
	float SwitchSeconds = 0.25f;

	/** The engine's 10 cm would cut into a wall the face is close to. */
	UPROPERTY(EditDefaultsOnly, Category = "First Person", meta = (ClampMin = "1"))
	float NearClipCm = 3.f;

	/** Casts the shadow while the head is hidden: a hidden bone is missing in the shadow too. */
	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> ShadowBody;

	ARFirstPerson::FSteadyHead SteadyHead;
	ARFirstPerson::FRoomToWall RoomToWall;
	ARFirstPerson::FTilt Tilt;
	ARFirstPerson::FNod Nod;
	/** Where the eyes are (world) and how far they moved in the last frame. */
	FVector LastEyes = FVector::ZeroVector;
	FVector EyesStep = FVector::ZeroVector;
	float Blend = 0.f;
	bool bHeadHidden = false;
	bool bBodyHidden = false;
};
