#include "Homec/GameServer/Game/LootTableService.h"
#include "Homec/GameServer/Database/DatabasePool.h"
#include "Homec/GameServer/Log/Logger.h"

#include <algorithm>

namespace Homec::GameServer::Game
{
    namespace
    {
        uint32_t ToU32(const std::string& value, uint32_t fallback = 0)
        {
            if (value.empty()) return fallback;
            return static_cast<uint32_t>(std::stoul(value));
        }

        uint16_t ToU16(const std::string& value, uint16_t fallback = 0)
        {
            if (value.empty()) return fallback;
            return static_cast<uint16_t>(std::stoul(value));
        }

        int32_t ToI32(const std::string& value, int32_t fallback = 0)
        {
            if (value.empty()) return fallback;
            return static_cast<int32_t>(std::stoi(value));
        }

        uint8_t RarityToWire(const std::string& rarity)
        {
            if (rarity == "common") return 1;
            if (rarity == "uncommon") return 2;
            if (rarity == "rare") return 3;
            if (rarity == "epic") return 4;
            if (rarity == "legendary") return 5;
            return 0;
        }
    }

    LootTableService::LootTableService()
        : m_Rng(std::random_device{}())
    {
    }

    bool LootTableService::Reload()
    {
        std::unordered_map<uint32_t, LootTableDefinition> loaded;

        if (!m_DBPool)
        {
            std::lock_guard lock(m_Mutex);
            m_TablesByMonsterType.clear();
            LOG_WARN("LootTable", "Reload skipped: DB pool is not configured");
            return false;
        }

        auto tableResult = m_DBPool->Execute(
            "SELECT mlt.monster_type_id, lt.id, lt.name, COALESCE(lt.max_slots, 6) "
            "FROM monster_loot_tables mlt "
            "JOIN loot_tables lt ON lt.id = mlt.loot_table_id "
            "WHERE mlt.enabled = TRUE AND lt.enabled = TRUE");

        if (!tableResult.Success)
        {
            LOG_ERROR("LootTable", "Failed to load loot tables: " + tableResult.Error);
            return false;
        }

        for (const auto& row : tableResult.Rows)
        {
            if (row.size() < 4) continue;

            const uint32_t monsterTypeId = ToU32(row[0]);
            LootTableDefinition def;
            def.Id = ToU32(row[1]);
            def.Name = row[2];
            def.MaxSlots = (std::min)(ToU32(row[3], kMaxLootBoxSlots), kMaxLootBoxSlots);
            loaded[monsterTypeId] = std::move(def);
        }

        auto entryResult = m_DBPool->Execute(
            "SELECT loot_table_id, item_template_id, min_quantity, max_quantity, "
            "drop_chance_bps, COALESCE(rarity, ''), COALESCE(priority, 0) "
            "FROM loot_table_entries "
            "WHERE enabled = TRUE "
            "AND (starts_at IS NULL OR starts_at <= NOW()) "
            "AND (ends_at IS NULL OR ends_at > NOW()) "
            "ORDER BY priority DESC, id ASC");

        if (!entryResult.Success)
        {
            LOG_ERROR("LootTable", "Failed to load loot table entries: " + entryResult.Error);
            return false;
        }

        for (auto& [monsterTypeId, table] : loaded)
        {
            for (const auto& row : entryResult.Rows)
            {
                if (row.size() < 7) continue;
                if (ToU32(row[0]) != table.Id) continue;

                LootTableEntry entry;
                entry.LootTableId = table.Id;
                entry.ItemTemplateId = ToU32(row[1]);
                entry.MinQuantity = (std::max<uint16_t>)(1, ToU16(row[2], 1));
                entry.MaxQuantity = (std::max)(entry.MinQuantity, ToU16(row[3], entry.MinQuantity));
                entry.DropChanceBps = (std::min<uint32_t>)(10000, ToU32(row[4]));
                entry.Rarity = RarityToWire(row[5]);
                entry.Priority = ToI32(row[6]);
                table.Entries.push_back(entry);
            }
        }

        {
            std::lock_guard lock(m_Mutex);
            m_TablesByMonsterType = std::move(loaded);
        }

        LOG_INFO("LootTable", "Reloaded loot tables for " +
            std::to_string(m_TablesByMonsterType.size()) + " monster types");
        return true;
    }

    uint32_t LootTableService::GetLootTableIdForMonster(uint32_t monsterTypeId) const
    {
        std::lock_guard lock(m_Mutex);
        auto it = m_TablesByMonsterType.find(monsterTypeId);
        return it != m_TablesByMonsterType.end() ? it->second.Id : 0;
    }

    LootRollResult LootTableService::RollLoot(uint32_t monsterTypeId,
                                              uint32_t modifierBps,
                                              uint32_t maxSlots)
    {
        LootRollResult result;
        result.ModifierBps = (std::min<uint32_t>)(modifierBps, 10000);
        maxSlots = (std::min)(maxSlots, kMaxLootBoxSlots);

        LootTableDefinition table;
        {
            std::lock_guard lock(m_Mutex);
            auto it = m_TablesByMonsterType.find(monsterTypeId);
            if (it == m_TablesByMonsterType.end())
                return result;
            table = it->second;
        }

        result.LootTableId = table.Id;
        const uint32_t slotLimit = (std::min)(maxSlots, table.MaxSlots);
        if (slotLimit == 0 || table.Entries.empty())
            return result;

        std::vector<LootRollItem> candidates;
        std::uniform_int_distribution<uint32_t> rollDist(1, 10000);

        for (const auto& entry : table.Entries)
        {
            const uint32_t effectiveChance = static_cast<uint32_t>(
                (static_cast<uint64_t>(entry.DropChanceBps) * result.ModifierBps) / 10000ULL);

            const uint32_t roll = rollDist(m_Rng);
            const bool success = roll <= effectiveChance;

            LOG_DEBUG("LootTable",
                "monsterType=" + std::to_string(monsterTypeId) +
                " table=" + std::to_string(table.Id) +
                " item=" + std::to_string(entry.ItemTemplateId) +
                " baseBps=" + std::to_string(entry.DropChanceBps) +
                " modifierBps=" + std::to_string(result.ModifierBps) +
                " effectiveBps=" + std::to_string(effectiveChance) +
                " roll=" + std::to_string(roll) +
                (success ? " success" : " fail"));

            if (!success)
                continue;

            std::uniform_int_distribution<uint16_t> qtyDist(entry.MinQuantity, entry.MaxQuantity);

            LootRollItem item;
            item.ItemTemplateId = entry.ItemTemplateId;
            item.Quantity = qtyDist(m_Rng);
            item.Rarity = entry.Rarity;
            item.Priority = entry.Priority;
            item.BaseDropChanceBps = entry.DropChanceBps;
            item.EffectiveDropChanceBps = effectiveChance;
            candidates.push_back(item);
        }

        if (candidates.size() > slotLimit)
        {
            std::shuffle(candidates.begin(), candidates.end(), m_Rng);
            std::stable_sort(candidates.begin(), candidates.end(),
                [](const LootRollItem& a, const LootRollItem& b)
                {
                    return a.Priority > b.Priority;
                });
            candidates.resize(slotLimit);
        }

        result.Items = std::move(candidates);
        return result;
    }
}
