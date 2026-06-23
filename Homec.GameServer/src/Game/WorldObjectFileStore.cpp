#include "Homec/GameServer/Game/WorldObjectFileStore.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace Homec::GameServer::Game
{
    namespace
    {
        constexpr const char* kHeader =
            "# Homec survival world objects v1\n"
            "# object_id|template_id|type|state|world_id|map_name|pos_x|pos_y|pos_z|rot_x|rot_y|rot_z|current_health|max_health|owner_player_id|metadata_json\n";

        std::mutex& WorldObjectFileMutex()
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
                error = "failed to inspect world object save file: " + ec.message();
                return false;
            }

            if (hadExistingFile)
            {
                std::filesystem::rename(filePath, backupPath, ec);
                if (ec)
                {
                    error = "failed to stage world object save backup: " + ec.message();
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
                        error = "failed to replace world object save file: " + replaceError +
                            "; failed to restore backup: " + restoreEc.message();
                        return false;
                    }
                }

                error = "failed to replace world object save file: " + replaceError;
                return false;
            }

            if (hadExistingFile)
            {
                std::filesystem::remove(backupPath, ec);
            }

            return true;
        }

        const char* ToTextType(WorldObjectType type)
        {
            switch (type)
            {
            case WorldObjectType::Resource: return "resource";
            case WorldObjectType::PlacedBuilding: return "placed_building";
            case WorldObjectType::Container: return "container";
            default: return "resource";
            }
        }

        const char* ToTextState(WorldObjectState state)
        {
            switch (state)
            {
            case WorldObjectState::Active: return "active";
            case WorldObjectState::Depleted: return "depleted";
            case WorldObjectState::Destroyed: return "destroyed";
            case WorldObjectState::Removed: return "removed";
            default: return "active";
            }
        }

        WorldObjectType ParseType(const std::string& value)
        {
            if (value == "resource") return WorldObjectType::Resource;
            if (value == "placed_building") return WorldObjectType::PlacedBuilding;
            if (value == "container") return WorldObjectType::Container;
            throw std::runtime_error("unknown world object type: " + value);
        }

        WorldObjectState ParseState(const std::string& value)
        {
            if (value == "active") return WorldObjectState::Active;
            if (value == "depleted") return WorldObjectState::Depleted;
            if (value == "destroyed") return WorldObjectState::Destroyed;
            if (value == "removed") return WorldObjectState::Removed;
            throw std::runtime_error("unknown world object state: " + value);
        }

        uint32_t ToU32(const std::string& value, uint32_t fallback = 0)
        {
            if (value.empty())
                return fallback;

            const auto parsed = std::stoull(value);
            return parsed > 0xFFFFFFFFull ? fallback : static_cast<uint32_t>(parsed);
        }

        float ToFloat(const std::string& value, float fallback = 0.0f)
        {
            if (value.empty())
                return fallback;
            return std::stof(value);
        }

        std::string EscapeField(const std::string& value)
        {
            std::string escaped;
            escaped.reserve(value.size());
            for (char ch : value)
            {
                switch (ch)
                {
                case '\\': escaped += "\\\\"; break;
                case '|': escaped += "\\p"; break;
                case '\n': escaped += "\\n"; break;
                case '\r': escaped += "\\r"; break;
                default: escaped += ch; break;
                }
            }
            return escaped;
        }

        std::string UnescapeField(const std::string& value)
        {
            std::string unescaped;
            unescaped.reserve(value.size());
            bool escaping = false;

            for (char ch : value)
            {
                if (!escaping)
                {
                    if (ch == '\\')
                    {
                        escaping = true;
                    }
                    else
                    {
                        unescaped += ch;
                    }
                    continue;
                }

                switch (ch)
                {
                case '\\': unescaped += '\\'; break;
                case 'p': unescaped += '|'; break;
                case 'n': unescaped += '\n'; break;
                case 'r': unescaped += '\r'; break;
                default: unescaped += ch; break;
                }
                escaping = false;
            }

            if (escaping)
                unescaped += '\\';

            return unescaped;
        }

        std::vector<std::string> SplitEscaped(const std::string& line)
        {
            std::vector<std::string> fields;
            std::string current;
            bool escaping = false;

            for (char ch : line)
            {
                if (!escaping && ch == '|')
                {
                    fields.push_back(UnescapeField(current));
                    current.clear();
                    continue;
                }

                current += ch;
                escaping = (!escaping && ch == '\\');
                if (escaping)
                    continue;
                escaping = false;
            }

            fields.push_back(UnescapeField(current));
            return fields;
        }

        WorldObject ParseObject(const std::vector<std::string>& fields)
        {
            if (fields.size() < 16)
                throw std::runtime_error("world object row has fewer fields than expected");

            WorldObject object;
            object.ObjectId = ToU32(fields[0]);
            object.TemplateId = ToU32(fields[1]);
            object.Type = ParseType(fields[2]);
            object.State = ParseState(fields[3]);
            object.WorldId = fields[4];
            object.MapName = fields[5];
            object.Transform.PosX = ToFloat(fields[6]);
            object.Transform.PosY = ToFloat(fields[7]);
            object.Transform.PosZ = ToFloat(fields[8]);
            object.Transform.RotX = ToFloat(fields[9]);
            object.Transform.RotY = ToFloat(fields[10]);
            object.Transform.RotZ = ToFloat(fields[11]);
            object.CurrentHealth = ToU32(fields[12]);
            object.MaxHealth = (std::max)(1u, ToU32(fields[13], 1));
            object.CurrentHealth = (std::min)(object.CurrentHealth, object.MaxHealth);
            object.OwnerPlayerId = ToU32(fields[14]);
            object.MetadataJson = fields[15].empty() ? "{}" : fields[15];
            return object;
        }

        std::string SerializeObject(const WorldObject& object)
        {
            const uint32_t maxHealth = (std::max)(1u, object.MaxHealth);
            const uint32_t currentHealth = (std::min)(object.CurrentHealth, maxHealth);
            const std::string metadata = object.MetadataJson.empty() ? "{}" : object.MetadataJson;

            std::ostringstream line;
            line << object.ObjectId << '|'
                 << object.TemplateId << '|'
                 << ToTextType(object.Type) << '|'
                 << ToTextState(object.State) << '|'
                 << EscapeField(object.WorldId) << '|'
                 << EscapeField(object.MapName) << '|'
                 << object.Transform.PosX << '|'
                 << object.Transform.PosY << '|'
                 << object.Transform.PosZ << '|'
                 << object.Transform.RotX << '|'
                 << object.Transform.RotY << '|'
                 << object.Transform.RotZ << '|'
                 << currentHealth << '|'
                 << maxHealth << '|'
                 << object.OwnerPlayerId << '|'
                 << EscapeField(metadata);
            return line.str();
        }

        WorldObjectPersistenceResult ValidateForWrite(const WorldObject& object)
        {
            WorldObjectPersistenceResult result;
            if (object.ObjectId == 0)
                result.Error = "object id must be non-zero for file persistence";
            else if (object.TemplateId == 0)
                result.Error = "template id must be non-zero for file persistence";
            else if (object.WorldId.empty())
                result.Error = "world id must be non-empty for file persistence";
            else if (object.MapName.empty())
                result.Error = "map name must be non-empty for file persistence";
            else
                result.Success = true;
            return result;
        }

        bool LoadAllObjects(const std::string& path, std::vector<WorldObject>& objects, std::string& error)
        {
            objects.clear();

            if (path.empty())
            {
                error = "world object save path is empty";
                return false;
            }

            std::ifstream input(path);
            if (!input.is_open())
                return true;

            std::string line;
            size_t lineNumber = 0;
            try
            {
                while (std::getline(input, line))
                {
                    ++lineNumber;
                    if (line.empty() || line[0] == '#')
                        continue;

                    objects.push_back(ParseObject(SplitEscaped(line)));
                }
            }
            catch (const std::exception& ex)
            {
                error = "failed to parse " + path + " line " +
                    std::to_string(lineNumber) + ": " + ex.what();
                objects.clear();
                return false;
            }

            return true;
        }

        bool WriteAllObjects(const std::string& path,
                             const std::vector<WorldObject>& objects,
                             std::string& error)
        {
            if (path.empty())
            {
                error = "world object save path is empty";
                return false;
            }

            const std::filesystem::path filePath(path);
            std::error_code ec;
            if (filePath.has_parent_path())
            {
                std::filesystem::create_directories(filePath.parent_path(), ec);
                if (ec)
                {
                    error = "failed to create save directory: " + ec.message();
                    return false;
                }
            }

            const std::filesystem::path tempPath = filePath.string() + ".tmp";
            {
                std::ofstream output(tempPath, std::ios::trunc);
                if (!output.is_open())
                {
                    error = "failed to open world object save temp file";
                    return false;
                }

                output << kHeader;
                for (const auto& object : objects)
                    output << SerializeObject(object) << '\n';

                output.flush();
                if (!output.good())
                {
                    error = "failed while writing world object save file";
                    return false;
                }
            }

            if (!ReplaceWithBackup(tempPath, filePath, error))
                return false;

            return true;
        }
    }

    WorldObjectFileStore::WorldObjectFileStore(std::string filePath)
        : m_FilePath(std::move(filePath))
    {
    }

    WorldObjectLoadResult WorldObjectFileStore::LoadByWorldMap(const std::string& worldId,
                                                               const std::string& mapName) const
    {
        WorldObjectLoadResult result;
        std::lock_guard lock(WorldObjectFileMutex());
        std::vector<WorldObject> objects;
        if (!LoadAllObjects(m_FilePath, objects, result.Error))
            return result;

        for (const auto& object : objects)
        {
            if (object.WorldId == worldId && object.MapName == mapName)
                result.Objects.push_back(object);
        }

        result.Success = true;
        return result;
    }

    WorldObjectPersistenceResult WorldObjectFileStore::LoadIntoRegistry(
        const std::string& worldId,
        const std::string& mapName,
        WorldObjectRegistry& registry) const
    {
        WorldObjectPersistenceResult persisted;
        auto load = LoadByWorldMap(worldId, mapName);
        if (!load.Success)
        {
            persisted.Error = load.Error;
            return persisted;
        }

        try
        {
            for (const auto& object : load.Objects)
                registry.AddOrUpdate(object);
        }
        catch (const std::exception& ex)
        {
            persisted.Error = ex.what();
            return persisted;
        }

        persisted.Success = true;
        persisted.AffectedRows = load.Objects.size();
        return persisted;
    }

    WorldObjectPersistenceResult WorldObjectFileStore::Upsert(const WorldObject& object) const
    {
        auto persisted = ValidateForWrite(object);
        if (!persisted.Success)
            return persisted;

        std::lock_guard lock(WorldObjectFileMutex());
        std::vector<WorldObject> objects;
        if (!LoadAllObjects(m_FilePath, objects, persisted.Error))
        {
            persisted.Success = false;
            return persisted;
        }

        bool replaced = false;
        for (auto& existing : objects)
        {
            if (existing.ObjectId == object.ObjectId)
            {
                existing = object;
                replaced = true;
                break;
            }
        }

        if (!replaced)
            objects.push_back(object);

        if (!WriteAllObjects(m_FilePath, objects, persisted.Error))
        {
            persisted.Success = false;
            return persisted;
        }

        persisted.Success = true;
        persisted.AffectedRows = 1;
        persisted.Error.clear();
        return persisted;
    }

    WorldObjectPersistenceResult WorldObjectFileStore::MarkRemoved(uint32_t objectId) const
    {
        WorldObjectPersistenceResult persisted;
        if (objectId == 0)
        {
            persisted.Error = "object id must be non-zero for file remove";
            return persisted;
        }

        std::lock_guard lock(WorldObjectFileMutex());
        std::vector<WorldObject> objects;
        if (!LoadAllObjects(m_FilePath, objects, persisted.Error))
            return persisted;

        bool found = false;
        for (auto& object : objects)
        {
            if (object.ObjectId == objectId)
            {
                object.State = WorldObjectState::Removed;
                object.CurrentHealth = 0;
                found = true;
                break;
            }
        }

        if (!found)
        {
            persisted.Error = "world object not found";
            return persisted;
        }

        if (!WriteAllObjects(m_FilePath, objects, persisted.Error))
            return persisted;

        persisted.Success = true;
        persisted.AffectedRows = 1;
        return persisted;
    }
}
