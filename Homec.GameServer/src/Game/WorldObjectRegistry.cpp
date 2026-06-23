#include "Homec/GameServer/Game/WorldObjectRegistry.h"

#include <algorithm>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace Homec::GameServer::Game
{
    WorldObject WorldObjectRegistry::Create(const WorldObjectCreateParams& params)
    {
        std::unique_lock lock(m_Mutex);

        WorldObject object;
        object.ObjectId = AllocateObjectIdLocked();
        object.TemplateId = params.TemplateId;
        object.Type = params.Type;
        object.State = params.State;
        object.WorldId = params.WorldId;
        object.MapName = params.MapName;
        object.Transform = params.Transform;
        object.MaxHealth = (std::max)(1u, params.MaxHealth);
        object.CurrentHealth = (std::min)(params.CurrentHealth, object.MaxHealth);
        object.OwnerPlayerId = params.OwnerPlayerId;
        object.MetadataJson = params.MetadataJson.empty() ? "{}" : params.MetadataJson;

        m_ObjectsById.emplace(object.ObjectId, object);
        return object;
    }

    void WorldObjectRegistry::AddOrUpdate(const WorldObject& object)
    {
        if (object.ObjectId == 0)
            throw std::invalid_argument("WorldObjectRegistry: object id must be non-zero");

        std::unique_lock lock(m_Mutex);

        WorldObject stored = object;
        stored.MaxHealth = (std::max)(1u, stored.MaxHealth);
        stored.CurrentHealth = (std::min)(stored.CurrentHealth, stored.MaxHealth);
        if (stored.MetadataJson.empty())
            stored.MetadataJson = "{}";

        m_ObjectsById[stored.ObjectId] = std::move(stored);
        AdvanceNextIdPastLocked(object.ObjectId);
    }

    bool WorldObjectRegistry::TryGet(uint32_t objectId, WorldObject& outObject) const
    {
        std::shared_lock lock(m_Mutex);

        auto it = m_ObjectsById.find(objectId);
        if (it == m_ObjectsById.end())
            return false;

        outObject = it->second;
        return true;
    }

    std::optional<WorldObject> WorldObjectRegistry::Get(uint32_t objectId) const
    {
        WorldObject object;
        if (!TryGet(objectId, object))
            return std::nullopt;
        return object;
    }

    bool WorldObjectRegistry::Remove(uint32_t objectId)
    {
        std::unique_lock lock(m_Mutex);
        return m_ObjectsById.erase(objectId) > 0;
    }

    bool WorldObjectRegistry::MarkRemoved(uint32_t objectId)
    {
        std::unique_lock lock(m_Mutex);

        auto it = m_ObjectsById.find(objectId);
        if (it == m_ObjectsById.end())
            return false;

        it->second.State = WorldObjectState::Removed;
        it->second.CurrentHealth = 0;
        return true;
    }

    std::vector<WorldObject> WorldObjectRegistry::SnapshotAll() const
    {
        std::shared_lock lock(m_Mutex);

        std::vector<WorldObject> snapshot;
        snapshot.reserve(m_ObjectsById.size());
        for (const auto& [_, object] : m_ObjectsById)
            snapshot.push_back(object);
        return snapshot;
    }

    std::vector<WorldObject> WorldObjectRegistry::SnapshotByMap(const std::string& mapName) const
    {
        std::shared_lock lock(m_Mutex);

        std::vector<WorldObject> snapshot;
        for (const auto& [_, object] : m_ObjectsById)
        {
            if (object.MapName == mapName)
                snapshot.push_back(object);
        }
        return snapshot;
    }

    std::vector<WorldObject> WorldObjectRegistry::SnapshotByWorld(const std::string& worldId) const
    {
        std::shared_lock lock(m_Mutex);

        std::vector<WorldObject> snapshot;
        for (const auto& [_, object] : m_ObjectsById)
        {
            if (object.WorldId == worldId)
                snapshot.push_back(object);
        }
        return snapshot;
    }

    std::vector<WorldObject> WorldObjectRegistry::SnapshotByWorldMap(const std::string& worldId,
                                                                     const std::string& mapName) const
    {
        std::shared_lock lock(m_Mutex);

        std::vector<WorldObject> snapshot;
        for (const auto& [_, object] : m_ObjectsById)
        {
            if (object.WorldId == worldId && object.MapName == mapName)
                snapshot.push_back(object);
        }
        return snapshot;
    }

    size_t WorldObjectRegistry::Size() const
    {
        std::shared_lock lock(m_Mutex);
        return m_ObjectsById.size();
    }

    uint32_t WorldObjectRegistry::AllocateObjectIdLocked()
    {
        const uint32_t startId = m_NextObjectId;
        do
        {
            const uint32_t candidate = m_NextObjectId++;
            if (m_NextObjectId == 0)
                m_NextObjectId = 1;

            if (candidate != 0 && m_ObjectsById.find(candidate) == m_ObjectsById.end())
                return candidate;
        } while (m_NextObjectId != startId);

        throw std::runtime_error("WorldObjectRegistry: exhausted object ids");
    }

    void WorldObjectRegistry::AdvanceNextIdPastLocked(uint32_t objectId)
    {
        if (objectId < m_NextObjectId)
            return;

        m_NextObjectId = objectId + 1;
        if (m_NextObjectId == 0)
            m_NextObjectId = 1;
    }
}
