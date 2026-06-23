#pragma once

#include "Homec/Engine/CharacterData.h"

#include <cstdint>
#include <vector>
#include <utility>
#include <mutex>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Engine
{
    // Manages the local player's game state received from the server.
    // Thread-safe: server packets arrive from the recv thread via main-thread poll,
    // but HUD reads may happen at any time during Update().
    class HOMEC_ENGINE_API GameDataManager
    {
    public:
        GameDataManager();
        ~GameDataManager() = default;

        // Parse SMSG_INITIAL_DATA payload (binary, matches server PacketBuffer format)
        void ParseInitialData(const uint8_t* data, size_t size);

        // Parse SMSG_STAT_UPDATE payload
        void ParseStatUpdate(const uint8_t* data, size_t size);

        // Parse SMSG_COMBAT_UPDATE payload
        void ParseCombatUpdate(const uint8_t* data, size_t size);
        void ApplyDamageTaken(int32_t currentHP);
        void MarkDead();
        void ApplyInventoryUpdate(uint32_t slotIndex, uint32_t itemTemplateId, uint32_t quantity);
        void ApplyContainerSnapshot(uint32_t worldObjectId,
                                    const std::vector<SurvivalContainerSlotData>& slots);
        void ClearActiveContainer(uint32_t worldObjectId = 0);
        void ApplySurvivalStateUpdate(uint32_t playerId,
                                      int32_t currentHP,
                                      int32_t maxHP,
                                      int32_t hunger,
                                      int32_t thirst,
                                      int32_t stamina,
                                      int32_t temperature);

        // Read accessors (safe to call from main thread)
        bool IsLoaded() const { return m_Data.Loaded; }

        const LocalPlayerGameData& GetData() const { return m_Data; }

        // Convenience getters for HUD
        int32_t  GetCurrentHP()    const { return m_Data.Combat.CurrentHP; }
        int32_t  GetCurrentMP()    const { return m_Data.Combat.CurrentMP; }
        int32_t  GetTotalHP()      const { return m_Data.Combat.TotalHP; }
        int32_t  GetTotalMP()      const { return m_Data.Combat.TotalMP; }
        int32_t  GetAttack()       const { return m_Data.Combat.TotalAttack; }
        int32_t  GetDefense()      const { return m_Data.Combat.TotalDefense; }
        int32_t  GetHunger()       const { return m_Data.SurvivalVitals.Hunger; }
        int32_t  GetThirst()       const { return m_Data.SurvivalVitals.Thirst; }
        int32_t  GetStamina()      const { return m_Data.SurvivalVitals.Stamina; }
        int32_t  GetTemperature()  const { return m_Data.SurvivalVitals.Temperature; }
        float    GetEvasion()      const { return m_Data.Combat.EvasionChance; }
        uint16_t GetLevel()        const { return m_Data.Level; }
        uint64_t GetExperience()   const { return m_Data.Experience; }
        CharacterClass GetClass()  const { return m_Data.Class; }

        const StatAllocationData& GetStats() const { return m_Data.Stats; }

        void EnsureOfflineDebugData();
        void AddOfflineDebugLevels(int32_t levels);
        bool AllocateOfflineSkillPoint(int64_t skillId);
        bool AssignSkillToHotbar(int64_t skillId, int32_t pageIndex, int32_t slotIndex);
        bool SetOfflineDebugSkills(const std::vector<SkillData>& skills);

        // ── Level Progression (Total EXP model) ──

        // Set cumulative level thresholds (loaded from server level_exp data).
        // Each pair is {level, cumulativeExpRequired}.
        void SetLevelThresholds(const std::vector<std::pair<uint16_t, uint64_t>>& thresholds);

        // Add EXP to total (never reset, never subtracted). Recalculates level.
        void AddExperience(uint64_t amount);

        // EXP progress within current level (for UI bar)
        uint64_t GetExpProgressInLevel()      const;

        // EXP required to complete current level (for UI bar denominator)
        uint64_t GetExpRequiredForCurrentLevel() const;

        // Cumulative EXP needed to reach the next level
        uint64_t GetExpForNextLevel()          const;

    private:
        // Calculate level from totalExp using cached thresholds
        uint16_t CalculateLevelFromExp(uint64_t totalExp) const;

        LocalPlayerGameData m_Data;

        // Cumulative thresholds: sorted by level.
        // m_LevelThresholds[i] = {level, cumulativeExpToReachThatLevel}
        std::vector<std::pair<uint16_t, uint64_t>> m_LevelThresholds;
    };
}
