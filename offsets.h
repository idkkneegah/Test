#pragma once
#include <cstdint>


// ============ Entity & Player Offsets ============
#define OFF_LOCAL_PLAYER 0x2563948       // [Miscellaneous]->LocalPlayer
#define OFF_ENTITY_LIST 0x612C668       // [Miscellaneous]->cl_entitylist
#define OFF_NAME_LIST 0x8B26D00         // [Miscellaneous]->NameList
#define OFF_VIEWRENDER 0x3C739A0        // [Miscellaneous]->ViewRender
#define OFF_VIEWMATRIX 0x11A350          // [Miscellaneous]->ViewMatrix
#define OFF_LEVEL 0x1D0BD34             // [Miscellaneous]->LevelName
#define OFF_GLOBAL_VARS 0x1f6f6e0  // GlobalVars
#define OFF_NAME 0x0479           // [RecvTable.DT_InfoTarget]->m_iName

// ============ Health & Survival Offsets ============
#define OFF_HEALTH 0x0324         // [RecvTable.DT_Player]->m_iHealth
#define OFF_MAXHEALTH 0x0468      // [RecvTable.DT_Player]->m_iMaxHealth
#define OFF_SHIELD 0x01A0         // [RecvTable.DT_TitanSoul]->m_shieldHealth
#define OFF_MAXSHIELD 0x01A4      // [RecvTable.DT_TitanSoul]->m_shieldHealthMax
#define OFF_ARMORTYPE 0x4854      // [RecvTable.DT_Player]->m_armorType
#define OFF_LOCAL_ORIGIN 0x017C   // [DataMap.C_BaseEntity]->m_vecAbsOrigin
#define OFF_TEAM_NUMBER 0x0334    // [RecvTable.DT_BaseEntity]->m_iTeamNum
#define OFF_LIFE_STATE 0x0690     // [RecvTable.DT_Player]->m_lifeState
#define OFF_BLEEDOUT_STATE 0x27C0 // [RecvTable.DT_Player]->m_bleedoutState
#define OFF_LAST_VISIBLE_TIME 0x1A64 // lastVisibleTime
#define OFF_SIGNIFIER_NAME 0x0470 // [RecvTable.DT_BaseEntity]->m_iSignifierName

// ============ Bones Offsets ============
#define OFF_BONES (0x0DB8 + 0x48) // [RecvTable.DT_BaseAnimating]->m_nForceBone + 0x48

// ============ Weapon Offsets ============
#define OFF_WEAPON_HANDLE 0x19D4 // [RecvTable.DT_BaseCombatCharacter]->m_latestNonOffhandWeapons
#define OFF_PROJECTILESPEED 0x0D88 // WeaponSettings.projectile_launch_speed 
#define OFF_PROJECTILESCALE (OFF_PROJECTILESPEED + 0x0D90) // WeaponSettings.projectile_gravity_scale

// ============ Angles Offsets ============
#define OFF_VIEW_ANGLES 0x1FD0 // ViewAngles
#define OFF_PUNCH_ANGLES  0x2498         


// ============ IN_ATTACK Offsets ============
#define OFF_IN_ATTACK 0x3C74C28    // +attack
#define OFF_INATTACK OFF_IN_ATTACK // Alias

#define OFF_TIME_BASE 0x2168 // [DataMap.C_Player]->m_currentFramePlayer.timeBase

// ============ Glow Offsets ============
#define OFF_GLOW_ENABLE 0x28C // m_highlightServerActiveStates
#define OFF_GLOW_THROUGH_WALL 0x26C // m_highlightVisibilityType
#define OFF_GLOW_FIX 0x278 // Default
#define OFF_GLOW_HIGHLIGHT_ID 0x298 // m_highlightServerActiveStates
#define OFF_GLOW_DISTANCE 0x294 // Highlight_SetFarFadeDist

// ============Observer/Spectator Offsets ============
#define OFF_OBSERVER_LIST 0x612E688 // ObserverList
#define OFF_OBSERVER_ARRAY 0x0964 // observer_index