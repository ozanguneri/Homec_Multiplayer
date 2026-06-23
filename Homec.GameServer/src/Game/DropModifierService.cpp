#include "Homec/GameServer/Game/DropModifierService.h"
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

        bool ToBool(const std::string& value)
        {
            return value == "t" || value == "true" || value == "1";
        }
    }

    bool DropModifierService::Reload()
    {
        std::vector<DropModifierRule> loaded;

        if (!m_DBPool)
        {
            std::lock_guard lock(m_Mutex);
            m_Rules.clear();
            LOG_WARN("DropModifier", "Reload skipped: DB pool is not configured");
            return false;
        }

        auto result = m_DBPool->Execute(
            "SELECT id, name, enabled, scope_type, COALESCE(scope_id, 0), "
            "same_area_duration_seconds, COALESCE(kill_count_threshold, 0), "
            "modifier_bps, recovery_seconds "
            "FROM drop_modifier_rules "
            "WHERE enabled = TRUE "
            "ORDER BY same_area_duration_seconds ASC, modifier_bps ASC");

        if (!result.Success)
        {
            LOG_ERROR("DropModifier", "Failed to load rules: " + result.Error);
            return false;
        }

        for (const auto& row : result.Rows)
        {
            if (row.size() < 9) continue;

            DropModifierRule rule;
            rule.Id = ToU32(row[0]);
            rule.Name = row[1];
            rule.Enabled = ToBool(row[2]);
            rule.ScopeType = row[3];
            rule.ScopeId = ToU32(row[4]);
            rule.SameAreaDurationSeconds = ToU32(row[5]);
            rule.KillCountThreshold = ToU32(row[6]);
            rule.ModifierBps = (std::min<uint32_t>)(10000, ToU32(row[7], 10000));
            rule.RecoverySeconds = ToU32(row[8], 1800);
            loaded.push_back(std::move(rule));
        }

        {
            std::lock_guard lock(m_Mutex);
            m_Rules = std::move(loaded);
        }

        LOG_INFO("DropModifier", "Reloaded " + std::to_string(m_Rules.size()) + " rules");
        return true;
    }

    uint32_t DropModifierService::GetModifierForKill(const MonsterDeathLootContext& context,
                                                     const PlayerFarmState& farmState,
                                                     uint32_t lootTableId) const
    {
        uint32_t modifier = 10000;

        std::lock_guard lock(m_Mutex);
        for (const auto& rule : m_Rules)
        {
            if (!rule.Enabled || !RuleMatchesScope(rule, context, lootTableId))
                continue;

            if (farmState.AccumulatedSeconds < rule.SameAreaDurationSeconds)
                continue;

            if (rule.KillCountThreshold > 0 && farmState.KillCount < rule.KillCountThreshold)
                continue;

            modifier = (std::min)(modifier, rule.ModifierBps);
        }

        return modifier;
    }

    uint32_t DropModifierService::GetMaxRecoverySeconds() const
    {
        uint32_t recovery = 1800;
        std::lock_guard lock(m_Mutex);
        for (const auto& rule : m_Rules)
            recovery = (std::max)(recovery, rule.RecoverySeconds);
        return recovery;
    }

    bool DropModifierService::RuleMatchesScope(const DropModifierRule& rule,
                                               const MonsterDeathLootContext& context,
                                               uint32_t lootTableId) const
    {
        if (rule.ScopeType == "global")
            return true;
        if (rule.ScopeType == "map")
            return rule.ScopeId == context.MapId;
        if (rule.ScopeType == "zone")
            return false;
        if (rule.ScopeType == "spawn_area")
            return context.SpawnAreaId != 0 && rule.ScopeId == context.SpawnAreaId;
        if (rule.ScopeType == "monster_type")
            return rule.ScopeId == context.SourceMonsterTypeId;
        if (rule.ScopeType == "loot_table")
            return lootTableId != 0 && rule.ScopeId == lootTableId;
        if (rule.ScopeType == "item_rarity")
            return false;
        return false;
    }
}
