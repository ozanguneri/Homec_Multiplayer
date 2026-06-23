#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Homec::GameServer::Game
{
    struct SurvivalContainerItem
    {
        uint32_t SlotIndex = 0;
        uint32_t ItemTemplateId = 0;
        uint32_t Quantity = 0;
    };

    struct SurvivalContainerRequirement
    {
        uint32_t ItemTemplateId = 0;
        uint32_t Quantity = 0;
    };

    struct SurvivalContainerLoadResult
    {
        bool Success = false;
        std::string Error;
        std::vector<SurvivalContainerItem> Items;
    };

    struct SurvivalContainerMutationResult
    {
        bool Success = false;
        std::string Error;
        uint32_t SlotIndex = 0;
        uint32_t NewQuantity = 0;
        uint32_t AffectedRows = 0;
    };

    struct SurvivalContainerRemoveResult
    {
        bool Success = false;
        std::string Error;
        std::vector<SurvivalContainerItem> UpdatedItems;
        uint32_t AffectedRows = 0;
    };

    class SurvivalContainerStore
    {
    public:
        explicit SurvivalContainerStore(std::string filePath);

        SurvivalContainerLoadResult LoadContainer(uint32_t worldObjectId) const;
        SurvivalContainerMutationResult AddItem(uint32_t worldObjectId,
                                                uint32_t itemTemplateId,
                                                uint32_t quantity) const;
        SurvivalContainerRemoveResult RemoveItems(
            uint32_t worldObjectId,
            const std::vector<SurvivalContainerRequirement>& requirements) const;

    private:
        std::string m_FilePath;
    };
}
