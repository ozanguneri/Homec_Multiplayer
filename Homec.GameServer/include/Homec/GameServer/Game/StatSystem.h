#pragma once
#include "Homec/GameServer/Game/PlayerState.h"
#include "Combat/DamageBalance.h"

#include <algorithm>

namespace Homec::GameServer::Game
{
    namespace StatConstants
    {
        constexpr int32_t HP_MP_PER_POINT       = 36;
        constexpr int32_t STAT_POINTS_PER_LEVEL = 2;  // 1 HP/MP + 1 STR/DEX/INT
    }

    inline Homec::Combat::CharacterClass ToBalanceClass(ClassType classType)
    {
        switch (classType)
        {
        case ClassType::Warrior: return Homec::Combat::CharacterClass::Warrior;
        case ClassType::Hunter:  return Homec::Combat::CharacterClass::Hunter;
        case ClassType::Priest:  return Homec::Combat::CharacterClass::Priest;
        case ClassType::Mage:    return Homec::Combat::CharacterClass::Mage;
        default:                 return Homec::Combat::CharacterClass::Warrior;
        }
    }

    inline int32_t GetMainStat(const PlayerState& state)
    {
        switch (state.Class)
        {
        case ClassType::Warrior: return state.Stats.STR;
        case ClassType::Hunter:  return state.Stats.DEX;
        case ClassType::Priest:
        case ClassType::Mage:    return state.Stats.INT;
        default:                 return 0;
        }
    }

    inline int32_t GetTotalWeaponAttack(const PlayerState& state)
    {
        int32_t weaponAttack = 0;
        for (const auto& item : state.Equipment)
        {
            if (item.WeaponDamage > 0)
                weaponAttack += item.WeaponDamage;
        }
        return weaponAttack;
    }

    // Recalculate all derived combat stats from base values.
    // Call whenever stats, equipment, or passives change.
    inline void RecalculateCombatStats(PlayerState& state)
    {
        auto base = GetClassBaseStats(state.Class);
        const auto balanceClass = ToBalanceClass(state.Class);
        const int32_t mainStat = GetMainStat(state);

        int32_t totalHP = Homec::Combat::CalculateMaxHP(
            balanceClass,
            mainStat,
            state.Stats.HPPoints,
            state.Level);

        // MP = base + (mp_points * 36)
        int32_t totalMP = base.BaseMP + (state.Stats.MPPoints * StatConstants::HP_MP_PER_POINT);

        int32_t totalAttack = Homec::Combat::CalculateAttackPower(
            balanceClass,
            GetTotalWeaponAttack(state),
            mainStat,
            state.Level);

        int32_t totalDefense = 0;
        for (auto& item : state.Equipment)
        {
            totalDefense += item.Defense;
        }

        // Apply passive bonuses
        float passiveAttackMult  = 1.0f;
        float passiveDefenseMult = 1.0f;
        float evasionChance      = 0.0f;

        for (auto& passive : state.Passives)
        {
            passiveAttackMult  += passive.AttackPercent;
            passiveDefenseMult += passive.DefensePercent;
            evasionChance      += passive.EvasionPercent;
        }

        totalAttack  = static_cast<int32_t>(totalAttack * passiveAttackMult);
        totalDefense = static_cast<int32_t>(totalDefense * passiveDefenseMult);

        // Apply buff bonuses
        for (auto& buff : state.Buffs)
        {
            totalAttack  += static_cast<int32_t>(buff.AttackBonus);
            totalDefense += static_cast<int32_t>(buff.DefenseBonus);
        }

        totalDefense = Homec::Combat::ClampDefense(totalDefense);
        totalHP = (std::max)(1, totalHP);
        totalMP = (std::max)(0, totalMP);
        totalAttack = (std::max)(0, totalAttack);

        // Clamp evasion to [0, 0.5] (soft evasion — never fully miss)
        if (evasionChance > 0.5f) evasionChance = 0.5f;
        if (evasionChance < 0.0f) evasionChance = 0.0f;

        state.Combat.TotalHP      = totalHP;
        state.Combat.TotalMP      = totalMP;
        state.Combat.TotalAttack  = totalAttack;
        state.Combat.TotalDefense = totalDefense;
        state.Combat.EvasionChance = evasionChance;
        state.Combat.Dirty        = false;
    }
}
