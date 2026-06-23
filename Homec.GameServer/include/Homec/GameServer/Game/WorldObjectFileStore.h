#pragma once

#include "Homec/GameServer/Game/WorldObjectRegistry.h"
#include "Homec/GameServer/Game/WorldObjectStoreTypes.h"

#include <string>

namespace Homec::GameServer::Game
{
    // Local text-file persistence for co-op survival world objects.
    // Format is pipe-separated and intended to stay easy to inspect/edit by hand.
    class WorldObjectFileStore
    {
    public:
        explicit WorldObjectFileStore(std::string filePath);

        const std::string& GetFilePath() const { return m_FilePath; }

        WorldObjectLoadResult LoadByWorldMap(const std::string& worldId,
                                             const std::string& mapName) const;
        WorldObjectPersistenceResult LoadIntoRegistry(const std::string& worldId,
                                                      const std::string& mapName,
                                                      WorldObjectRegistry& registry) const;

        WorldObjectPersistenceResult Upsert(const WorldObject& object) const;
        WorldObjectPersistenceResult MarkRemoved(uint32_t objectId) const;

    private:
        std::string m_FilePath;
    };
}
