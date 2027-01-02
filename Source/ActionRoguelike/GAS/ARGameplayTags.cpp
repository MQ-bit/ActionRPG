// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS/ARGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Ability_Attack, "Ability.Attack", "Basic attack ability");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Ability_Parkour, "Ability.Parkour", "Vault or mantle over an obstacle in front");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Ability_LedgeHang, "Ability.LedgeHang", "Jump to a ledge above, hang from it and climb up");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Ability_NarrowPath, "Ability.NarrowPath", "Walk along a narrow ledge, through a narrow gap or over a beam");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Ability_HoldWall, "Ability.HoldWall", "Climb a wall from hold to hold");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Ability_BarSwing, "Ability.BarSwing", "Catch a bar, swing under it and fly on");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Ability_Throw, "Ability.Throw", "Launch the held prop along the aimed arc");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Ability_StunGun, "Ability.StunGun", "Aim and shoot the stun gun");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_Parkouring, "State.Parkouring", "Owner is vaulting or mantling");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_Hanging, "State.Hanging", "Owner grabs, hangs from or climbs a ledge (always together with State.Parkouring)");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_NarrowPath, "State.NarrowPath", "Owner is on a narrow path (always together with State.Parkouring)");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_HoldWall, "State.HoldWall", "Owner climbs a wall of holds (always together with State.Parkouring)");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_BarSwing, "State.BarSwing", "Owner holds on to a bar (always together with State.Parkouring)");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_Throwing, "State.Throwing", "Owner is launching a held prop");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_GunAiming, "State.GunAiming", "Owner aims the stun gun or has just shot it");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_Attacking, "State.Attacking", "Owner is currently attacking");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_Dead, "State.Dead", "Owner is dead; abilities cannot be activated");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_Stunned, "State.Stunned", "Owner is staggered by a hit; abilities cannot be activated");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_KnockedOut, "State.KnockedOut", "Owner lies unconscious (always together with State.Stunned)");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_State_LockedOn, "State.LockedOn", "Owner holds a lock-on target");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_InputTag_Attack, "InputTag.Attack", "Input binding for the attack ability");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Event_Attack_Hit, "Event.Attack.Hit", "Sent by the attack montage at the hit frame");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Data_Damage, "Data.Damage", "SetByCaller damage magnitude (negative = damage)");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Data_Energy, "Data.Energy", "SetByCaller amount added to Energy (negative = spend)");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Data_Cooldown, "Data.Cooldown", "SetByCaller cooldown length in seconds");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Cooldown_StunGun, "Cooldown.StunGun", "The stun gun is recharging");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Stance_Sliding, "GASP.Stance.Sliding", "Gliding on the ground in a slide");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Stance_SlidingToCrouch, "GASP.Stance.SlidingToCrouch", "Getting up from a slide into a crouch");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Stance_SlidingToStand, "GASP.Stance.SlidingToStand", "Getting up from a slide to standing");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_Stance_PistolAiming, "GASP.Stance.PistolAiming", "Standing or walking with a pistol aimed in both hands");
