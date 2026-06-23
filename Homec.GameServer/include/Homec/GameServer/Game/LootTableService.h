#pragma once

#include "Homec/GameServer/Game/LootTypes.h"

#include <mutex>
#include <random>
#include <unordered_map>

namespace Homec::GameServer::Database { class DatabasePool; }

namespace Homec::GameServer::Game
{
    struct LootTableEntry
    {
        uint32_t LootTableId = 0;
        uint32_t ItemTemplateId = 0;
        uint16_t MinQuantity = 1;
        uint16_t MaxQuantity = 1;
        uint32_t DropChanceBps = 0;
        uint8_t Rarity = 0;
        int32_t Priority = 0;
    };

    struct LootTableDefinition
    {
        uint32_t Id = 0;
        std::string Name;
        uint32_t MaxSlots = kMaxLootBoxSlots;
        std::vector<LootTableEntry> Entries;
    };

    class LootTableService
    {
    public:
        LootTableService();

        void SetDBPool(Database::DatabasePool* db) { m_DBPool = db; }
        bool Reload();

        uint32_t GetLootTableIdForMonster(uint32_t monsterTypeId) const;

        LootRollResult RollLoot(uint32_t monsterTypeId,
                                uint32_t modifierBps,
                                uint32_t maxSlots = kMaxLootBoxSlots);

    private:
        Database::DatabasePool* m_DBPool = nullptr;
        mutable std::mutex m_Mutex;
        std::unordered_map<uint32_t, LootTableDefinition> m_TablesByMonsterType;
        std::mt19937 m_Rng;
    };
}
