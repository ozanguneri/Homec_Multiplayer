#include "Homec/GameServer/Game/WorldObjectPersistence.h"
#include "Homec/GameServer/Database/DatabasePool.h"

#include <algorithm>
#include <stdexcept>

namespace Homec::GameServer::Game
{
    namespace
    {
        const char* ToDbType(WorldObjectType type)
        {
            switch (type)
            {
            case WorldObjectType::Resource: return "resource";
            case WorldObjectType::PlacedBuilding: return "placed_building";
            case WorldObjectType::Container: return "container";
            default: return "resource";
            }
        }

        const char* ToDbState(WorldObjectState state)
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
            throw std::runtime_error("unknown survival world object type: " + value);
        }

        WorldObjectState ParseState(const std::string& value)
        {
            if (value == "active") return WorldObjectState::Active;
            if (value == "depleted") return WorldObjectState::Depleted;
            if (value == "destroyed") return WorldObjectState::Destroyed;
            if (value == "removed") return WorldObjectState::Removed;
            throw std::runtime_error("unknown survival world object state: " + value);
        }

        uint32_t ToU32(const std::string& value, uint32_t fallback = 0)
        {
            if (value.empty()) return fallback;
            const auto parsed = std::stoull(value);
            return parsed > 0xFFFFFFFFull ? fallback : static_cast<uint32_t>(parsed);
        }

        float ToFloat(const std::string& value, float fallback = 0.0f)
        {
            if (value.empty()) return fallback;
            return std::stof(value);
        }

        std::string ToDbNullableOwner(uint32_t ownerPlayerId)
        {
            return ownerPlayerId == 0 ? std::string() : std::to_string(ownerPlayerId);
        }

        WorldObject RowToWorldObject(const std::vector<std::string>& row)
        {
            if (row.size() < 16)
                throw std::runtime_error("survival_world_objects row has fewer columns than expected");

            WorldObject object;
            object.ObjectId = ToU32(row[0]);
            object.TemplateId = ToU32(row[1]);
            object.WorldId = row[2];
            object.MapName = row[3];
            object.Type = ParseType(row[4]);
            object.State = ParseState(row[5]);
            object.Transform.PosX = ToFloat(row[6]);
            object.Transform.PosY = ToFloat(row[7]);
            object.Transform.PosZ = ToFloat(row[8]);
            object.Transform.RotX = ToFloat(row[9]);
            object.Transform.RotY = ToFloat(row[10]);
            object.Transform.RotZ = ToFloat(row[11]);
            object.CurrentHealth = ToU32(row[12]);
            object.MaxHealth = (std::max)(1u, ToU32(row[13], 1));
            object.CurrentHealth = (std::min)(object.CurrentHealth, object.MaxHealth);
            object.OwnerPlayerId = ToU32(row[14]);
            object.MetadataJson = row[15].empty() ? "{}" : row[15];
            return object;
        }
    }

    WorldObjectPersistence::WorldObjectPersistence(Database::DatabasePool& db)
        : m_DB(db)
    {
    }

    WorldObjectLoadResult WorldObjectPersistence::LoadByWorldMap(const std::string& worldId,
                                                                 const std::string& mapName) const
    {
        WorldObjectLoadResult load;

        auto result = m_DB.Execute(
            "SELECT id, template_id, world_id, map_name, object_type, state, "
            "pos_x, pos_y, pos_z, rotation_x, rotation_y, rotation_z, "
            "current_health, max_health, COALESCE(owner_player_id, 0), "
            "COALESCE(metadata::text, '{}') "
            "FROM survival_world_objects "
            "WHERE world_id = $1 AND map_name = $2 "
            "ORDER BY id ASC",
            { worldId, mapName });

        if (!result.Success)
        {
            load.Error = result.Error;
            return load;
        }

        try
        {
            load.Objects.reserve(result.Rows.size());
            for (const auto& row : result.Rows)
                load.Objects.push_back(RowToWorldObject(row));
        }
        catch (const std::exception& ex)
        {
            load.Error = ex.what();
            load.Objects.clear();
            return load;
        }

        load.Success = true;
        return load;
    }

    WorldObjectPersistenceResult WorldObjectPersistence::LoadIntoRegistry(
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

    WorldObjectPersistenceResult WorldObjectPersistence::Upsert(const WorldObject& object) const
    {
        WorldObjectPersistenceResult persisted;
        if (object.ObjectId == 0)
        {
            persisted.Error = "object id must be non-zero for persistence upsert";
            return persisted;
        }
        if (object.TemplateId == 0)
        {
            persisted.Error = "template id must be non-zero for persistence upsert";
            return persisted;
        }
        if (object.WorldId.empty())
        {
            persisted.Error = "world id must be non-empty for persistence upsert";
            return persisted;
        }
        if (object.MapName.empty())
        {
            persisted.Error = "map name must be non-empty for persistence upsert";
            return persisted;
        }

        const uint32_t maxHealth = (std::max)(1u, object.MaxHealth);
        const uint32_t currentHealth = (std::min)(object.CurrentHealth, maxHealth);
        const std::string metadata = object.MetadataJson.empty() ? "{}" : object.MetadataJson;

        auto result = m_DB.Execute(
            "INSERT INTO survival_world_objects "
            "(id, template_id, world_id, map_name, object_type, state, "
            "pos_x, pos_y, pos_z, rotation_x, rotation_y, rotation_z, "
            "current_health, max_health, owner_player_id, metadata, updated_at) "
            "VALUES "
            "($1, $2, $3, $4, $5, $6, "
            "$7, $8, $9, $10, $11, $12, "
            "$13, $14, NULLIF($15, '')::bigint, $16::jsonb, NOW()) "
            "ON CONFLICT (id) DO UPDATE SET "
            "template_id = EXCLUDED.template_id, "
            "world_id = EXCLUDED.world_id, "
            "map_name = EXCLUDED.map_name, "
            "object_type = EXCLUDED.object_type, "
            "state = EXCLUDED.state, "
            "pos_x = EXCLUDED.pos_x, "
            "pos_y = EXCLUDED.pos_y, "
            "pos_z = EXCLUDED.pos_z, "
            "rotation_x = EXCLUDED.rotation_x, "
            "rotation_y = EXCLUDED.rotation_y, "
            "rotation_z = EXCLUDED.rotation_z, "
            "current_health = EXCLUDED.current_health, "
            "max_health = EXCLUDED.max_health, "
            "owner_player_id = EXCLUDED.owner_player_id, "
            "metadata = EXCLUDED.metadata, "
            "updated_at = NOW() "
            "RETURNING id",
            {
                std::to_string(object.ObjectId),
                std::to_string(object.TemplateId),
                object.WorldId,
                object.MapName,
                ToDbType(object.Type),
                ToDbState(object.State),
                std::to_string(object.Transform.PosX),
                std::to_string(object.Transform.PosY),
                std::to_string(object.Transform.PosZ),
                std::to_string(object.Transform.RotX),
                std::to_string(object.Transform.RotY),
                std::to_string(object.Transform.RotZ),
                std::to_string(currentHealth),
                std::to_string(maxHealth),
                ToDbNullableOwner(object.OwnerPlayerId),
                metadata,
            });

        persisted.Success = result.Success && result.RowCount > 0;
        persisted.AffectedRows = persisted.Success ? static_cast<size_t>(result.RowCount) : 0u;
        persisted.Error = result.Error;
        return persisted;
    }

    WorldObjectPersistenceResult WorldObjectPersistence::MarkRemoved(uint32_t objectId) const
    {
        WorldObjectPersistenceResult persisted;
        if (objectId == 0)
        {
            persisted.Error = "object id must be non-zero for persistent remove";
            return persisted;
        }

        auto result = m_DB.Execute(
            "UPDATE survival_world_objects "
            "SET state = 'removed', current_health = 0, updated_at = NOW() "
            "WHERE id = $1 "
            "RETURNING id",
            { std::to_string(objectId) });

        persisted.Success = result.Success && result.RowCount > 0;
        persisted.AffectedRows = persisted.Success ? static_cast<size_t>(result.RowCount) : 0u;
        persisted.Error = result.Error;
        if (result.Success && result.RowCount == 0)
            persisted.Error = "world object not found";
        return persisted;
    }
}
