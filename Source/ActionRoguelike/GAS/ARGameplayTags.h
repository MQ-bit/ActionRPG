// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "NativeGameplayTags.h"

/** Central definition of native Gameplay Tags. Do not use tag string literals elsewhere. */
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Ability_Attack);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Ability_Parkour);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Ability_LedgeHang);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Ability_NarrowPath);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Ability_Throw);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Ability_StunGun);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_State_Attacking);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_State_Parkouring);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_State_Hanging);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_State_NarrowPath);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_State_Throwing);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_State_GunAiming);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_State_Dead);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_State_Stunned);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_State_KnockedOut);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_State_LockedOn);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_InputTag_Attack);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Event_Attack_Hit);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Data_Damage);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Data_Energy);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Data_Cooldown);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Cooldown_StunGun);
/** Stances of AGASPCharacter beyond the plugin's Standing and Crouching; the player's database chooser has rows for them. */
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Stance_Sliding);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Stance_SlidingToCrouch);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Stance_SlidingToStand);
UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Stance_PistolAiming);
