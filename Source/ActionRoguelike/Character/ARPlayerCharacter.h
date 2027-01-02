// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Character/ARCharacterBase.h"
#include "Core/ARLedgeHang.h"
#include "ARPlayerCharacter.generated.h"

class UCameraComponent;
class USpringArmComponent;
class UInputAction;
class UInputMappingContext;
class UAnimInstance;
class UAnimMontage;
class UAnimSequenceBase;
class UStaticMeshComponent;
class UARFirstPersonViewComponent;
class UARGaspTraversalComponent;
class UARParkourIKComponent;
class UARLockOnComponent;
class UARCrosshairWidget;
enum class EARReticle : uint8;
class UAREnergyBarWidget;
class UARHealthBarWidget;
class UARThrowComponent;
class AARNarrowPath;
class UARGA_BarSwing;
class UARGA_HoldWall;
class UARGA_LedgeHang;
class UARGA_NarrowPath;
class UARGA_StunGun;
class UARGA_Throw;
enum class EARSlidePhase : uint8;
struct FInputActionValue;
struct FGameplayTag;

/** The player, seen from behind or from its own eyes: camera boom, Enhanced Input move/look. Assets are assigned in a data-only Blueprint. */
UCLASS()
class ACTIONROGUELIKE_API AARPlayerCharacter : public AARCharacterBase
{
	GENERATED_BODY()

public:
	AARPlayerCharacter();

	/**
	 * Remembers a movement input (the key or stick state) with its time; Move calls it even when the input is not applied. A real input
	 * also cuts a crouch transition or idle break. Also an exec command for tests.
	 */
	UFUNCTION(Exec)
	void ARMoveInput(float X, float Y);

	/** Console command `ARMove`: same path as the move input (X right, Y forward), for testing without a keyboard. */
	UFUNCTION(Exec)
	void ARMove(float X, float Y);

	/** A movement input was given in the last 0.15 s: the player wants to go somewhere (also while the input is ignored for a parkour move). */
	bool IsMoveInputHeld() const;

	/** Jump was pressed during a parkour move and waits for its end. */
	bool IsParkourJumpBuffered() const { return bJumpPressedDuringParkour; }

	/** Walk (WalkSpeed) while true, jog (JogSpeed) otherwise. */
	void SetWalking(bool bWalk);

	/** Switches between walk and jog; a sprint press also ends the walk. Bound to WalkAction; also an exec command for tests. */
	UFUNCTION(Exec)
	void ARToggleWalk();

	bool IsWalking() const { return bWalking; }

	/** Sprint (SprintSpeed) while held and allowed; a press while crouched stands up. Held with SprintAction; also an exec command for tests. */
	UFUNCTION(Exec)
	void ARSprint(bool bSprint);

	/** Sprint is held and allowed: not locked on (strafing), attacking, aiming (a throw or the gun) or crouched. */
	bool IsSprinting() const;

	/** Crouches, or stands up if crouched (and there is room); from a sprint it slides, then stands up (a low ceiling keeps the crouch). Bound to CrouchAction; also an exec command for tests. */
	UFUNCTION(Exec)
	void ARCrouch();

	/**
	 * Sliding: move input is ignored and jump, attack and crouch presses are dropped; a sprint press is only remembered. With GASP
	 * locomotion the body glides on the speed it had, in a slide stance that motion matching animates, and this is true until it
	 * starts to get up; without GASP locomotion the slide clip moves the body by root motion.
	 */
	bool IsSliding() const;

	/** The camera is over the shoulder with the reticle on: aiming a throw, holding a prop or aiming the gun. */
	bool UsesAimView() const;

	/** In the roll of a hard landing, until it blends out. */
	bool IsRolling() const;

	/** Switches between the third-person and the first-person view. Bound to ViewAction; also an exec command for tests. */
	UFUNCTION(Exec)
	void ARToggleView();

	virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;

	/** Console command `ARJump`: same path as the jump input, for testing without a keyboard. */
	UFUNCTION(Exec)
	void ARJump();

	/** Launches the held prop (or else the nearest one in reach) at a world point through the throw ability, the path releasing the aim takes. Also an exec command for tests. */
	UFUNCTION(Exec)
	void ARThrowAt(float X, float Y, float Z);

	/** Console command `ARCancelAim`: same path as canceling the aim input (the held prop falls), for testing without a mouse. */
	UFUNCTION(Exec)
	void ARCancelAim() { OnAimCanceled(); }

	/** Console command `ARThrowStyle N`: equips the throw ability's style N (0 = first) from the next throw on. */
	UFUNCTION(Exec)
	void ARThrowStyle(int32 Index);

	/** Console command `ARFire 1` / `ARFire 0`: same path as pressing / releasing the fire input, for testing without a mouse. */
	UFUNCTION(Exec)
	void ARFire(bool bPress);

	bool IsAimingGun() const;

	/** The whole body stands or walks with the pistol aimed (bPistolStance). */
	bool IsInPistolStance() const;

	const UStaticMeshComponent* GetPistolMesh() const { return PistolMeshComponent; }

	/** Kicks the arms on top of the pistol stance; does nothing outside it. */
	void PlayPistolRecoil();

	/** What the reticle shows now; for the stun gun, what a shot would do. */
	EARReticle GetReticle() const;

	/** Where the stun gun's bolt starts: the front end of the shown pistol, or the right hand while it is hidden. */
	FVector GetMuzzleLocation() const;

	/** Tells hostile listeners (enemy hearing) about a noise of RadiusCm at the feet. 0 or less does nothing. `ar.Noise.Debug 1` draws it. */
	void ReportNoise(float RadiusCm);

	/**
	 * Call when a vault over Wall starts: the camera passes through the wall until it no longer stands between the camera and the body, and
	 * rises if the wall is VaultCameraRaiseWallCm or more above the landing floor (parkour ADR-41).
	 */
	void BeginVaultCamera(UPrimitiveComponent& Wall, const FVector& Ledge, double LandingFloorZ);

	/** Noise at the end of a finished vault or mantle (called by UARGA_Parkour). */
	void ReportParkourNoise(bool bMantle);

	/** Called by a narrow path when the player comes near one of its ends or leaves it. */
	void SetNarrowPathInReach(AARNarrowPath& Path, bool bInReach);

	/** Footstep radius for the current ground speed (0 when standing or in the air). */
	float GetFootstepNoiseRadius() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnDeath() override;
	virtual void OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode = 0) override;
	virtual void Landed(const FHitResult& Hit) override;
	virtual void OnJumped_Implementation() override;
	/** For a moment after the body ran off an edge. */
	virtual bool CanJumpWhileFalling() const override;
	virtual void OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual void OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;

	/** Plays the sit-down (bEnter) or stand-up clip when the character stands still and nothing else animates the body. */
	void PlayCrouchTransition(bool bEnter);

	/** Stops a crouch transition or idle break (blending out), e.g. when the player moves. */
	void StopCrouchAnimations();

	/** Plays an idle break after a random CrouchIdleBreakMinSeconds..MaxSeconds of crouched stillness. */
	void CrouchIdleTick();
	FTimerHandle CrouchIdleTimer;
	double CrouchStillSince = 0.0;
	float NextIdleBreakDelay = 0.f;
	int32 LastIdleBreak = INDEX_NONE;

	/** True while a jump or attack stands the character up: their own clips follow at once, so no stand-up clip. */
	bool bSuppressCrouchTransition = false;

	/** Attacking, vaulting, aiming, holding or throwing a prop, or landing hard: those animate the body themselves. */
	bool IsBodyBusy() const;

	/** Rolls on from a hard landing when the body is steered on and has the room. A roll counts as a parkour move (State.Parkouring) until it blends out. */
	bool TryLandingRoll();

	/**
	 * Crouching moves the capsule (and the camera boom on it) by the height change in one frame. The boom takes the opposite
	 * offset and eases it back to zero. It moves the boom's relative location: the parkour ability saves and restores TargetOffset.
	 */
	void OffsetCameraForCrouch(float CapsuleDeltaZ);

	virtual void Tick(float DeltaSeconds) override;
	virtual float GetTraversalClipSpeed(float ObstacleHeight, float ObstacleDepth) const override;
	virtual float GetTraversalClipHeight(float ObstacleHeight, float ObstacleDepth) const override;

	/**
	 * Hides the player's or an enemy's mesh while the camera is inside or right next to it: the boom pulls the camera to the
	 * player's back against a wall, and enemies do not block the camera, so it can pass through them.
	 */
	void UpdateCameraHiddenBodies();
	bool bSelfHiddenForCamera = false;
	TArray<TWeakObjectPtr<ACharacter>> CameraHiddenBodies;
	void UpdateCrouchCamera();
	void UpdateBoomHeight();
	float CrouchCameraOffsetZ = 0.f;
	float CrouchCameraSpeed = 0.f;
	float CameraBoomBaseZ = 0.f;
	FTimerHandle CrouchCameraTimer;

	void UpdateVaultCamera(float DeltaSeconds);
	TWeakObjectPtr<UPrimitiveComponent> VaultedWall;
	FVector VaultedLedge = FVector::ZeroVector;
	bool bRaiseVaultCamera = false;
	float VaultCameraRaise = 0.f;

	/** Moves the camera between the follow view and the over-the-shoulder aim view. */
	void UpdateAimCamera(float DeltaSeconds);

	/** Hanging puts the capsule partly into the wall: the camera's pivot moves back, or its collision test would start inside the wall. The view turns with the body around corners. A narrow path tells where to look itself. */
	void UpdateHangCamera(float DeltaSeconds);
	float LastFollowedYaw = 0.f;
	bool bFollowedNarrowPath = false;
	/** How far (degrees) the view still has to turn to follow. */
	float HangViewYawLeft = 0.f;

	/** While hanging, a press of up climbs and one of down lets go, or both take the next hold. A key still held from before the hang does nothing until it is released: a run at the wall would climb at once. */
	void UpdateHangKeys(float DeltaSeconds);
	bool bHangUpDownReady = false;
	/** Down was pressed with a wall behind: the time (s) a jump still has to leap there instead. */
	float HangDownWaitLeft = 0.f;

	float FollowArmLength = 0.f;
	FVector FollowSocketOffset = FVector::ZeroVector;
	FVector FollowTargetOffset = FVector::ZeroVector;
	float FollowCameraLagSpeed = 0.f;

	/** The body faces the camera while locked on, aiming or in first person, and the move direction otherwise. */
	void UpdateFacing();

	/** Reports a footstep every FootstepIntervalSeconds while moving on the ground. */
	void FootstepTick();
	FTimerHandle FootstepTimer;

	/** Height where the current fall started (cm), for the landing noise. shortcut: a jump counts from take-off, not from its apex; track the highest point if jumps should be louder. */
	float FallStartZ = 0.f;
	/** When the body last left the floor from a walk or run (s). */
	double LeftFloorTime = TNumericLimits<double>::Lowest();
	bool bFellFromHang = false;
	/** When jump was last pressed in the air with nothing to catch yet (s). */
	double AirPressTime = TNumericLimits<double>::Lowest();
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);

	/** Forwards the attack input to the ASC by tag; the ability itself lives in UARGA_BasicAttack. */
	void OnAttackInput();

	/** Press: parkour if an obstacle is in reach, else a jump. Release stops the jump. Ignored while attacking or sliding; during a parkour move it is buffered. */
	void OnJumpInput();

	void OnLockOnInput();

	/** Aim press pulls the nearest prop to the hand and shows the arc; the release launches it at the point under the camera. */
	void OnAimStarted();
	void OnAimReleased();
	/** ARThrowAt's path; bFollowsReticle: the throw goes where the reticle points when the prop leaves (an aimed release). */
	void ThrowAt(const FVector& Target, bool bFollowsReticle);
	void OnAimCanceled();

	/** Fire press draws the gun if it is away and aims it, the release shoots. Ignored while the body is busy. */
	void OnFirePressed();
	void OnFireReleased();
	/** Stops aiming the gun without a shot. */
	void CancelGunAim();

	/** This character's instance of a granted ability, or null. */
	template <typename T>
	T* FindAbility() const;

	/** Tries a parkour move: with GASP locomotion the traversal component, then a hang from a ledge too high for it; the parkour ability otherwise. */
	bool TryParkour();
	/** Starts the GASP move for what is in front, if there is one. */
	bool TryTraversal();
	bool TryLedgeHang();
	bool TryHoldWall();
	/** Whether a press now would reach a hold wall after a few more steps. The other moves start farther from a wall, so they wait for it. */
	bool RunsToHoldWall() const;
	/** Catches a bar that the body flies to. */
	bool TryBarSwing();
	/** Where a jump from the ledge goes: where the held move key points, down for back, or where the view looks without one. */
	ARLedgeHang::EWay GetHangWay(const UARGA_LedgeHang& LedgeHang) const;
	/** Stands up at once, without the stand-up clip, so that a probe right after sees the standing capsule. False under a low ceiling: the body stands up once there is room. */
	bool StandUpNow();
	/** At the edge of a high wall with the move key over it: climbs down and hangs from it, or first brakes for it. */
	bool TryDropToHang();
	/** Set while the body brakes to climb down (UARGA_LedgeHang::DropIn). */
	TOptional<double> DropStop;
	/** Walking or jogging into the end of a narrow path with Push (world) along it starts the way across. */
	bool TryNarrowPath(const FVector& Push);
	TArray<TWeakObjectPtr<AARNarrowPath>> NarrowPathsInReach;
	/**
	 * One press is enough from farther away too: the jump it starts grabs a high ledge that comes within reach, and vaults or climbs what it is steered into.
	 * A fall without a jump catches what it is steered into, and any fall what a press just before asked for.
	 */
	void CatchInAir();
	bool TryCatchInJump(bool bSteersIntoIt);
	/** Only where the body would land hard: stepping off a box must not climb the wall behind it. */
	bool CatchesInFall() const;

	/** At the take-off: see ARMovement::JumpLift. */
	void LiftJumpOverEdge();

	FVector2D LastMoveInput = FVector2D::ZeroVector;
	double LastMoveInputTime = -1000.0;

	bool bWalking = false;
	bool bSprintHeld = false;
	double SlideGetUpEndTime = 0.0;
	float SlideGetUpStartSpeed = 0.f;

	void BeginSlideStance();
	void BeginSlideGetUp();
	void UpdateSlideGetUpCap();
	void EndSlideStance();
	void UpdateSlideStance();

	/** One stance for the glide and one per way of getting up, so motion matching searches only the clips of that phase. */
	void RefreshSlideStance();

	/** Sets the movement component's ground speed from the walk and sprint inputs (ARMovement::GroundSpeed). */
	void UpdateGroundSpeed();

	/** True when the movement component runs the GASP gait and rotation rules (set per Blueprint). */
	bool UsesGaspLocomotion() const;
	void OnSprintStarted() { ARSprint(true); }
	void OnSprintCompleted() { ARSprint(false); }

	/** A running character pressed jump with a wall ahead that is still too far for the parkour clip. */
	bool ShouldBufferParkour() const;
	/** GASP could start now, but the held key first brings the body to where the clip takes off (ARMoveNeeds::TakeoffRunUp). */
	bool WaitsForTakeoff() const;
	/** The same on the GASP pawn: the character runs at something it can vault, climb or grab a few steps from here. */
	bool ShouldRunUp() const;
	/** How long ago (s) the press that waits was made; 0 when none does. */
	double GetPressWaited() const;
	/** How far (cm) the body still gets while a press waits. */
	double RunUpLeft() const;
	/** How far (cm) the same press still walks up to a wall. */
	double WalkUpLeft() const;
	/** The same for a ledge to hang from: on to where two steps up the wall reach it, or to where a jump gets there before it falls (ADR-82). */
	bool ShouldRunUpToHang(const UARGA_LedgeHang& LedgeHang, double Distance, double Height) const;
	/** The move keys held now, in the world; zero without any. */
	FVector GetHeldPush() const;

	/** Retries the parkour ability every frame while the buffered press is valid. */
	void StartParkourBuffer();
	void ParkourBufferTick();
	void ClearParkourBuffer();

	/** From the take-off of a jump until it lands or anything else takes over. */
	bool bInJump = false;
	bool bRunningJump = false;
	double JumpFloorZ = 0.0;

	FTimerHandle ParkourBufferTimer;
	double ParkourBufferEnd = 0.0;
	bool bJumpPressedDuringParkour = false;
	double ParkourJumpPressTime = 0.0;
	/** The press came with the body already on top of the obstacle of the running GASP traversal. */
	bool bJumpPressedOnTop = false;
	/** A jump pressed on top, or this close (s) to the point where a GASP traversal can be left, becomes a plain jump when no next obstacle is in reach. */
	static constexpr float JumpAfterParkourSeconds = 0.3f;

	/** Console command `ARCancelAbilities`: cancels every running ability, for testing cancel paths (parkour) without a death. */
	UFUNCTION(Exec)
	void ARCancelAbilities();


	/** Console command `ARLock`: same path as the lock-on input, for testing without a mouse. */
	UFUNCTION(Exec)
	void ARLock();

	/** Console command `ARAttack`: same path as the attack input, for testing without a mouse. */
	UFUNCTION(Exec)
	void ARAttack();

	/** Enters and leaves the pistol stance; see bPistolStance. */
	void UpdatePistolStance();

	/** Console command `ARPistol`: stops aiming the stun gun without shooting. */
	UFUNCTION(Exec)
	void ARPistol();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UARFirstPersonViewComponent> FirstPersonView;

	/**
	 * Bones hidden on the mesh when the game starts (the bone and everything below it). For a mesh with parts built in that the game does
	 * not want, e.g. a Paragon backpack cannon ("canon_base"). Set in the character's data-only Blueprint.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Mesh")
	TArray<FName> HiddenBones;

	/** Bones hidden only while State.Parkouring or State.Attacking is on (e.g. the rifle in the hand: those clips use the hands for something else). */
	UPROPERTY(EditDefaultsOnly, Category = "Mesh")
	TArray<FName> ActionHiddenBones;

	/** Material slots of the mesh hidden on every LOD, for parts cut into their own slot but not their own bones (the Survival character's backpack). */
	UPROPERTY(EditDefaultsOnly, Category = "Mesh")
	TArray<FName> HiddenMaterialSlots = { TEXT("Backpack1") };

	void OnActionTagChanged(const FGameplayTag Tag, int32 Count);

	/** Post-process anim blueprint with the hand IK (ABP_ParkourIK). Applied to this mesh only, the shared mannequin mesh asset stays untouched. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour")
	TSubclassOf<UAnimInstance> ParkourIKAnimClass;

	/** Holds the lock-on target; rules in Core/ARLockOn.h. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "LockOn")
	TObjectPtr<UARLockOnComponent> LockOn;

	/** Pulls a nearby prop to the hand; aiming and the arc preview. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Throw")
	TObjectPtr<UARThrowComponent> ThrowComponent;

	/** Granted at begin play next to the startup abilities; a Blueprint subclass carries the throw montage. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	TSubclassOf<UARGA_Throw> ThrowAbilityClass;

	/** Granted at begin play next to the startup abilities. */
	UPROPERTY(EditDefaultsOnly, Category = "Stun Gun")
	TSubclassOf<UARGA_StunGun> StunGunAbilityClass;

	/** Granted at begin play next to the startup abilities. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour")
	TSubclassOf<UARGA_LedgeHang> LedgeHangAbilityClass;

	/** Granted at begin play next to the startup abilities. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour")
	TSubclassOf<UARGA_NarrowPath> NarrowPathAbilityClass;

	/** Climbing on holds, on trial (ADR-99): a player without one does not see them. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour")
	TSubclassOf<UARGA_HoldWall> HoldWallAbilityClass;

	/** Swinging from bars, on trial (ADR-108): a player without one does not see them. */
	UPROPERTY(EditDefaultsOnly, Category = "Parkour")
	TSubclassOf<UARGA_BarSwing> BarSwingAbilityClass;

	/** Hand targets for the mantle hand IK, read by the post-process anim instance. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Parkour")
	TObjectPtr<UARParkourIKComponent> ParkourIK;

	/** Adapts the plugin's traversal to player gameplay and animation (ADR-16, ADR-22–24). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Parkour")
	TObjectPtr<UARGaspTraversalComponent> GaspTraversal;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> AttackAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> LockOnAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> CrouchAction;

	/** Held to aim a throw, released to throw. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> AimAction;

	/** Held to aim the stun gun, released to shoot. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> FireAction;

	/** Switches between walk and jog. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> WalkAction;

	/** Held to sprint. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> SprintAction;

	/** Stops aiming the stun gun without shooting (same as `ARPistol`). */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> EquipPistolAction;

	/** Switches between the third-person and the first-person view. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> ViewAction;

	/** Speed while walking (cm/s): the walk row of the movement blend space is made for 300. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0"))
	float WalkSpeed = 300.f;

	/** Default speed (cm/s). Equal to the enemies' hunting speed, so only a (loud) sprint outruns them. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0"))
	float JogSpeed = 450.f;

	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0"))
	float SprintSpeed = 650.f;

	/** How long (s) a jump press made too far from a vaultable wall is kept: the character runs up to it, then the parkour starts.
	 *  A press made during a move is kept until the move ends, then this long, so obstacles in a row chain. */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0"))
	float ParkourBufferSeconds = 0.6f;

	/** Footstep noise radius (cm) at walk speed and below. */
	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0"))
	float WalkNoiseRadius = 400.f;

	/** Footstep noise radius (cm) at jog speed; between walk and jog it is interpolated by speed. */
	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0"))
	float JogNoiseRadius = 1200.f;

	/** Footstep noise radius (cm) at sprint speed; between jog and sprint it is interpolated by speed. */
	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0"))
	float SprintNoiseRadius = 1800.f;

	/** Time between footstep noises while moving (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0.05"))
	float FootstepIntervalSeconds = 0.35f;

	/** Falls shorter than this (cm) land silently; from here the landing noise grows from LandingMinNoiseRadius to LandingMaxNoiseRadius at LandingMaxNoiseHeight. */
	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0"))
	float LandingMinNoiseHeight = 150.f;

	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0"))
	float LandingMaxNoiseHeight = 600.f;

	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0"))
	float LandingMinNoiseRadius = 600.f;

	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0"))
	float LandingMaxNoiseRadius = 1500.f;

	/** Played on landing from at least HardLandingMinHeight (cm); movement input is ignored while it plays. Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement")
	TObjectPtr<UAnimMontage> HardLandingMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0"))
	float HardLandingMinHeight = 200.f;

	/** Root-motion rolls that replace HardLandingMontage while the move key is held: landing with the left foot in front, then the mirrored twin. Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement")
	TObjectPtr<UAnimMontage> LandingRollMontages[2];

	/** Without GASP locomotion: root-motion clip (run-in, slide, stop in a crouch) played when the crouch key is pressed in a sprint. Optional: without it the press only crouches. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Slide")
	TObjectPtr<UAnimMontage> SlideMontage;

	/** Ground speed (cm/s) from which a sprint slides; between the jog and the sprint speed. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Slide", meta = (ClampMin = "0"))
	float SlideMinSpeed = 500.f;

	/** With GASP locomotion: how fast the glide loses speed (cm/s2). */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Slide", meta = (ClampMin = "1"))
	float SlideDeceleration = 350.f;

	/** With GASP locomotion: below this ground speed (cm/s) the glide is over and the body gets up; input counts again. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Slide", meta = (ClampMin = "0"))
	float SlideGetUpSpeed = 330.f;

	/** With GASP locomotion: how long (s) the slide stance stays while the body gets up, so the get-up clips are not cut. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Slide", meta = (ClampMin = "0"))
	float SlideGetUpSeconds = 0.9f;

	/** With GASP locomotion: braking (cm/s2) while getting up without a move input; the stop clips stop this fast. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Slide", meta = (ClampMin = "1"))
	float SlideStopDeceleration = 1000.f;

	/** With GASP locomotion, getting up into a run: the speed stays at the glide's last speed this long (s) so the stand-up clip is not rushed. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Slide", meta = (ClampMin = "0"))
	float SlideGetUpHoldSeconds = 0.4f;

	/** With GASP locomotion: after the hold, how fast (cm/s2) the run-out may speed up. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Slide", meta = (ClampMin = "1"))
	float SlideGetUpAcceleration = 900.f;

	/** Sit-down and stand-up clips, played when crouching or standing up in place. A movement input cuts them. Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Crouch")
	TObjectPtr<UAnimMontage> CrouchEnterMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Movement|Crouch")
	TObjectPtr<UAnimMontage> CrouchExitMontage;

	/** Played now and then while crouched and still, never the same one twice in a row. Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Crouch")
	TArray<TObjectPtr<UAnimMontage>> CrouchIdleBreakMontages;

	UPROPERTY(EditDefaultsOnly, Category = "Movement|Crouch", meta = (ClampMin = "0"))
	float CrouchIdleBreakMinSeconds = 8.f;

	UPROPERTY(EditDefaultsOnly, Category = "Movement|Crouch", meta = (ClampMin = "0"))
	float CrouchIdleBreakMaxSeconds = 15.f;

	/** Blend out (s) when a movement input or another action cuts a crouch clip. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Crouch", meta = (ClampMin = "0"))
	float CrouchAnimCutBlendSeconds = 0.2f;

	/**
	 * Aiming the stun gun on foot puts the whole body in the pistol stance (GASP.Stance.PistolAiming) and shows the pistol. The anim
	 * blueprint's locomotion table needs rows for that stance, or the body freezes. Crouched and airborne aiming keep the normal motion.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Animation|Pistol")
	bool bPistolStance = false;

	/** Top speed (cm/s) in the pistol stance; the walk clips are shot at about 300. */
	UPROPERTY(EditDefaultsOnly, Category = "Animation|Pistol", meta = (ClampMin = "1"))
	float PistolStanceSpeed = 300.f;

	/** Additive recoil for the UpperBody slot. Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Animation|Pistol")
	TObjectPtr<UAnimSequenceBase> PistolRecoilAnim;

	/** The pistol on the weapon_r bone, shown only in the pistol stance: in any other pose the open hand does not grip it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Animation|Pistol")
	TObjectPtr<UStaticMeshComponent> PistolMeshComponent;

	/** Camera distance (cm) while aiming, kept through a throw until the prop leaves the hand. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Aim", meta = (ClampMin = "0"))
	float AimArmLength = 200.f;

	/**
	 * Camera offset (cm) while aiming: Y moves it right of the shoulder, Z up to head height, so the body stands left of the
	 * reticle and does not cover it.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Aim")
	FVector AimSocketOffset = FVector(0.f, 90.f, 55.f);

	/** How fast the camera moves between the follow view and the aim view; 0 switches at once. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Aim", meta = (ClampMin = "0"))
	float AimCameraInterpSpeed = 10.f;

	/** Camera lag speed while aiming: high enough that the view does not trail the body. The boom's own value holds otherwise. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Aim", meta = (ClampMin = "0"))
	float AimCameraLagSpeed = 100.f;

	/** How far (cm) the camera's pivot moves away from the wall while hanging from a ledge. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0"))
	float HangCameraBackCm = 40.f;

	/** With a wall behind, down waits this long (s) for a jump: down and jump are hardly ever pressed in the same frame. */
	UPROPERTY(EditDefaultsOnly, Category = "Ledge Hang", meta = (ClampMin = "0"))
	float HangDownJumpSeconds = 0.15f;

	/** Fastest turn (deg/s) of the view with a hanging body: climbing down, the body turns around in half a second. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "1"))
	float HangViewTurnSpeed = 240.f;

	/** From this height (cm) above the landing floor on, a vaulted wall hides most of the body from a camera behind it. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Vault", meta = (ClampMin = "0"))
	float VaultCameraRaiseWallCm = 100.f;

	/** How far (cm) the camera rises to look over such a wall. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Vault", meta = (ClampMin = "0"))
	float VaultCameraRaiseCm = 80.f;

	/** How fast the camera rises and comes back down; 0 switches at once. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Vault", meta = (ClampMin = "0"))
	float VaultCameraInterpSpeed = 5.f;

	/** Time (s) the camera takes to follow the capsule's height change when crouching or standing up. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Crouch", meta = (ClampMin = "0"))
	float CrouchCameraBlendSeconds = 0.35f;

	/** Noise radius (cm) when a vault ends. */
	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0"))
	float VaultNoiseRadius = 400.f;

	/** Noise radius (cm) when a mantle ends. */
	UPROPERTY(EditDefaultsOnly, Category = "Noise", meta = (ClampMin = "0"))
	float MantleNoiseRadius = 600.f;

	/** Player HUD health bar, shown for the local player. Optional. Set in the character's data-only Blueprint. */
	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UARHealthBarWidget> HealthBarWidgetClass;

	UPROPERTY(Transient)
	TObjectPtr<UARCrosshairWidget> Crosshair;

	UPROPERTY(Transient)
	TObjectPtr<UAREnergyBarWidget> EnergyBar;

private:
	EARSlidePhase GetSlidePhase() const;
};
