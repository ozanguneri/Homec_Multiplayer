#pragma once
#include "Homec/GameServer/Game/PlayerState.h"

#include <algorithm>

namespace Homec::GameServer::Game
{
    // Update all cooldowns, buffs, and periodic effects for a single player.
    // Called once per game tick for each online player.
    inline void UpdatePlayerTimers(PlayerState& state, float deltaTime)
    {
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
    }
}
