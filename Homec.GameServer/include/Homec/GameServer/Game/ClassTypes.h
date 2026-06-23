#pragma once
#include <cstdint>
#include <string>

namespace Homec::GameServer::Game
{
    // Character class types matching DB class_type column.
    enum class ClassType : uint8_t
    {
        Warrior = 0,
        Hunter  = 1,
        Priest  = 2,
        Mage    = 3
    };

    // Base HP follows the MMO balance document. Base MP keeps the existing
    // server-side progression until an MP balance table is defined.
    struct ClassBaseStats
    {
        int32_t BaseHP;
        int32_t BaseMP;
    };

    inline ClassBaseStats GetClassBaseStats(ClassType classType)
    {
        switch (classType)
        {
        case ClassType::Warrior: return { 136, 124 };
        case ClassType::Hunter:  return { 120, 116 };
        case ClassType::Priest:  return { 110, 136 };
        case ClassType::Mage:    return { 90, 148 };
        default:                 return { 136, 124 };
        }
    }

    inline const char* ClassTypeToString(ClassType ct)
    {
        switch (ct)
        {
        case ClassType::Warrior: return "Warrior";
        case ClassType::Hunter:  return "Hunter";
        case ClassType::Priest:  return "Priest";
        case ClassType::Mage:    return "Mage";
        default:                 return "Unknown";
        }
    }
}
