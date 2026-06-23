#pragma once
#include "Homec/GameServer/Game/PlayerState.h"

#include <algorithm>
#include <vector>

namespace Homec::GameServer::Game
{
    struct PeriodicDamageEvent
    {
        uint32_t SourcePlayerId = 0;
        int32_t EffectType = 0;
        int32_t Damage = 0;
        int32_t CurrentHP = 0;
        bool TargetDead = false;
    };

    // Update all cooldowns, buffs, and periodic effects for a single player.
    // Called once per game tick for each online player.
    inline std::vector<PeriodicDamageEvent> UpdatePlayerTimers(PlayerState& state, float deltaTime)
    {
        std::vector<PeriodicDamageEvent> damageEvents;

        // Tick skill cooldowns
        for (auto& skill : state.Skills)
        {
            if (skill.RemainingCD > 0.0f)
            {
                skill.RemainingCD -= deltaTime;
                if (skill.RemainingCD < 0.0f)
                    skill.RemainingCD = 0.0f;
            }
        }

        bool statusExpired = false;
        for (auto& effect : state.StatusEffects)
        {
            if (effect.Type != StatusEffectType::None &&
                effect.TickDamage > 0 &&
                effect.TickInterval > 0.0f &&
                effect.RemainingDuration > 0.0f &&
                state.CurrentHP > 0)
            {
                const float activeDelta = (std::min)(deltaTime, effect.RemainingDuration);
                effect.TickAccumulator += activeDelta;
                while (effect.TickAccumulator >= effect.TickInterval &&
                    effect.RemainingDuration > 0.0f &&
                    state.CurrentHP > 0)
                {
                    effect.TickAccumulator -= effect.TickInterval;

                    const int32_t damage = (std::min)(effect.TickDamage, state.CurrentHP);
                    state.CurrentHP = (std::max)(0, state.CurrentHP - damage);
                    state.NeedsSave = true;

                    damageEvents.push_back(PeriodicDamageEvent{
                        effect.SourcePlayerId,
                        static_cast<int32_t>(effect.Type),
                        damage,
                        state.CurrentHP,
                        state.CurrentHP <= 0
                    });
                }
            }

            effect.RemainingDuration -= deltaTime;
            if (effect.RemainingDuration <= 0.0f || state.CurrentHP <= 0)
                statusExpired = true;
        }

        if (statusExpired)
        {
            state.StatusEffects.erase(
                std::remove_if(state.StatusEffects.begin(), state.StatusEffects.end(),
                    [&state](const StatusEffect& effect)
                    {
                        return effect.RemainingDuration <= 0.0f || state.CurrentHP <= 0;
                    }),
                state.StatusEffects.end());
        }

        // Tick buffs: apply HoT, decrement duration, remove expired
        bool buffExpired = false;
        for (auto& buff : state.Buffs)
        {
            // Apply heal-over-time
            if (buff.HealPerSec > 0.0f && state.CurrentHP > 0)
            {
                int32_t heal = static_cast<int32_t>(buff.HealPerSec * deltaTime);
                state.CurrentHP = (std::min)(state.Combat.TotalHP, state.CurrentHP + heal);
            }

            buff.Duration -= deltaTime;
            if (buff.Duration <= 0.0f)
                buffExpired = true;
        }

        // Remove expired buffs
        if (buffExpired)
        {
            state.Buffs.erase(
                std::remove_if(state.Buffs.begin(), state.Buffs.end(),
                    [](const Buff& b) { return b.Duration <= 0.0f; }),
                state.Buffs.end());

            // Recompute combat stats since buff bonuses changed
            state.Combat.Dirty = true;
        }

        return damageEvents;
    }
}
