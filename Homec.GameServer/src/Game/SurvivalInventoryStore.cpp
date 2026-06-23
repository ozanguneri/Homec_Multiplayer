#include "Homec/GameServer/Game/SurvivalInventoryStore.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <sstream>
#include <utility>
#include <vector>

namespace Homec::GameServer::Game
{
    namespace
    {
        struct InventoryEntry
        {
            uint32_t PlayerId = 0;
            uint32_t SlotIndex = 0;
            uint32_t ItemTemplateId = 0;
            uint32_t Quantity = 0;
        };

        std::mutex& InventoryFileMutex()
        {
            static std::mutex mutex;
            return mutex;
        }

        bool ReplaceWithBackup(const std::filesystem::path& tempPath,
                               const std::filesystem::path& filePath,
                               std::string& error)
        {
            std::error_code ec;
            const std::filesystem::path backupPath = filePath.string() + ".bak";

            std::filesystem::remove(backupPath, ec);
            ec.clear();

            const bool hadExistingFile = std::filesystem::exists(filePath, ec);
            if (ec)
            {
                error = "failed to inspect inventory file: " + ec.message();
                return false;
            }

            if (hadExistingFile)
            {
                std::filesystem::rename(filePath, backupPath, ec);
                if (ec)
                {
                    error = "failed to stage inventory backup: " + ec.message();
                    return false;
                }
            }

            std::filesystem::rename(tempPath, filePath, ec);
            if (ec)
            {
                const std::string replaceError = ec.message();
                if (hadExistingFile)
                {
                    std::error_code restoreEc;
                    std::filesystem::rename(backupPath, filePath, restoreEc);
                    if (restoreEc)
                    {
                        error = "failed to replace inventory file: " + replaceError +
                            "; failed to restore backup: " + restoreEc.message();
                        return false;
                    }
                }

                error = "failed to replace inventory file: " + replaceError;
                return false;
            }

            if (hadExistingFile)
            {
                std::filesystem::remove(backupPath, ec);
            }

            return true;
        }

        std::vector<std::string> SplitLine(const std::string& line)
        {
            std::vector<std::string> fields;
            std::stringstream ss(line);
            std::string field;
            while (std::getline(ss, field, '|'))
                fields.push_back(field);
            return fields;
        }

        uint32_t ToUInt32(const std::string& value)
        {
            try
            {
                return static_cast<uint32_t>(std::stoul(value));
            }
            catch (...)
            {
                return 0;
            }
        }

        bool AddRequirement(std::vector<SurvivalInventoryRequirement>& requirements,
                            uint32_t itemTemplateId,
                            uint32_t quantity,
                            std::string& error)
        {
            if (itemTemplateId == 0 || quantity == 0)
            {
                error = "invalid inventory requirement";
                return false;
            }

            for (auto& requirement : requirements)
            {
                if (requirement.ItemTemplateId != itemTemplateId)
                    continue;

                if (quantity > (std::numeric_limits<uint32_t>::max)() - requirement.Quantity)
                {
                    error = "inventory requirement quantity overflow";
                    return false;
                }

                requirement.Quantity += quantity;
                return true;
            }

            requirements.push_back(SurvivalInventoryRequirement{ itemTemplateId, quantity });
            return true;
        }

        bool LoadAllEntries(const std::string& path,
                            std::vector<InventoryEntry>& entries,
                            std::string& error)
        {
            entries.clear();
            if (path.empty())
            {
                error = "inventory file path is empty";
                return false;
            }

            std::ifstream in(path);
            if (!in.good())
            {
                if (std::filesystem::exists(path))
                    error = "failed to open inventory file";
                return !std::filesystem::exists(path);
            }

            std::string line;
            size_t lineNumber = 0;
            while (std::getline(in, line))
            {
                ++lineNumber;
                if (line.empty() || line[0] == '#')
                    continue;

                auto fields = SplitLine(line);
                if (fields.size() != 4)
                {
                    error = "invalid field count at line " + std::to_string(lineNumber);
                    return false;
                }

                InventoryEntry entry;
                entry.PlayerId = ToUInt32(fields[0]);
                entry.SlotIndex = ToUInt32(fields[1]);
                entry.ItemTemplateId = ToUInt32(fields[2]);
                entry.Quantity = ToUInt32(fields[3]);

                if (entry.PlayerId == 0 || entry.ItemTemplateId == 0 || entry.Quantity == 0)
                {
                    error = "invalid inventory entry at line " + std::to_string(lineNumber);
                    return false;
                }

                entries.push_back(entry);
            }

            return true;
        }

        bool SaveAllEntries(const std::string& path,
                            const std::vector<InventoryEntry>& entries,
                            std::string& error)
        {
            if (path.empty())
            {
                error = "inventory file path is empty";
                return false;
            }

            std::filesystem::path filePath(path);
            if (filePath.has_parent_path())
            {
                std::error_code ec;
                std::filesystem::create_directories(filePath.parent_path(), ec);
                if (ec)
                {
                    error = "failed to create inventory directory: " + ec.message();
                    return false;
                }
            }

            const std::string tempPath = path + ".tmp";
            {
                std::ofstream out(tempPath, std::ios::trunc);
                if (!out.good())
                {
                    error = "failed to open temp inventory file";
                    return false;
                }

                out << "# player_id|slot_index|item_template_id|quantity\n";
                for (const auto& entry : entries)
                {
                    out << entry.PlayerId << '|'
                        << entry.SlotIndex << '|'
                        << entry.ItemTemplateId << '|'
                        << entry.Quantity << '\n';
                }

                out.flush();
                if (!out.good())
                {
                    error = "failed while writing temp inventory file";
                    return false;
                }
            }

            if (!ReplaceWithBackup(tempPath, filePath, error))
                return false;

            return true;
        }
    }

    SurvivalInventoryStore::SurvivalInventoryStore(std::string filePath)
        : m_FilePath(std::move(filePath))
    {
    }

    SurvivalInventoryLoadResult SurvivalInventoryStore::LoadPlayerInventory(uint32_t playerId) const
    {
        SurvivalInventoryLoadResult result;
        if (playerId == 0)
        {
            result.Error = "invalid player id";
            return result;
        }

        std::lock_guard lock(InventoryFileMutex());
        std::vector<InventoryEntry> entries;
        if (!LoadAllEntries(m_FilePath, entries, result.Error))
            return result;

        for (const auto& entry : entries)
        {
            if (entry.PlayerId != playerId)
                continue;

            result.Items.push_back(SurvivalInventoryItem{
                entry.SlotIndex,
                entry.ItemTemplateId,
                entry.Quantity
            });
        }

        result.Success = true;
        return result;
    }

    SurvivalInventoryMutationResult SurvivalInventoryStore::AddItem(uint32_t playerId,
                                                                    uint32_t itemTemplateId,
                                                                    uint32_t quantity) const
    {
        SurvivalInventoryMutationResult result;
        if (playerId == 0 || itemTemplateId == 0 || quantity == 0)
        {
            result.Error = "invalid add item request";
            return result;
        }

        std::lock_guard lock(InventoryFileMutex());
        std::vector<InventoryEntry> entries;
        if (!LoadAllEntries(m_FilePath, entries, result.Error))
            return result;

        uint32_t nextSlot = 0;
        for (auto& entry : entries)
        {
            if (entry.PlayerId != playerId)
                continue;

            nextSlot = (std::max)(nextSlot, entry.SlotIndex + 1);
            if (entry.ItemTemplateId == itemTemplateId)
            {
                if (quantity > (std::numeric_limits<uint32_t>::max)() - entry.Quantity)
                {
                    result.Error = "inventory stack quantity overflow";
                    return result;
                }

                entry.Quantity += quantity;
                result.SlotIndex = entry.SlotIndex;
                result.NewQuantity = entry.Quantity;
                result.AffectedRows = 1;

                if (!SaveAllEntries(m_FilePath, entries, result.Error))
                    return result;

                result.Success = true;
                return result;
            }
        }

        InventoryEntry entry;
        entry.PlayerId = playerId;
        entry.SlotIndex = nextSlot;
        entry.ItemTemplateId = itemTemplateId;
        entry.Quantity = quantity;
        entries.push_back(entry);

        if (!SaveAllEntries(m_FilePath, entries, result.Error))
            return result;

        result.Success = true;
        result.SlotIndex = entry.SlotIndex;
        result.NewQuantity = entry.Quantity;
        result.AffectedRows = 1;
        return result;
    }

    SurvivalInventoryConsumeResult SurvivalInventoryStore::ConsumeItems(
        uint32_t playerId,
        const std::vector<SurvivalInventoryRequirement>& requirements) const
    {
        SurvivalInventoryConsumeResult result;
        if (playerId == 0 || requirements.empty())
        {
            result.Error = "invalid consume item request";
            return result;
        }

        std::lock_guard lock(InventoryFileMutex());
        std::vector<SurvivalInventoryRequirement> normalized;
        for (const auto& requirement : requirements)
        {
            if (!AddRequirement(normalized,
                                requirement.ItemTemplateId,
                                requirement.Quantity,
                                result.Error))
                return result;
        }

        std::vector<InventoryEntry> entries;
        if (!LoadAllEntries(m_FilePath, entries, result.Error))
            return result;

        for (const auto& requirement : normalized)
        {
            uint32_t available = 0;
            for (const auto& entry : entries)
            {
                if (entry.PlayerId != playerId ||
                    entry.ItemTemplateId != requirement.ItemTemplateId)
                    continue;

                if (entry.Quantity > (std::numeric_limits<uint32_t>::max)() - available)
                    available = (std::numeric_limits<uint32_t>::max)();
                else
                    available += entry.Quantity;
            }

            if (available < requirement.Quantity)
            {
                result.Error = "insufficient inventory item itemTemplateId=" +
                    std::to_string(requirement.ItemTemplateId);
                return result;
            }
        }

        for (const auto& requirement : normalized)
        {
            uint32_t remaining = requirement.Quantity;
            for (auto& entry : entries)
            {
                if (remaining == 0)
                    break;

                if (entry.PlayerId != playerId ||
                    entry.ItemTemplateId != requirement.ItemTemplateId)
                    continue;

                const uint32_t consumed = (std::min)(entry.Quantity, remaining);
                entry.Quantity -= consumed;
                remaining -= consumed;
                ++result.AffectedRows;

                result.UpdatedItems.push_back(SurvivalInventoryItem{
                    entry.SlotIndex,
                    entry.Quantity == 0 ? 0 : entry.ItemTemplateId,
                    entry.Quantity
                });
            }
        }

        entries.erase(
            std::remove_if(entries.begin(), entries.end(),
                [](const InventoryEntry& entry)
                {
                    return entry.Quantity == 0;
                }),
            entries.end());

        if (!SaveAllEntries(m_FilePath, entries, result.Error))
            return result;

        result.Success = true;
        return result;
    }
}
