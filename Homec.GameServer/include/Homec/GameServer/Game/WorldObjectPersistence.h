#pragma once

#include "Homec/GameServer/Game/WorldObjectRegistry.h"
#include "Homec/GameServer/Game/WorldObjectStoreTypes.h"

#include <string>

namespace Homec::GameServer::Database { class DatabasePool; }

namespace Homec::GameServer::Game
{
    class WorldObjectPersistence
    {
    public:
        explicit WorldObjectPersistence(Database::DatabasePool& db);

        WorldObjectLoadResult LoadByWorldMap(const std::string& worldId,
                                             const std::string& mapName) const;
        WorldObjectPersistenceResult LoadIntoRegistry(const std::string& worldId,
                                                      const std::string& mapName,
                                                      WorldObjectRegistry& registry) const;

        WorldObjectPersistenceResult Upsert(const WorldObject& object) const;
        WorldObjectPersistenceResult MarkRemoved(uint32_t objectId) const;

    private:
        Database::DatabasePool& m_DB;
    };
}
