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
        bool     EffectApplied    = false;
        int32_t  EffectType       = 0;
        uint32_t SkillId          = 0;
    };

    // Server-authoritative combat service.
    // Implements the server-authoritative MMO balance pipeline:
    //   1. Ensure cached AP/DEF/HP values are current
    //   2. Start from AP calculated by StatSystem
    //   3. Apply optional skill scaling
    //   4. Apply class counter multiplier
    //   5. Apply DEF curve and PvP damage scale
    //   6. Apply soft evasion
    //   7. Apply damage to target HP (RAM only)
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

            // Step 2: AP from stat-scaled attack
            int32_t baseDamage = attacker.Combat.TotalAttack;
            ActiveSkill* usedSkill = nullptr;

            // Step 3: If using a skill, apply skill multiplier
            if (skillId != 0)
            {
                for (auto& skill : attacker.Skills)
                {
                    if (static_cast<uint32_t>(skill.SkillId) == skillId)
                    {
                        if (skill.ClassType != static_cast<int32_t>(attacker.Class))
                        {
                            result.FinalDamage = 0;
                            result.TargetRemainingHP = target.CurrentHP;
                            return result;
                        }

                        int32_t treePoints = 0;
                        for (const auto& candidate : attacker.Skills)
                        {
                            if (candidate.SkillTreeType == skill.SkillTreeType)
                                treePoints = (std::max)(treePoints, candidate.AllocatedPoints);
                        }

                        if (attacker.Level < static_cast<uint16_t>((std::max)(1, skill.RequiredLevel)) ||
                            treePoints < (std::max)(0, skill.SkillPointsRequired))
                        {
                            result.FinalDamage = 0;
                            result.TargetRemainingHP = target.CurrentHP;
                            return result;
                        }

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
                        usedSkill = &skill;
                        break;
                    }
                }

                if (!usedSkill)
                {
                    result.FinalDamage = 0;
                    result.TargetRemainingHP = target.CurrentHP;
                    return result;
                }
            }

            // Step 4: Apply class counter modifier
            float classModifier = GetClassModifier(attacker.Class, target.Class);

            // Step 5: Passive bonuses already applied via RecalculateCombatStats.
            // Step 6: Defense curve from the balance document:
            // DamageReduction = DEF / (DEF + 1200)
            // FinalDamage = AP * (1 - DamageReduction) * 0.45
            int32_t netDamage = Homec::Combat::CalculateFinalDamage(
                baseDamage,
                target.Combat.TotalDefense,
                Homec::Combat::BalanceConstants::PvPDamageScale,
                classModifier);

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

            if (!result.TargetDead && usedSkill &&
                usedSkill->EffectType != StatusEffectType::None &&
                usedSkill->EffectChance > 0.0f &&
                usedSkill->EffectDuration > 0.0f)
            {
                std::uniform_real_distribution<float> dist(0.0f, 1.0f);
                if (dist(m_Rng) <= (std::min)(1.0f, usedSkill->EffectChance))
                {
                    const int32_t effectAttackPower = (std::max)(0, static_cast<int32_t>(
                        usedSkill->EffectBaseDamage +
                        (attacker.Combat.TotalAttack * usedSkill->EffectDamagePercent)));
                    const int32_t tickDamage = Homec::Combat::CalculateFinalDamage(
                        effectAttackPower,
                        target.Combat.TotalDefense,
                        Homec::Combat::BalanceConstants::PvPDamageScale,
                        classModifier);

                    if (tickDamage > 0)
                    {
                        StatusEffect effect;
                        effect.Type = usedSkill->EffectType;
                        effect.SourcePlayerId = attacker.PlayerId;
                        effect.SourceSkillId = usedSkill->SkillId;
                        effect.TickDamage = tickDamage;
                        effect.RemainingDuration = usedSkill->EffectDuration;
                        effect.TickInterval = (std::max)(0.1f, usedSkill->EffectTickInterval);
                        effect.TickAccumulator = 0.0f;

                        auto existing = std::find_if(target.StatusEffects.begin(), target.StatusEffects.end(),
                            [&effect](const StatusEffect& active)
                            {
                                return active.Type == effect.Type &&
                                    active.SourcePlayerId == effect.SourcePlayerId &&
                                    active.SourceSkillId == effect.SourceSkillId;
                            });

                        if (existing != target.StatusEffects.end())
                            *existing = effect;
                        else
                            target.StatusEffects.push_back(effect);

                        target.NeedsSave = true;
                        result.EffectApplied = true;
                        result.EffectType = static_cast<int32_t>(usedSkill->EffectType);
                    }
                }
            }

            return result;
        }

        // Class counter chain from the balance document:
        // Warrior -> Hunter, Hunter -> Priest, Priest -> Mage, Mage -> Warrior.
        static float GetClassModifier(ClassType attacker, ClassType target)
        {
            return Homec::Combat::GetClassCounterMultiplier(
                ToBalanceClass(attacker),
                ToBalanceClass(target));
        }

    private:
        std::mt19937 m_Rng;
    };
}
