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
        Head   = 0,
        Chest  = 1,
        Legs   = 2,
        Hands  = 3,
        Feet   = 4,
        Weapon = 5,
        Count
    };

    inline const wchar_t* EquipmentSlotName(EquipmentSlot s)
    {
        switch (s)
        {
        case EquipmentSlot::Head:   return L"Head";
        case EquipmentSlot::Chest:  return L"Chest";
        case EquipmentSlot::Legs:   return L"Legs";
        case EquipmentSlot::Hands:  return L"Hands";
        case EquipmentSlot::Feet:   return L"Feet";
        case EquipmentSlot::Weapon: return L"Weapon";
        default:                    return L"Unknown";
        }
    }

    static constexpr int EQUIP_SLOT_COUNT = static_cast<int>(EquipmentSlot::Count);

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

    // ==================== MMO Game Data (client-side) ====================

    struct StatAllocationData
    {
        int32_t StatPoints = 0;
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
        int32_t BaseDamage    = 0;
        float   DamagePercent = 0.0f;
        float   Cooldown      = 0.0f;
    };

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
    };
}
