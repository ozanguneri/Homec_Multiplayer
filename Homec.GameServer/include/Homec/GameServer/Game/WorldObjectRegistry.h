#pragma once

#include <cstdint>
#include <cstddef>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace Homec::GameServer::Game
{
    enum class WorldObjectType : uint8_t
    {
        Resource = 0,
        PlacedBuilding = 1,
        Container = 2,
    };

    enum class WorldObjectState : uint8_t
    {
        Active = 0,
        Depleted = 1,
        Destroyed = 2,
        Removed = 3,
    };

    struct WorldObjectTransform
    {
        float PosX = 0.0f;
        float PosY = 0.0f;
        float PosZ = 0.0f;
        float RotX = 0.0f;
        float RotY = 0.0f;
        float RotZ = 0.0f;
    };

    struct WorldObject
    {
        uint32_t ObjectId = 0;
        uint32_t TemplateId = 0;
        WorldObjectType Type = WorldObjectType::Resource;
        WorldObjectState State = WorldObjectState::Active;
        std::string WorldId;
        std::string MapName;
        WorldObjectTransform Transform;
        uint32_t CurrentHealth = 1;
        uint32_t MaxHealth = 1;
        uint32_t OwnerPlayerId = 0; // 0 = no owner.
        std::string MetadataJson = "{}";
    };

    struct WorldObjectCreateParams
    {
        uint32_t TemplateId = 0;
        WorldObjectType Type = WorldObjectType::Resource;
        WorldObjectState State = WorldObjectState::Active;
        std::string WorldId;
        std::string MapName;
        WorldObjectTransform Transform;
        uint32_t CurrentHealth = 1;
        uint32_t MaxHealth = 1;
        uint32_t OwnerPlayerId = 0;
        std::string MetadataJson = "{}";
    };

    // Server-only in-memory registry for survival world objects.
    // Persistence and replication layers can consume value snapshots from this API later.
    class WorldObjectRegistry
    {
    public:
        WorldObjectRegistry() = default;

        WorldObject Create(const WorldObjectCreateParams& params);
        void AddOrUpdate(const WorldObject& object);

        bool TryGet(uint32_t objectId, WorldObject& outObject) const;
        std::optional<WorldObject> Get(uint32_t objectId) const;

        bool Remove(uint32_t objectId);
        bool MarkRemoved(uint32_t objectId);

        std::vector<WorldObject> SnapshotAll() const;
        std::vector<WorldObject> SnapshotByMap(const std::string& mapName) const;
        std::vector<WorldObject> SnapshotByWorld(const std::string& worldId) const;
        std::vector<WorldObject> SnapshotByWorldMap(const std::string& worldId,
                                                    const std::string& mapName) const;

        size_t Size() const;

    private:
        uint32_t AllocateObjectIdLocked();
        void AdvanceNextIdPastLocked(uint32_t objectId);

        mutable std::shared_mutex m_Mutex;
        std::unordered_map<uint32_t, WorldObject> m_ObjectsById;
        uint32_t m_NextObjectId = 1;
    };
}
