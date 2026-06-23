#pragma once

#include "Homec/GameServer/Game/LootTypes.h"

#include <mutex>
#include <string>
#include <unordered_map>

namespace Homec::GameServer::Database { class AsyncDBQueue; }

namespace Homec::GameServer::Game
{
    class PlayerFarmStateService
    {
    public:
        void SetDBQueue(Database::AsyncDBQueue* queue) { m_DBQueue = queue; }

        PlayerFarmState UpdateOnMonsterKill(const MonsterDeathLootContext& context,
                                            uint64_t nowMs,
                                            uint32_t recoverySeconds,
                                            float farmGridSize);

        void SetCurrentModifier(uint32_t playerId,
                                uint32_t accountId,
                                uint32_t mapId,
                                const std::string& farmAreaKey,
                                uint32_t modifierBps);

        void UpdateFlush(float deltaTime);
        void FlushDirty();

        static std::string BuildFarmAreaKey(const MonsterDeathLootContext& context,
                                            float farmGridSize);

    private:
        static std::string BuildIdentityKey(uint32_t playerId, uint32_t accountId);
        static std::string BuildStateKey(uint32_t playerId,
                                         uint32_t accountId,
                                         uint32_t mapId,
                                         const std::string& farmAreaKey);

        Database::AsyncDBQueue* m_DBQueue = nullptr;
        std::mutex m_Mutex;
        std::unordered_map<std::string, PlayerFarmState> m_States;
        float m_FlushTimer = 0.0f;
    };
}
