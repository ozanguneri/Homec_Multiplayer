#pragma once
#include "Homec/GameServer/Game/PlayerState.h"

namespace Homec::GameServer::Game
{
    // Stat system constants matching the design spec.
    // Each level gives 2 stat points: 1 for HP/MP, 1 for STR/DEX/INT.
    // HP/MP: +36 per point allocated.
    // Attack: STR*8 + DEX*6 + INT*4.

    namespace StatConstants
    {
        constexpr int32_t HP_MP_PER_POINT       = 36;
        constexpr int32_t STAT_POINTS_PER_LEVEL = 2;  // 1 HP/MP + 1 STR/DEX/INT
        constexpr int32_t STR_ATTACK_MULT       = 8;
        constexpr int32_t DEX_ATTACK_MULT       = 6;
        constexpr int32_t INT_ATTACK_MULT       = 4;
    }

    // Recalculate all derived combat stats from base values.
    // Call whenever stats, equipment, or passives change.
    inline void RecalculateCombatStats(PlayerState& state)
    {
        auto base = GetClassBaseStats(state.Class);

        // HP = base + (hp_points * 36)
        int32_t totalHP = base.BaseHP + (state.Stats.HPPoints * StatConstants::HP_MP_PER_POINT);
        // MP = base + (mp_points * 36)
        int32_t totalMP = base.BaseMP + (state.Stats.MPPoints * StatConstants::HP_MP_PER_POINT);

        // Stat-based attack
        int32_t statAttack = (state.Stats.STR * StatConstants::STR_ATTACK_MULT)
                            + (state.Stats.DEX * StatConstants::DEX_ATTACK_MULT)
                            + (state.Stats.INT * StatConstants::INT_ATTACK_MULT);

        // Weapon attack: weaponDamage^2 (per spec)
        int32_t weaponAttack = 0;
        int32_t totalDefense = 0;
        for (auto& item : state.Equipment)
        {
            if (item.WeaponDamage > 0)
                weaponAttack += item.WeaponDamage * item.WeaponDamage;
            totalDefense += item.Defense;
        }

        int32_t totalAttack = weaponAttack + statAttack;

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
