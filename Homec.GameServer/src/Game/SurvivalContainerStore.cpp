#include "Homec/GameServer/Game/SurvivalContainerStore.h"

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
        struct ContainerEntry
        {
            uint32_t WorldObjectId = 0;
            uint32_t SlotIndex = 0;
            uint32_t ItemTemplateId = 0;
            uint32_t Quantity = 0;
        };

        std::mutex& ContainerFileMutex()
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
                error = "failed to inspect container file: " + ec.message();
                return false;
            }

            if (hadExistingFile)
            {
                std::filesystem::rename(filePath, backupPath, ec);
                if (ec)
                {
                    error = "failed to stage container backup: " + ec.message();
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
                        error = "failed to replace container file: " + replaceError +
                            "; failed to restore backup: " + restoreEc.message();
                        return false;
                    }
                }

                error = "failed to replace container file: " + replaceError;
                return false;
            }

            if (hadExistingFile)
                std::filesystem::remove(backupPath, ec);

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

        bool AddRequirement(std::vector<SurvivalContainerRequirement>& requirements,
                            uint32_t itemTemplateId,
                            uint32_t quantity,
                            std::string& error)
        {
            if (itemTemplateId == 0 || quantity == 0)
            {
                error = "invalid container requirement";
                return false;
            }

            for (auto& requirement : requirements)
            {
                if (requirement.ItemTemplateId != itemTemplateId)
                    continue;

                if (quantity > (std::numeric_limits<uint32_t>::max)() - requirement.Quantity)
                {
                    error = "container requirement quantity overflow";
                    return false;
                }

                requirement.Quantity += quantity;
                return true;
            }

            requirements.push_back(SurvivalContainerRequirement{ itemTemplateId, quantity });
            return true;
        }

        bool LoadAllEntries(const std::string& path,
                            std::vector<ContainerEntry>& entries,
                            std::string& error)
        {
            entries.clear();
            if (path.empty())
            {
                error = "container file path is empty";
                return false;
            }

            std::ifstream in(path);
            if (!in.good())
            {
                if (std::filesystem::exists(path))
                    error = "failed to open container file";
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

                ContainerEntry entry;
                entry.WorldObjectId = ToUInt32(fields[0]);
                entry.SlotIndex = ToUInt32(fields[1]);
                entry.ItemTemplateId = ToUInt32(fields[2]);
                entry.Quantity = ToUInt32(fields[3]);

                if (entry.WorldObjectId == 0 || entry.ItemTemplateId == 0 || entry.Quantity == 0)
                {
                    error = "invalid container entry at line " + std::to_string(lineNumber);
                    return false;
                }

                entries.push_back(entry);
            }

            return true;
        }

        bool SaveAllEntries(const std::string& path,
                            const std::vector<ContainerEntry>& entries,
                            std::string& error)
        {
            if (path.empty())
            {
                error = "container file path is empty";
                return false;
            }

            std::filesystem::path filePath(path);
            if (filePath.has_parent_path())
            {
                std::error_code ec;
                std::filesystem::create_directories(filePath.parent_path(), ec);
                if (ec)
                {
                    error = "failed to create container directory: " + ec.message();
                    return false;
                }
            }

            const std::string tempPath = path + ".tmp";
            {
                std::ofstream out(tempPath, std::ios::trunc);
                if (!out.good())
                {
                    error = "failed to open temp container file";
                    return false;
                }

                out << "# world_object_id|slot_index|item_template_id|quantity\n";
                for (const auto& entry : entries)
                {
                    out << entry.WorldObjectId << '|'
                        << entry.SlotIndex << '|'
                        << entry.ItemTemplateId << '|'
                        << entry.Quantity << '\n';
                }

                out.flush();
                if (!out.good())
                {
                    error = "failed while writing temp container file";
                    return false;
                }
            }

            return ReplaceWithBackup(tempPath, filePath, error);
        }
    }

    SurvivalContainerStore::SurvivalContainerStore(std::string filePath)
        : m_FilePath(std::move(filePath))
    {
    }

    SurvivalContainerLoadResult SurvivalContainerStore::LoadContainer(uint32_t worldObjectId) const
    {
        SurvivalContainerLoadResult result;
        if (worldObjectId == 0)
        {
            result.Error = "invalid world object id";
            return result;
        }

        std::lock_guard lock(ContainerFileMutex());
        std::vector<ContainerEntry> entries;
        if (!LoadAllEntries(m_FilePath, entries, result.Error))
            return result;

        for (const auto& entry : entries)
        {
            if (entry.WorldObjectId != worldObjectId)
                continue;

            result.Items.push_back(SurvivalContainerItem{
                entry.SlotIndex,
                entry.ItemTemplateId,
                entry.Quantity
            });
        }

        result.Success = true;
        return result;
    }

    SurvivalContainerMutationResult SurvivalContainerStore::AddItem(uint32_t worldObjectId,
                                                                    uint32_t itemTemplateId,
                                                                    uint32_t quantity) const
    {
        SurvivalContainerMutationResult result;
        if (worldObjectId == 0 || itemTemplateId == 0 || quantity == 0)
        {
            result.Error = "invalid container add item request";
            return result;
        }

        std::lock_guard lock(ContainerFileMutex());
        std::vector<ContainerEntry> entries;
        if (!LoadAllEntries(m_FilePath, entries, result.Error))
            return result;

        uint32_t nextSlot = 0;
        for (auto& entry : entries)
        {
            if (entry.WorldObjectId != worldObjectId)
                continue;

            nextSlot = (std::max)(nextSlot, entry.SlotIndex + 1);
            if (entry.ItemTemplateId == itemTemplateId)
            {
                if (quantity > (std::numeric_limits<uint32_t>::max)() - entry.Quantity)
                {
                    result.Error = "container stack quantity overflow";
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

        ContainerEntry entry;
        entry.WorldObjectId = worldObjectId;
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

    SurvivalContainerRemoveResult SurvivalContainerStore::RemoveItems(
        uint32_t worldObjectId,
        const std::vector<SurvivalContainerRequirement>& requirements) const
    {
        SurvivalContainerRemoveResult result;
        if (worldObjectId == 0 || requirements.empty())
        {
            result.Error = "invalid container remove item request";
            return result;
        }

        std::lock_guard lock(ContainerFileMutex());
        std::vector<SurvivalContainerRequirement> normalized;
        for (const auto& requirement : requirements)
        {
            if (!AddRequirement(normalized,
                                requirement.ItemTemplateId,
                                requirement.Quantity,
                                result.Error))
                return result;
        }

        std::vector<ContainerEntry> entries;
        if (!LoadAllEntries(m_FilePath, entries, result.Error))
            return result;

        for (const auto& requirement : normalized)
        {
            uint32_t available = 0;
            for (const auto& entry : entries)
            {
                if (entry.WorldObjectId != worldObjectId ||
                    entry.ItemTemplateId != requirement.ItemTemplateId)
                    continue;

                if (entry.Quantity > (std::numeric_limits<uint32_t>::max)() - available)
                    available = (std::numeric_limits<uint32_t>::max)();
                else
                    available += entry.Quantity;
            }

            if (available < requirement.Quantity)
            {
                result.Error = "insufficient container item itemTemplateId=" +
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

                if (entry.WorldObjectId != worldObjectId ||
                    entry.ItemTemplateId != requirement.ItemTemplateId)
                    continue;

                const uint32_t removed = (std::min)(entry.Quantity, remaining);
                entry.Quantity -= removed;
                remaining -= removed;
                ++result.AffectedRows;

                result.UpdatedItems.push_back(SurvivalContainerItem{
                    entry.SlotIndex,
                    entry.Quantity == 0 ? 0 : entry.ItemTemplateId,
                    entry.Quantity
                });
            }
        }

        entries.erase(
            std::remove_if(entries.begin(), entries.end(),
                [](const ContainerEntry& entry)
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
