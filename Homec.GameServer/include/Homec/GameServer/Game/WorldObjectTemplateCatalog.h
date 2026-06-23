#pragma once

#include "Homec/GameServer/Game/WorldObjectRegistry.h"

#include <array>
#include <cstdint>
#include <cstddef>

namespace Homec::GameServer::Game
{
    inline constexpr uint32_t kSurvivalItemWood = 1001;
    inline constexpr uint32_t kSurvivalItemStone = 1002;
    inline constexpr uint32_t kSurvivalItemFiber = 1003;
    inline constexpr uint32_t kSurvivalItemLashing = 1004;
    inline constexpr size_t kMaxBuildCostEntries = 3;

    struct HarvestRewardDefinition
    {
        uint32_t ItemTemplateId = 0;
        const char* ItemCode = "";
        uint16_t QuantityPerHit = 0;
        uint16_t DepletedBonusQuantity = 0;
    };

    struct BuildCostDefinition
    {
        uint32_t ItemTemplateId = 0;
        const char* ItemCode = "";
        uint16_t Quantity = 0;
    };

    struct WorldObjectTemplateDefinition
    {
        uint32_t TemplateId = 0;
        const char* Code = "";
        WorldObjectType Type = WorldObjectType::Resource;
        uint32_t MaxHealth = 0;
        bool Buildable = false;
        bool Harvestable = false;
        bool Removable = false;
        HarvestRewardDefinition HarvestReward;
        std::array<BuildCostDefinition, kMaxBuildCostEntries> BuildCost = {};
    };

    const WorldObjectTemplateDefinition* FindWorldObjectTemplate(uint32_t templateId);
}
