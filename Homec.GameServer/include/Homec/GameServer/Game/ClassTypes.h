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

    // Base HP/MP per class (before stat allocation).
    struct ClassBaseStats
    {
        int32_t BaseHP;
        int32_t BaseMP;
    };

    inline ClassBaseStats GetClassBaseStats(ClassType classType)
    {
        switch (classType)
        {
        case ClassType::Warrior: return { 148, 124 };
        case ClassType::Hunter:  return { 136, 116 };
        case ClassType::Priest:  return { 124, 136 };
        case ClassType::Mage:    return { 116, 148 };
        default:                 return { 148, 124 };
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
