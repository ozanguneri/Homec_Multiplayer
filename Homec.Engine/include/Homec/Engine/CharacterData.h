#pragma once

#include <string>
#include <vector>
#include <array>
#include <cstdint>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Engine
{
    // ==================== Character Class ====================

    enum class CharacterClass : uint8_t
    {
        Warrior = 0,
        Hunter  = 1,
        Priest  = 2,
        Mage    = 3,
        Count
    };

    inline const wchar_t* CharacterClassName(CharacterClass c)
    {
        switch (c)
        {
        case CharacterClass::Warrior: return L"Warrior";
        case CharacterClass::Hunter:  return L"Hunter";
        case CharacterClass::Priest:  return L"Priest";
        case CharacterClass::Mage:    return L"Mage";
        default:                      return L"Unknown";
        }
    }

    // ==================== Equipment Slot ====================

    enum class EquipmentSlot : uint8_t
    {
        MainHand = 0,
        OffHand  = 1,
        Head     = 2,
        Chest    = 3,
        Legs     = 4,
        Hands    = 5,
        Feet     = 6,
        Ring     = 7,
        Necklace = 8,
        Count
    };

    inline const wchar_t* EquipmentSlotName(EquipmentSlot s)
    {
        switch (s)
        {
        case EquipmentSlot::MainHand: return L"Main Hand";
        case EquipmentSlot::OffHand:  return L"Off Hand";
        case EquipmentSlot::Head:     return L"Head";
        case EquipmentSlot::Chest:    return L"Chest";
        case EquipmentSlot::Legs:     return L"Legs";
        case EquipmentSlot::Hands:    return L"Hands";
        case EquipmentSlot::Feet:     return L"Feet";
        case EquipmentSlot::Ring:     return L"Ring";
        case EquipmentSlot::Necklace: return L"Necklace";
        default:                      return L"Unknown";
        }
    }

    static constexpr int EQUIP_SLOT_COUNT = static_cast<int>(EquipmentSlot::Count);

    inline bool IsVisibleCharacterSlot(EquipmentSlot s)
    {
        return s == EquipmentSlot::Head ||
               s == EquipmentSlot::Chest ||
               s == EquipmentSlot::Legs ||
               s == EquipmentSlot::Hands ||
               s == EquipmentSlot::Feet;
    }

    inline bool IsWeaponSlot(EquipmentSlot s)
    {
        return s == EquipmentSlot::MainHand || s == EquipmentSlot::OffHand;
    }

    // ==================== Equipment Item ====================

    struct EquipmentItem
    {
        int           id   = 0;
        std::string   name;
        EquipmentSlot slot = EquipmentSlot::Head;
        std::string   meshFile;   // path relative to assets/models/
    };

    // ==================== Character Appearance ====================

    struct CharacterAppearance
    {
        int hairStyle = 0;   // index into available hair meshes
        int hairColor = 0;   // index into color palette

        // Mesh file for each equipment slot (empty = none equipped)
        std::array<std::string, EQUIP_SLOT_COUNT> slotMeshes = {};
    };

    // ==================== Character Info ====================

    struct HOMEC_ENGINE_API CharacterInfo
    {
        int              characterId = 0;
        std::wstring     name;
        CharacterClass   charClass   = CharacterClass::Warrior;
        int              level       = 1;
        std::string      mapId;
        CharacterAppearance appearance;
    };

    // ==================== Limits ====================

    static constexpr int MAX_CHARACTERS_PER_SERVER = 3;
    static constexpr int SKILL_TREE_COUNT = 5;
    static constexpr uint32_t SKILL_TREE_POINT_REQUEST_BASE = 0xFFFFFF00u;

    inline bool IsSkillTreePointRequestId(int64_t skillId)
    {
        return skillId >= static_cast<int64_t>(SKILL_TREE_POINT_REQUEST_BASE) &&
            skillId < static_cast<int64_t>(SKILL_TREE_POINT_REQUEST_BASE + SKILL_TREE_COUNT);
    }

    inline int SkillTreeFromPointRequestId(int64_t skillId)
    {
        return IsSkillTreePointRequestId(skillId)
            ? static_cast<int>(skillId - static_cast<int64_t>(SKILL_TREE_POINT_REQUEST_BASE))
            : -1;
    }

    inline uint32_t MakeSkillTreePointRequestId(int skillTreeType)
    {
        return SKILL_TREE_POINT_REQUEST_BASE + static_cast<uint32_t>(skillTreeType);
    }

    // ==================== MMO Game Data (client-side) ====================

    struct StatAllocationData
    {
        int32_t StatPoints = 0;
        int32_t SkillPoints = 0;
        int32_t HPPoints   = 0;
        int32_t MPPoints   = 0;
        int32_t STR        = 0;
        int32_t DEX        = 0;
        int32_t INT        = 0;
    };

    struct CombatStatsData
    {
        int32_t CurrentHP    = 0;
        int32_t CurrentMP    = 0;
        int32_t TotalHP      = 0;
        int32_t TotalMP      = 0;
        int32_t TotalAttack  = 0;
        int32_t TotalDefense = 0;
        float   EvasionChance = 0.0f;
    };

    struct EquippedItemData
    {
        int64_t ItemId       = 0;
        int32_t WeaponDamage = 0;
        int32_t Defense      = 0;
        uint8_t SlotType     = 0;
        std::string ItemName;
        std::string VisualModelPath;
    };

    struct PassiveData
    {
        int64_t PassiveId       = 0;
        float   AttackPercent   = 0.0f;
        float   DefensePercent  = 0.0f;
        float   EvasionPercent  = 0.0f;
    };

    struct SkillData
    {
        int64_t SkillId       = 0;
        std::string Code;
        std::string Name;
        int32_t ClassType     = 0;
        int32_t SkillTreeType = 0;
        int32_t BaseDamage    = 0;
        float   DamagePercent = 0.0f;
        float   Cooldown      = 0.0f;
        float   CastRange     = 1.5f;
        int32_t RequiredLevel = 1;
        int32_t SkillPointsRequired = 0;
        int32_t AllocatedPoints = 0;
        std::string AnimationPath;
        std::string IconPath;
        int32_t EffectType = 0;
        float   EffectChance = 0.0f;
        int32_t EffectBaseDamage = 0;
        float   EffectDamagePercent = 0.0f;
        float   EffectDuration = 0.0f;
        float   EffectTickInterval = 1.0f;
        int32_t HotbarPage = -1;
        int32_t HotbarSlot = -1;
    };

    struct SurvivalInventorySlotData
    {
        uint32_t SlotIndex = 0;
        uint32_t ItemTemplateId = 0;
        uint32_t Quantity = 0;
    };

    struct SurvivalContainerSlotData
    {
        uint32_t SlotIndex = 0;
        uint32_t ItemTemplateId = 0;
        uint32_t Quantity = 0;
    };

    struct SurvivalContainerData
    {
        uint32_t WorldObjectId = 0;
        std::vector<SurvivalContainerSlotData> Slots;
    };

    struct SurvivalVitalsData
    {
        int32_t Hunger = 100;
        int32_t Thirst = 100;
        int32_t Stamina = 100;
        int32_t Temperature = 20;
    };

    inline const wchar_t* SurvivalItemName(uint32_t itemTemplateId)
    {
        switch (itemTemplateId)
        {
        case 1001: return L"Wood";
        case 1002: return L"Stone";
        case 1003: return L"Fiber";
        case 1004: return L"Lashing";
        default:   return L"Unknown";
        }
    }

    struct LocalPlayerGameData
    {
        bool Loaded = false;

        CharacterClass  Class      = CharacterClass::Warrior;
        uint16_t        Level      = 1;
        uint64_t        Experience = 0;  // Total EXP (never reset)

        CombatStatsData     Combat;
        StatAllocationData  Stats;

        float PosX = 0.0f;
        float PosY = 0.0f;
        float PosZ = 0.0f;
        std::string MapName;

        std::vector<EquippedItemData> Equipment;
        std::vector<PassiveData>      Passives;
        std::vector<SkillData>        Skills;
        std::vector<SurvivalInventorySlotData> SurvivalInventory;
        SurvivalContainerData ActiveContainer;
        SurvivalVitalsData SurvivalVitals;
    };
}
