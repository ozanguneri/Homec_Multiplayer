#pragma once

#include "Homec/GameServer/Game/LootTypes.h"

#include <mutex>
#include <vector>

namespace Homec::GameServer::Database { class DatabasePool; }

namespace Homec::GameServer::Game
{
    class DropModifierService
    {
    public:
        void SetDBPool(Database::DatabasePool* db) { m_DBPool = db; }
        bool Reload();

        uint32_t GetModifierForKill(const MonsterDeathLootContext& context,
                                    const PlayerFarmState& farmState,
                                    uint32_t lootTableId = 0) const;

        uint32_t GetMaxRecoverySeconds() const;

    private:
        bool RuleMatchesScope(const DropModifierRule& rule,
                              const MonsterDeathLootContext& context,
                              uint32_t lootTableId) const;

        Database::DatabasePool* m_DBPool = nullptr;
        mutable std::mutex m_Mutex;
        std::vector<DropModifierRule> m_Rules;
    };
}
