#include "Homec/Engine/GameDataManager.h"

#include <algorithm>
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

        const char* SkillTreeName(int32_t skillTreeType)
        {
            switch (skillTreeType)
            {
            case 0: return "Sword";
            case 1: return "Spear";
            case 2: return "Axe";
            case 3: return "Attack";
            case 4: return "Defence";
            default: return "Skill Tree";
            }
        }

        int32_t GetSkillTreeAllocatedPoints(const LocalPlayerGameData& data, int32_t skillTreeType)
        {
            int32_t points = 0;
            for (const auto& skill : data.Skills)
            {
                if (skill.SkillTreeType == skillTreeType)
                    points = (std::max)(points, skill.AllocatedPoints);
            }
            return points;
        }

        SkillData& EnsureSkillTreePointHolder(LocalPlayerGameData& data, int32_t skillTreeType)
        {
            const int64_t holderId = static_cast<int64_t>(MakeSkillTreePointRequestId(skillTreeType));
            auto it = std::find_if(data.Skills.begin(), data.Skills.end(),
                [holderId](const SkillData& skill) { return skill.SkillId == holderId; });
            if (it != data.Skills.end())
                return *it;

            SkillData holder;
            holder.SkillId = holderId;
            holder.Code = std::string("__skill_tree_") + std::to_string(skillTreeType);
            holder.Name = SkillTreeName(skillTreeType);
            holder.ClassType = -1;
            holder.SkillTreeType = skillTreeType;
            holder.RequiredLevel = 1;
            holder.SkillPointsRequired = 0;
            holder.HotbarPage = -1;
            holder.HotbarSlot = -1;
            data.Skills.push_back(std::move(holder));
            return data.Skills.back();
        }
    }

    void GameDataManager::ParseInitialData(const uint8_t* data, size_t size)
    {
        size_t o = 0;
        m_Data.SurvivalInventory.clear();
        m_Data.ActiveContainer = SurvivalContainerData{};
        m_Data.SurvivalVitals = SurvivalVitalsData{};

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
        SafeRead(data, size, o, m_Data.Stats.SkillPoints);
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
            SafeReadString(data, size, o, item.ItemName);
            SafeReadString(data, size, o, item.VisualModelPath);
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
            SafeReadString(data, size, o, sk.Code);
            SafeReadString(data, size, o, sk.Name);
            SafeRead(data, size, o, sk.ClassType);
            SafeRead(data, size, o, sk.SkillTreeType);
            SafeRead(data, size, o, sk.BaseDamage);
            SafeRead(data, size, o, sk.DamagePercent);
            SafeRead(data, size, o, sk.Cooldown);
            SafeRead(data, size, o, sk.CastRange);
            SafeRead(data, size, o, sk.RequiredLevel);
            SafeRead(data, size, o, sk.SkillPointsRequired);
            SafeRead(data, size, o, sk.AllocatedPoints);
            SafeReadString(data, size, o, sk.AnimationPath);
            SafeReadString(data, size, o, sk.IconPath);
            SafeRead(data, size, o, sk.EffectType);
            SafeRead(data, size, o, sk.EffectChance);
            SafeRead(data, size, o, sk.EffectBaseDamage);
            SafeRead(data, size, o, sk.EffectDamagePercent);
            SafeRead(data, size, o, sk.EffectDuration);
            SafeRead(data, size, o, sk.EffectTickInterval);
            SafeRead(data, size, o, sk.HotbarPage);
            SafeRead(data, size, o, sk.HotbarSlot);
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
            " skillPts=" + std::to_string(m_Data.Stats.SkillPoints) +
            " skills=" + std::to_string(skillCount) + "\n").c_str());
    }

    void GameDataManager::ParseStatUpdate(const uint8_t* data, size_t size)
    {
        if (size < 24) return; // legacy payload: 6 x int32

        size_t o = 0;
        SafeRead(data, size, o, m_Data.Stats.StatPoints);
        if (size >= 28)
            SafeRead(data, size, o, m_Data.Stats.SkillPoints);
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

    void GameDataManager::ApplyInventoryUpdate(uint32_t slotIndex,
                                               uint32_t itemTemplateId,
                                               uint32_t quantity)
    {
        auto it = std::find_if(m_Data.SurvivalInventory.begin(), m_Data.SurvivalInventory.end(),
            [slotIndex](const SurvivalInventorySlotData& slot)
            {
                return slot.SlotIndex == slotIndex;
            });

        if (itemTemplateId == 0 || quantity == 0)
        {
            if (it != m_Data.SurvivalInventory.end())
                m_Data.SurvivalInventory.erase(it);
        }
        else if (it != m_Data.SurvivalInventory.end())
        {
            it->ItemTemplateId = itemTemplateId;
            it->Quantity = quantity;
        }
        else
        {
            m_Data.SurvivalInventory.push_back(SurvivalInventorySlotData{
                slotIndex,
                itemTemplateId,
                quantity
            });
        }

        std::sort(m_Data.SurvivalInventory.begin(), m_Data.SurvivalInventory.end(),
            [](const SurvivalInventorySlotData& a, const SurvivalInventorySlotData& b)
            {
                return a.SlotIndex < b.SlotIndex;
            });
    }

    void GameDataManager::ApplyContainerSnapshot(
        uint32_t worldObjectId,
        const std::vector<SurvivalContainerSlotData>& slots)
    {
        if (worldObjectId == 0)
        {
            OutputDebugStringA("[Survival] ignored container snapshot with objectId=0\n");
            return;
        }

        m_Data.ActiveContainer.WorldObjectId = worldObjectId;
        m_Data.ActiveContainer.Slots = slots;

        std::sort(m_Data.ActiveContainer.Slots.begin(), m_Data.ActiveContainer.Slots.end(),
            [](const SurvivalContainerSlotData& a, const SurvivalContainerSlotData& b)
            {
                return a.SlotIndex < b.SlotIndex;
            });

        OutputDebugStringA(("[Survival] container snapshot objectId=" +
            std::to_string(worldObjectId) +
            " slots=" + std::to_string(m_Data.ActiveContainer.Slots.size()) + "\n").c_str());
    }

    void GameDataManager::ClearActiveContainer(uint32_t worldObjectId)
    {
        if (worldObjectId != 0 &&
            m_Data.ActiveContainer.WorldObjectId != 0 &&
            m_Data.ActiveContainer.WorldObjectId != worldObjectId)
        {
            return;
        }

        if (m_Data.ActiveContainer.WorldObjectId == 0 &&
            m_Data.ActiveContainer.Slots.empty())
        {
            return;
        }

        OutputDebugStringA(("[Survival] clear active container objectId=" +
            std::to_string(m_Data.ActiveContainer.WorldObjectId) + "\n").c_str());
        m_Data.ActiveContainer = SurvivalContainerData{};
    }

    void GameDataManager::ApplySurvivalStateUpdate(uint32_t playerId,
                                                   int32_t currentHP,
                                                   int32_t maxHP,
                                                   int32_t hunger,
                                                   int32_t thirst,
                                                   int32_t stamina,
                                                   int32_t temperature)
    {
        (void)playerId;

        m_Data.Combat.CurrentHP = currentHP;
        if (maxHP > 0)
            m_Data.Combat.TotalHP = maxHP;

        m_Data.SurvivalVitals.Hunger = (std::clamp)(hunger, 0, 100);
        m_Data.SurvivalVitals.Thirst = (std::clamp)(thirst, 0, 100);
        m_Data.SurvivalVitals.Stamina = (std::clamp)(stamina, 0, 100);
        m_Data.SurvivalVitals.Temperature = temperature;

        OutputDebugStringA(("[Survival] state hp=" + std::to_string(m_Data.Combat.CurrentHP) +
            "/" + std::to_string(m_Data.Combat.TotalHP) +
            " hunger=" + std::to_string(m_Data.SurvivalVitals.Hunger) +
            " thirst=" + std::to_string(m_Data.SurvivalVitals.Thirst) +
            " stamina=" + std::to_string(m_Data.SurvivalVitals.Stamina) +
            " temp=" + std::to_string(m_Data.SurvivalVitals.Temperature) + "\n").c_str());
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

    void GameDataManager::EnsureOfflineDebugData()
    {
        if (m_Data.Loaded && !m_Data.Skills.empty())
            return;

        m_Data.Loaded = true;
        m_Data.Class = CharacterClass::Warrior;
        m_Data.Level = (std::max<uint16_t>)(1, m_Data.Level);
        m_Data.Combat.CurrentHP = m_Data.Combat.CurrentHP > 0 ? m_Data.Combat.CurrentHP : 100;
        m_Data.Combat.TotalHP = m_Data.Combat.TotalHP > 0 ? m_Data.Combat.TotalHP : 100;
        m_Data.Combat.CurrentMP = m_Data.Combat.CurrentMP > 0 ? m_Data.Combat.CurrentMP : 50;
        m_Data.Combat.TotalMP = m_Data.Combat.TotalMP > 0 ? m_Data.Combat.TotalMP : 50;
        m_Data.Combat.TotalAttack = m_Data.Combat.TotalAttack > 0 ? m_Data.Combat.TotalAttack : 10;
        m_Data.Combat.TotalDefense = m_Data.Combat.TotalDefense > 0 ? m_Data.Combat.TotalDefense : 5;
        m_Data.MapName = m_Data.MapName.empty() ? "OakHollow" : m_Data.MapName;

        if (!m_Data.Skills.empty())
            return;

        auto makeSkill = [](int64_t id,
                            const char* code,
                            const char* name,
                            int32_t requiredLevel,
                            int32_t maxPoints,
                            int32_t treeType,
                            const char* animationPath,
                            const char* iconPath)
        {
            SkillData skill;
            skill.SkillId = id;
            skill.Code = code;
            skill.Name = name;
            skill.ClassType = 0;
            skill.SkillTreeType = treeType;
            skill.BaseDamage = 10;
            skill.DamagePercent = 1.0f;
            skill.Cooldown = 1.0f;
            skill.CastRange = 2.5f;
            skill.RequiredLevel = requiredLevel;
            skill.SkillPointsRequired = maxPoints;
            skill.AnimationPath = animationPath;
            skill.IconPath = iconPath;
            return skill;
        };

        m_Data.Skills = {
            makeSkill(1, "warrior_slash", "Slash", 1, 5, 0,
                "skills/warrior/slash.fbx", "skills/warrior/icons/slash.png")
        };
    }

    void GameDataManager::AddOfflineDebugLevels(int32_t levels)
    {
        EnsureOfflineDebugData();
        levels = (std::clamp)(levels, 1, 10);
        m_Data.Level = static_cast<uint16_t>((std::min<int32_t>)(50, static_cast<int32_t>(m_Data.Level) + levels));
        m_Data.Stats.StatPoints += levels * 5;
        m_Data.Stats.SkillPoints += levels * 2;

        OutputDebugStringA(("[GameData] Offline debug level +" + std::to_string(levels) +
            " lv=" + std::to_string(m_Data.Level) +
            " skillPts=" + std::to_string(m_Data.Stats.SkillPoints) + "\n").c_str());
    }

    bool GameDataManager::AllocateOfflineSkillPoint(int64_t skillId)
    {
        EnsureOfflineDebugData();
        if (m_Data.Stats.SkillPoints <= 0)
            return false;

        int32_t skillTreeType = SkillTreeFromPointRequestId(skillId);
        if (skillTreeType < 0)
        {
            auto it = std::find_if(m_Data.Skills.begin(), m_Data.Skills.end(),
                [skillId](const SkillData& skill) { return skill.SkillId == skillId; });
            if (it == m_Data.Skills.end())
                return false;
            skillTreeType = it->SkillTreeType;
        }

        if (skillTreeType < 0 || skillTreeType >= SKILL_TREE_COUNT)
            return false;

        const int32_t maxPoints = (std::max)(1, static_cast<int32_t>(m_Data.Level));
        const int32_t treePoints = GetSkillTreeAllocatedPoints(m_Data, skillTreeType);
        if (treePoints >= maxPoints)
            return false;

        auto& holder = EnsureSkillTreePointHolder(m_Data, skillTreeType);
        holder.AllocatedPoints = treePoints + 1;
        --m_Data.Stats.SkillPoints;
        return true;
    }

    bool GameDataManager::AssignSkillToHotbar(int64_t skillId, int32_t pageIndex, int32_t slotIndex)
    {
        EnsureOfflineDebugData();
        if (skillId <= 0 || IsSkillTreePointRequestId(skillId))
            return false;

        pageIndex = (std::clamp)(pageIndex, 0, 7);
        slotIndex = (std::clamp)(slotIndex, 0, 9);

        auto target = std::find_if(m_Data.Skills.begin(), m_Data.Skills.end(),
            [skillId](const SkillData& skill) { return skill.SkillId == skillId; });
        if (target == m_Data.Skills.end() || IsSkillTreePointRequestId(target->SkillId))
            return false;

        int32_t treePoints = GetSkillTreeAllocatedPoints(m_Data, target->SkillTreeType);
        const int32_t requiredLevel = (std::max)(1, target->RequiredLevel);
        const int32_t requiredPoints = (std::max)(0, target->SkillPointsRequired);
        if (target->ClassType != static_cast<int32_t>(m_Data.Class) ||
            m_Data.Level < static_cast<uint16_t>(requiredLevel) ||
            treePoints < requiredPoints)
        {
            return false;
        }

        for (auto& skill : m_Data.Skills)
        {
            const bool sameBinding = skill.HotbarPage == pageIndex && skill.HotbarSlot == slotIndex;
            const bool sameSkill = skill.SkillId == skillId;
            if (sameBinding || sameSkill)
            {
                skill.HotbarPage = -1;
                skill.HotbarSlot = -1;
            }
        }

        target->HotbarPage = pageIndex;
        target->HotbarSlot = slotIndex;
        return true;
    }

    bool GameDataManager::SetOfflineDebugSkills(const std::vector<SkillData>& skills)
    {
        if (skills.empty())
            return false;

        EnsureOfflineDebugData();

        int32_t previousTreePoints[SKILL_TREE_COUNT] = {};
        for (int tree = 0; tree < SKILL_TREE_COUNT; ++tree)
            previousTreePoints[tree] = GetSkillTreeAllocatedPoints(m_Data, tree);

        std::vector<SkillData> merged = skills;
        for (auto& incoming : merged)
        {
            auto previous = std::find_if(m_Data.Skills.begin(), m_Data.Skills.end(),
                [&](const SkillData& oldSkill) { return oldSkill.SkillId == incoming.SkillId; });
            if (previous == m_Data.Skills.end())
                continue;

            incoming.AllocatedPoints = previous->AllocatedPoints;
            incoming.HotbarPage = previous->HotbarPage;
            incoming.HotbarSlot = previous->HotbarSlot;
        }

        m_Data.Skills = std::move(merged);
        for (int tree = 0; tree < SKILL_TREE_COUNT; ++tree)
        {
            if (previousTreePoints[tree] <= 0)
                continue;
            auto& holder = EnsureSkillTreePointHolder(m_Data, tree);
            holder.AllocatedPoints = (std::max)(holder.AllocatedPoints, previousTreePoints[tree]);
        }
        m_Data.Loaded = true;
        return true;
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
            m_Data.Stats.SkillPoints += levelsGained * 2;

            OutputDebugStringA(("[GameData] LEVEL UP! " +
                std::to_string(oldLevel) + " -> " + std::to_string(m_Data.Level) +
                " (+" + std::to_string(levelsGained * 5) + " StatPoints, +" +
                std::to_string(levelsGained * 2) + " SkillPoints, TotalEXP=" +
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

    void GameDataManager::ApplyDamageTaken(int32_t currentHP)
    {
        const int32_t maxHP = (std::max)(0, m_Data.Combat.TotalHP);
        m_Data.Combat.CurrentHP = (std::max)(0, (std::min)(currentHP, maxHP));

        OutputDebugStringA(("[GameData] DamageTaken: hp=" +
            std::to_string(m_Data.Combat.CurrentHP) + "/" +
            std::to_string(m_Data.Combat.TotalHP) + "\n").c_str());
    }

    void GameDataManager::MarkDead()
    {
        m_Data.Combat.CurrentHP = 0;
        OutputDebugStringA("[GameData] Player dead.\n");
    }
}
