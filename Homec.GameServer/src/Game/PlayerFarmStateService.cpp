#include "Homec/GameServer/Game/PlayerFarmStateService.h"
#include "Homec/GameServer/Database/AsyncDBQueue.h"
#include "Homec/GameServer/Database/DatabasePool.h"
#include "Homec/GameServer/Log/Logger.h"

#include <cmath>
#include <vector>

namespace Homec::GameServer::Game
{
    std::string PlayerFarmStateService::BuildIdentityKey(uint32_t playerId, uint32_t accountId)
    {
        if (accountId != 0)
            return "account:" + std::to_string(accountId);
        return "player:" + std::to_string(playerId);
    }

    std::string PlayerFarmStateService::BuildFarmAreaKey(const MonsterDeathLootContext& context,
                                                         float farmGridSize)
    {
        if (context.SpawnAreaId != 0)
            return "spawn_area:" + std::to_string(context.SpawnAreaId);
        if (context.SpawnGroupId != 0)
            return "spawn_group:" + std::to_string(context.SpawnGroupId);
        if (context.SpawnPointId != 0)
            return "spawn_point:" + std::to_string(context.SpawnPointId);
        if (context.GridCellId != 0)
            return "grid_cell:" + std::to_string(context.GridCellId);

        const float safeGrid = farmGridSize > 0.01f ? farmGridSize : 30.0f;
        const int gx = static_cast<int>(std::floor(context.DeathPosition.X / safeGrid));
        const int gz = static_cast<int>(std::floor(context.DeathPosition.Z / safeGrid));
        return "map:" + std::to_string(context.MapId) +
               ":grid:" + std::to_string(gx) + ":" + std::to_string(gz);
    }

    std::string PlayerFarmStateService::BuildStateKey(uint32_t playerId,
                                                      uint32_t accountId,
                                                      uint32_t mapId,
                                                      const std::string& farmAreaKey)
    {
        return BuildIdentityKey(playerId, accountId) + "|map:" +
               std::to_string(mapId) + "|" + farmAreaKey;
    }

    PlayerFarmState PlayerFarmStateService::UpdateOnMonsterKill(
        const MonsterDeathLootContext& context,
        uint64_t nowMs,
        uint32_t recoverySeconds,
        float farmGridSize)
    {
        const std::string farmAreaKey = BuildFarmAreaKey(context, farmGridSize);
        const std::string stateKey = BuildStateKey(
            context.OwnerPlayerId, context.OwnerAccountId, context.MapId, farmAreaKey);

        std::lock_guard lock(m_Mutex);
        auto& state = m_States[stateKey];
        if (state.FarmAreaKey.empty())
        {
            state.PlayerId = context.OwnerPlayerId;
            state.AccountId = context.OwnerAccountId;
            state.MapId = context.MapId;
            state.FarmAreaKey = farmAreaKey;
            state.FirstSeenAtMs = nowMs;
            state.LastSeenAtMs = nowMs;
            state.CurrentModifierBps = 10000;
        }

        const uint64_t recoveryMs = static_cast<uint64_t>(recoverySeconds) * 1000ULL;
        if (state.LastSeenAtMs != 0 && nowMs > state.LastSeenAtMs + recoveryMs)
        {
            state.FirstSeenAtMs = nowMs;
            state.AccumulatedSeconds = 0;
            state.KillCount = 0;
            state.CurrentModifierBps = 10000;
        }
        else if (state.LastSeenAtMs != 0 && nowMs > state.LastSeenAtMs)
        {
            const uint64_t elapsedSeconds = (nowMs - state.LastSeenAtMs) / 1000ULL;
            state.AccumulatedSeconds = static_cast<uint32_t>(
                (std::min<uint64_t>)(UINT32_MAX, state.AccumulatedSeconds + elapsedSeconds));
        }

        state.LastSeenAtMs = nowMs;
        state.KillCount += 1;
        state.Dirty = true;
        return state;
    }

    void PlayerFarmStateService::SetCurrentModifier(uint32_t playerId,
                                                    uint32_t accountId,
                                                    uint32_t mapId,
                                                    const std::string& farmAreaKey,
                                                    uint32_t modifierBps)
    {
        const std::string stateKey = BuildStateKey(playerId, accountId, mapId, farmAreaKey);
        std::lock_guard lock(m_Mutex);
        auto it = m_States.find(stateKey);
        if (it == m_States.end()) return;
        it->second.CurrentModifierBps = modifierBps;
        it->second.Dirty = true;
    }

    void PlayerFarmStateService::UpdateFlush(float deltaTime)
    {
        m_FlushTimer += deltaTime;
        if (m_FlushTimer < 60.0f)
            return;

        m_FlushTimer = 0.0f;
        FlushDirty();
    }

    void PlayerFarmStateService::FlushDirty()
    {
        if (!m_DBQueue)
            return;

        std::vector<PlayerFarmState> dirty;
        {
            std::lock_guard lock(m_Mutex);
            for (auto& [key, state] : m_States)
            {
                if (!state.Dirty) continue;
                dirty.push_back(state);
                state.Dirty = false;
            }
        }

        for (auto state : dirty)
        {
            m_DBQueue->Enqueue([state](Database::DatabasePool& pool)
            {
                pool.Execute(
                    "INSERT INTO player_farm_state "
                    "(player_id, account_id, map_id, farm_area_key, first_seen_at, last_seen_at, "
                    "accumulated_seconds, kill_count, current_modifier_bps, updated_at) "
                    "VALUES ($1, NULLIF($2, 0), $3, $4, "
                    "TO_TIMESTAMP($5::double precision / 1000.0), "
                    "TO_TIMESTAMP($6::double precision / 1000.0), $7, $8, $9, NOW()) "
                    "ON CONFLICT (player_id, map_id, farm_area_key) DO UPDATE SET "
                    "account_id=EXCLUDED.account_id, first_seen_at=EXCLUDED.first_seen_at, "
                    "last_seen_at=EXCLUDED.last_seen_at, accumulated_seconds=EXCLUDED.accumulated_seconds, "
                    "kill_count=EXCLUDED.kill_count, current_modifier_bps=EXCLUDED.current_modifier_bps, "
                    "updated_at=NOW()",
                    { std::to_string(state.PlayerId),
                      std::to_string(state.AccountId),
                      std::to_string(state.MapId),
                      state.FarmAreaKey,
                      std::to_string(state.FirstSeenAtMs),
                      std::to_string(state.LastSeenAtMs),
                      std::to_string(state.AccumulatedSeconds),
                      std::to_string(state.KillCount),
                      std::to_string(state.CurrentModifierBps) });
            });
        }

        if (!dirty.empty())
            LOG_DEBUG("FarmState", "Queued farm-state flush rows=" + std::to_string(dirty.size()));
    }
}
