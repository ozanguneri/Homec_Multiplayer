#pragma once
#include "Homec/GameServer/Game/PlayerState.h"
#include "Homec/GameServer/Game/ClassTypes.h"
#include "Homec/GameServer/Game/StatSystem.h"

#include <cstdint>
#include <random>
#include <algorithm>

namespace Homec::GameServer::Game
{
    // Combat result returned after processing an attack.
    struct CombatResult
    {
        int32_t  FinalDamage      = 0;
        int32_t  TargetRemainingHP = 0;
        bool     Evaded           = false;  // Soft evasion triggered (damage *= 0.6)
        bool     TargetDead       = false;
        uint32_t SkillId          = 0;
    };

    // Server-authoritative combat service.
    // Implements the full combat pipeline:
    //   1. Get attacker/target from RAM
    //   2. Calculate base damage
    //   3. Apply stat scaling
    //   4. Apply class modifier
    //   5. Apply passive bonuses (already in TotalAttack via StatSystem)
    //   6. Apply evasion reduction
    //   7. Apply damage to target HP (RAM)
    //   8. Return result for client notification
    //   9. DO NOT touch DB
    class CombatService
    {
    public:
        CombatService()
            : m_Rng(std::random_device{}())
        {
        }

        // Process a normal attack (skillId=0) or skill attack.
        CombatResult ProcessAttack(PlayerState& attacker, PlayerState& target, uint32_t skillId = 0)
        {
            CombatResult result;
            result.SkillId = skillId;

            // Ensure stats are up to date
            if (attacker.Combat.Dirty) RecalculateCombatStats(attacker);
            if (target.Combat.Dirty)   RecalculateCombatStats(target);

            // Step 2-3: Base damage from stat-scaled attack
            int32_t baseDamage = attacker.Combat.TotalAttack;

            // If using a skill, apply skill multiplier
            if (skillId != 0)
            {
                for (auto& skill : attacker.Skills)
                {
                    if (static_cast<uint32_t>(skill.SkillId) == skillId)
                    {
                        // Check cooldown
                        if (skill.RemainingCD > 0.0f)
                        {
                            result.FinalDamage = 0;
                            result.TargetRemainingHP = target.CurrentHP;
                            return result;  // Skill on cooldown
                        }

                        baseDamage = static_cast<int32_t>(
                            (baseDamage + skill.BaseDamage) * skill.DamagePercent);

                        // Trigger cooldown
                        skill.RemainingCD = skill.Cooldown;
                        break;
                    }
                }
            }

            // Step 4: Apply class modifier
            float classModifier = GetClassModifier(attacker.Class, target.Class);
            baseDamage = static_cast<int32_t>(baseDamage * classModifier);

            // Step 5: Passive bonuses already applied via RecalculateCombatStats

            // Step 6: Defense reduction
            int32_t netDamage = baseDamage - (target.Combat.TotalDefense / 2);
            if (netDamage < 1) netDamage = 1;

            // Step 6b: Evasion check (soft — never fully miss)
            result.Evaded = false;
            if (target.Combat.EvasionChance > 0.0f)
            {
                std::uniform_real_distribution<float> dist(0.0f, 1.0f);
                if (dist(m_Rng) < target.Combat.EvasionChance)
                {
                    // Soft evasion: damage *= 0.6 (not full miss)
                    netDamage = static_cast<int32_t>(netDamage * 0.6f);
                    if (netDamage < 1) netDamage = 1;
                    result.Evaded = true;
                }
            }

            // Step 7: Apply damage to target HP (RAM only)
            target.CurrentHP = (std::max)(0, target.CurrentHP - netDamage);
            target.NeedsSave = true;

            result.FinalDamage      = netDamage;
            result.TargetRemainingHP = target.CurrentHP;
            result.TargetDead       = (target.CurrentHP <= 0);

            return result;
        }

        // Class vs class damage modifiers (per spec).
        //   Hunter -> Warrior: -15% (0.85)
        //   Mage   -> Warrior: +15% (1.15)
        //   Hunter -> Mage:    +15% (1.15)
        //   All    -> Priest:  -10% (0.90)
        static float GetClassModifier(ClassType attacker, ClassType target)
        {
            float modifier = 1.0f;

            // All attackers vs Priest: -10%
            if (target == ClassType::Priest)
                modifier *= 0.90f;

            // Hunter vs Warrior: -15%
            if (attacker == ClassType::Hunter && target == ClassType::Warrior)
                modifier *= 0.85f;

            // Mage vs Warrior: +15%
            if (attacker == ClassType::Mage && target == ClassType::Warrior)
                modifier *= 1.15f;

            // Hunter vs Mage: +15%
            if (attacker == ClassType::Hunter && target == ClassType::Mage)
                modifier *= 1.15f;

            return modifier;
        }

    private:
        std::mt19937 m_Rng;
    };
}
