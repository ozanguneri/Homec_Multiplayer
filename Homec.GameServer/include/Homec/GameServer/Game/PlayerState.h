#pragma once
#include "Homec/GameServer/Game/ClassTypes.h"

#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <chrono>

namespace Homec::GameServer::Game
{
    // ---- Stat allocation points (from DB: char_stats) ----
    struct StatAllocation
    {
        int32_t StatPoints = 0;   // Unspent points
        int32_t SkillPoints = 0;  // Unspent skill points
        int32_t HPPoints   = 0;   // Points invested into HP
        int32_t MPPoints   = 0;   // Points invested into MP
        int32_t STR        = 0;
        int32_t DEX        = 0;
        int32_t INT        = 0;
    };

    // ---- Equipment slot ----
    struct EquippedItem
    {
        int64_t  ItemId       = 0;
        int32_t  WeaponDamage = 0;
        int32_t  Defense      = 0;
        uint8_t  SlotType     = 0;   // 0=main_hand,1=off_hand,2=head,3=chest,4=legs,5=hands,6=feet,7=ring,8=necklace
        std::string Name;
        std::string VisualModelPath;
    };

    // ---- Passive bonus (from DB: character_passives + passive_skills) ----
    struct PassiveBonus
    {
        int64_t PassiveId       = 0;
        float   AttackPercent   = 0.0f;
        float   DefensePercent  = 0.0f;
        float   EvasionPercent  = 0.0f;
    };

    enum class StatusEffectType : int32_t
    {
        None   = 0,
        Bleed  = 1,
        Poison = 2,
        Burn   = 3
    };

    // ---- Active skill with cooldown tracking ----
    struct ActiveSkill
    {
        int64_t SkillId       = 0;
        std::string Code;
        std::string Name;
        int32_t ClassType     = 0;
        int32_t SkillTreeType = 0;
        int32_t BaseDamage    = 0;
        float   DamagePercent = 0.0f;
        float   Cooldown      = 0.0f;  // Total cooldown duration (seconds)
        float   CastRange     = 1.5f;
        int32_t RequiredLevel = 1;
        int32_t SkillPointsRequired = 0;
        int32_t AllocatedPoints = 0;
        std::string AnimationPath;
        std::string IconPath;
        StatusEffectType EffectType = StatusEffectType::None;
        float   EffectChance = 0.0f;
        int32_t EffectBaseDamage = 0;
        float   EffectDamagePercent = 0.0f;
        float   EffectDuration = 0.0f;
        float   EffectTickInterval = 1.0f;
        int32_t HotbarPage = -1;
        int32_t HotbarSlot = -1;
        float   RemainingCD   = 0.0f;  // Remaining cooldown (decremented each tick)
    };

    // ---- Damage-over-time status effect applied by a skill ----
    struct StatusEffect
    {
        StatusEffectType Type = StatusEffectType::None;
        uint32_t SourcePlayerId = 0;
        int64_t SourceSkillId = 0;
        int32_t TickDamage = 0;
        float RemainingDuration = 0.0f;
        float TickInterval = 1.0f;
        float TickAccumulator = 0.0f;
    };

    // ---- Temporary buff ----
    struct Buff
    {
        uint32_t BuffId       = 0;
        float    Duration     = 0.0f;  // Remaining seconds
        float    AttackBonus  = 0.0f;  // Flat attack bonus
        float    DefenseBonus = 0.0f;  // Flat defense bonus
        float    HealPerSec   = 0.0f;  // HP regen per second
    };

    // ---- Computed combat stats (cached, recalculated on equip/stat change) ----
    struct CombatStats
    {
        int32_t TotalHP      = 0;
        int32_t TotalMP      = 0;
        int32_t TotalAttack  = 0;
        int32_t TotalDefense = 0;
        float   EvasionChance = 0.0f;  // 0.0 - 1.0
        bool    Dirty        = true;   // Needs recalculation
    };

    // ---- Full in-memory player state ----
    // This is the RAM-authoritative state. DB is only for persistence.
    struct PlayerState
    {
        // Identity
        uint32_t  PlayerId     = 0;
        ClassType Class        = ClassType::Warrior;
        uint16_t  Level        = 1;
        uint64_t  Experience   = 0;

        // Current HP/MP (mutable during combat)
        int32_t   CurrentHP    = 0;
        int32_t   CurrentMP    = 0;

        // Stat allocation
        StatAllocation Stats;

        // Equipment
        std::vector<EquippedItem> Equipment;

        // Passives
        std::vector<PassiveBonus> Passives;

        // Skills + cooldowns
        std::vector<ActiveSkill> Skills;

        // Damage-over-time effects currently applied to this player
        std::vector<StatusEffect> StatusEffects;

        // Active buffs
        std::vector<Buff> Buffs;

        // Computed (cached)
        CombatStats Combat;

        // Position
        float PosX = 0.0f;
        float PosY = 0.0f;
        float PosZ = 0.0f;
        std::string MapName = "OakHollow";

        // Dirty flag for periodic save
        bool NeedsSave = false;
    };
}
