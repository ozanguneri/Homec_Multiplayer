#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Homec::GameServer::Game
{
    struct SurvivalInventoryItem
    {
        uint32_t SlotIndex = 0;
        uint32_t ItemTemplateId = 0;
        uint32_t Quantity = 0;
    };

    struct SurvivalInventoryRequirement
    {
        uint32_t ItemTemplateId = 0;
        uint32_t Quantity = 0;
    };

    struct SurvivalInventoryLoadResult
    {
        bool Success = false;
        std::string Error;
        std::vector<SurvivalInventoryItem> Items;
    };

    struct SurvivalInventoryMutationResult
    {
        bool Success = false;
        std::string Error;
        uint32_t SlotIndex = 0;
        uint32_t NewQuantity = 0;
        uint32_t AffectedRows = 0;
    };

    struct SurvivalInventoryConsumeResult
    {
        bool Success = false;
        std::string Error;
        std::vector<SurvivalInventoryItem> UpdatedItems;
        uint32_t AffectedRows = 0;
    };

    class SurvivalInventoryStore
    {
    public:
        explicit SurvivalInventoryStore(std::string filePath);

        SurvivalInventoryLoadResult LoadPlayerInventory(uint32_t playerId) const;
        SurvivalInventoryMutationResult AddItem(uint32_t playerId,
                                                uint32_t itemTemplateId,
                                                uint32_t quantity) const;
        SurvivalInventoryConsumeResult ConsumeItems(
            uint32_t playerId,
            const std::vector<SurvivalInventoryRequirement>& requirements) const;

    private:
        std::string m_FilePath;
    };
}
