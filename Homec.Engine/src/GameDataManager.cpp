#include "Homec/Engine/GameDataManager.h"

#include <cstring>
#include <Windows.h>

namespace Homec::Engine
{
    // Helper: safe read from byte buffer
    namespace
    {
        template<typename T>
        bool SafeRead(const uint8_t* data, size_t size, size_t& offset, T& out)
        {
            if (offset + sizeof(T) > size) return false;
            std::memcpy(&out, data + offset, sizeof(T));
            offset += sizeof(T);
            return true;
        }

        bool SafeReadString(const uint8_t* data, size_t size, size_t& offset, std::string& out)
        {
            uint16_t len = 0;
            if (!SafeRead(data, size, offset, len)) return false;
            if (offset + len > size) return false;
            out.assign(reinterpret_cast<const char*>(data + offset), len);
            offset += len;
            return true;
        }

        int64_t ReadInt64FromTwoUInt32(const uint8_t* data, size_t size, size_t& offset)
        {
            uint32_t lo = 0, hi = 0;
            SafeRead(data, size, offset, lo);
            SafeRead(data, size, offset, hi);
            return static_cast<int64_t>(lo) | (static_cast<int64_t>(hi) << 32);
        }
    }

    void GameDataManager::ParseInitialData(const uint8_t* data, size_t size)
    {
        size_t o = 0;

        uint8_t classType = 0;
        SafeRead(data, size, o, classType);
        m_Data.Class = static_cast<CharacterClass>(classType);

        SafeRead(data, size, o, m_Data.Level);

        // Wire protocol sends Experience as uint32_t; store as uint64_t totalExp
        uint32_t exp32 = 0;
        SafeRead(data, size, o, exp32);
        m_Data.Experience = static_cast<uint64_t>(exp32);

        // Calculate level from totalExp using thresholds
        m_Data.Level = CalculateLevelFromExp(m_Data.Experience);

        SafeRead(data, size, o, m_Data.Combat.CurrentHP);
        SafeRead(data, size, o, m_Data.Combat.CurrentMP);
        SafeRead(data, size, o, m_Data.Combat.TotalHP);
        SafeRead(data, size, o, m_Data.Combat.TotalMP);
        SafeRead(data, size, o, m_Data.Combat.TotalAttack);
        SafeRead(data, size, o, m_Data.Combat.TotalDefense);
        SafeRead(data, size, o, m_Data.Combat.EvasionChance);

        SafeRead(data, size, o, m_Data.Stats.StatPoints);
        SafeRead(data, size, o, m_Data.Stats.HPPoints);
        SafeRead(data, size, o, m_Data.Stats.MPPoints);
        SafeRead(data, size, o, m_Data.Stats.STR);
        SafeRead(data, size, o, m_Data.Stats.DEX);
        SafeRead(data, size, o, m_Data.Stats.INT);

        SafeRead(data, size, o, m_Data.PosX);
        SafeRead(data, size, o, m_Data.PosY);
        SafeRead(data, size, o, m_Data.PosZ);
        SafeReadString(data, size, o, m_Data.MapName);

        // Equipment
        uint16_t equipCount = 0;
        SafeRead(data, size, o, equipCount);
        m_Data.Equipment.clear();
        m_Data.Equipment.reserve(equipCount);
        for (uint16_t i = 0; i < equipCount; ++i)
        {
            EquippedItemData item;
            item.ItemId = ReadInt64FromTwoUInt32(data, size, o);
            SafeRead(data, size, o, item.WeaponDamage);
            SafeRead(data, size, o, item.Defense);
            SafeRead(data, size, o, item.SlotType);
            m_Data.Equipment.push_back(item);
        }

        // Passives
        uint16_t passiveCount = 0;
        SafeRead(data, size, o, passiveCount);
        m_Data.Passives.clear();
        m_Data.Passives.reserve(passiveCount);
        for (uint16_t i = 0; i < passiveCount; ++i)
        {
            PassiveData ps;
            ps.PassiveId = ReadInt64FromTwoUInt32(data, size, o);
            SafeRead(data, size, o, ps.AttackPercent);
            SafeRead(data, size, o, ps.DefensePercent);
            SafeRead(data, size, o, ps.EvasionPercent);
            m_Data.Passives.push_back(ps);
        }

        // Skills
        uint16_t skillCount = 0;
        SafeRead(data, size, o, skillCount);
        m_Data.Skills.clear();
        m_Data.Skills.reserve(skillCount);
        for (uint16_t i = 0; i < skillCount; ++i)
        {
            SkillData sk;
            sk.SkillId = ReadInt64FromTwoUInt32(data, size, o);
            SafeRead(data, size, o, sk.BaseDamage);
            SafeRead(data, size, o, sk.DamagePercent);
            SafeRead(data, size, o, sk.Cooldown);
            m_Data.Skills.push_back(sk);
        }

        m_Data.Loaded = true;

        OutputDebugStringA(("[GameData] InitialData parsed: class="));
        OutputDebugStringA((std::to_string(classType) + " lv=" + std::to_string(m_Data.Level) +
            " hp=" + std::to_string(m_Data.Combat.CurrentHP) + "/" + std::to_string(m_Data.Combat.TotalHP) +
            " mp=" + std::to_string(m_Data.Combat.CurrentMP) + "/" + std::to_string(m_Data.Combat.TotalMP) +
            " atk=" + std::to_string(m_Data.Combat.TotalAttack) +
            " def=" + std::to_string(m_Data.Combat.TotalDefense) +
            " equip=" + std::to_string(equipCount) +
            " passives=" + std::to_string(passiveCount) +
            " skills=" + std::to_string(skillCount) + "\n").c_str());
    }

    void GameDataManager::ParseStatUpdate(const uint8_t* data, size_t size)
    {
        if (size < 24) return; // 6 x int32

        size_t o = 0;
        SafeRead(data, size, o, m_Data.Stats.StatPoints);
        SafeRead(data, size, o, m_Data.Stats.HPPoints);
        SafeRead(data, size, o, m_Data.Stats.MPPoints);
        SafeRead(data, size, o, m_Data.Stats.STR);
        SafeRead(data, size, o, m_Data.Stats.DEX);
        SafeRead(data, size, o, m_Data.Stats.INT);

        OutputDebugStringA(("[GameData] StatUpdate: pts=" +
            std::to_string(m_Data.Stats.StatPoints) +
            " str=" + std::to_string(m_Data.Stats.STR) +
            " dex=" + std::to_string(m_Data.Stats.DEX) +
            " int=" + std::to_string(m_Data.Stats.INT) + "\n").c_str());
    }

    GameDataManager::GameDataManager()
    {
        // Default thresholds: 200 * level^3 cumulative (matches server seed data).
        // These get overridden when SetLevelThresholds() is called with server data.
        std::vector<std::pair<uint16_t, uint64_t>> defaults;
        uint64_t sum = 0;
        for (uint16_t lvl = 1; lvl <= 50; ++lvl)
        {
            sum += 200ULL * lvl * lvl * lvl;
            defaults.push_back({ lvl, sum });
        }
        m_LevelThresholds = std::move(defaults);
    }

    void GameDataManager::SetLevelThresholds(
        const std::vector<std::pair<uint16_t, uint64_t>>& thresholds)
    {
        m_LevelThresholds = thresholds;
    }

    uint16_t GameDataManager::CalculateLevelFromExp(uint64_t totalExp) const
    {
        uint16_t level = 1;
        for (const auto& [lvl, cumExp] : m_LevelThresholds)
        {
            if (totalExp >= cumExp)
                level = lvl;
            else
                break;
        }
        return level;
    }

    void GameDataManager::AddExperience(uint64_t amount)
    {
        m_Data.Experience += amount;

        uint16_t oldLevel = m_Data.Level;
        m_Data.Level = CalculateLevelFromExp(m_Data.Experience);

        // Award stat points for each new level gained
        if (m_Data.Level > oldLevel)
        {
            int32_t levelsGained = static_cast<int32_t>(m_Data.Level - oldLevel);
            m_Data.Stats.StatPoints += levelsGained * 5;  // 5 stat points per level

            OutputDebugStringA(("[GameData] LEVEL UP! " +
                std::to_string(oldLevel) + " -> " + std::to_string(m_Data.Level) +
                " (+" + std::to_string(levelsGained * 5) + " StatPoints, TotalEXP=" +
                std::to_string(m_Data.Experience) + ")\n").c_str());
        }

        if (!m_Data.Loaded) m_Data.Loaded = true;
    }

    uint64_t GameDataManager::GetExpForNextLevel() const
    {
        for (const auto& [lvl, cumExp] : m_LevelThresholds)
        {
            if (lvl == m_Data.Level + 1)
                return cumExp;
        }
        // Max level reached — return current threshold
        if (!m_LevelThresholds.empty())
            return m_LevelThresholds.back().second;
        return 0;
    }

    uint64_t GameDataManager::GetExpProgressInLevel() const
    {
        // EXP earned within the current level = totalExp - cumulative threshold of previous level
        uint64_t prevThreshold = 0;
        for (const auto& [lvl, cumExp] : m_LevelThresholds)
        {
            if (lvl == m_Data.Level)
                break;
            prevThreshold = cumExp;
        }
        return m_Data.Experience - prevThreshold;
    }

    uint64_t GameDataManager::GetExpRequiredForCurrentLevel() const
    {
        // Per-level EXP = cumulative[current] - cumulative[current-1]
        uint64_t prevThreshold = 0;
        uint64_t currThreshold = 0;
        for (const auto& [lvl, cumExp] : m_LevelThresholds)
        {
            if (lvl == m_Data.Level)
            {
                currThreshold = cumExp;
                break;
            }
            prevThreshold = cumExp;
        }
        return currThreshold > prevThreshold ? currThreshold - prevThreshold : 1;
    }

    void GameDataManager::ParseCombatUpdate(const uint8_t* data, size_t size)
    {
        if (size < 24) return; // 6 x int32

        size_t o = 0;
        SafeRead(data, size, o, m_Data.Combat.CurrentHP);
        SafeRead(data, size, o, m_Data.Combat.CurrentMP);
        SafeRead(data, size, o, m_Data.Combat.TotalHP);
        SafeRead(data, size, o, m_Data.Combat.TotalMP);
        SafeRead(data, size, o, m_Data.Combat.TotalAttack);
        SafeRead(data, size, o, m_Data.Combat.TotalDefense);

        OutputDebugStringA(("[GameData] CombatUpdate: hp=" +
            std::to_string(m_Data.Combat.CurrentHP) + "/" + std::to_string(m_Data.Combat.TotalHP) +
            " mp=" + std::to_string(m_Data.Combat.CurrentMP) + "/" + std::to_string(m_Data.Combat.TotalMP) + "\n").c_str());
    }
}
