#include "Homec/Engine/RemotePlayerManager.h"
#include <cmath>
#include <algorithm>

namespace Homec::Engine
{
    void RemotePlayerManager::Spawn(const RemotePlayerData& data)
    {
        std::lock_guard lock(m_Mutex);
        m_Players[data.EntityId] = data;
        m_Players[data.EntityId].TargetX  = data.PosX;
        m_Players[data.EntityId].TargetY  = data.PosY;
        m_Players[data.EntityId].TargetZ  = data.PosZ;
        m_Players[data.EntityId].HasTarget = false;
    }

    void RemotePlayerManager::Despawn(uint32_t entityId)
    {
        std::lock_guard lock(m_Mutex);
        m_Players.erase(entityId);
    }

    void RemotePlayerManager::UpdateMove(uint32_t entityId,
                                          float x, float y, float z,
                                          float dirX, float dirZ, float speed)
    {
        std::lock_guard lock(m_Mutex);
        auto it = m_Players.find(entityId);
        if (it == m_Players.end()) return;

        auto& p = it->second;
        p.TargetX  = x;
        p.TargetY  = y;
        p.TargetZ  = z;
        p.DirX     = dirX;
        p.DirZ     = dirZ;
        p.Speed    = speed;
        p.HasTarget = true;
        p.TimeSinceLastUpdate = 0.0f;
    }

    void RemotePlayerManager::Update(float deltaTime)
    {
        std::lock_guard lock(m_Mutex);
        const float t = std::min(1.0f, INTERP_SPEED * deltaTime);

        for (auto& [id, p] : m_Players)
        {
            if (!p.HasTarget) continue;

            p.PosX += (p.TargetX - p.PosX) * t;
            p.PosY += (p.TargetY - p.PosY) * t;
            p.PosZ += (p.TargetZ - p.PosZ) * t;

            // Hedefe yeterince yaklastiysa durmus say
            float dx = p.TargetX - p.PosX;
            float dy = p.TargetY - p.PosY;
            float dz = p.TargetZ - p.PosZ;
            float distSq = dx * dx + dy * dy + dz * dz;
            if (distSq < 0.01f)
                p.Speed = 0.0f;

            // Son paketten beri sure gecmisse durmus say
            p.TimeSinceLastUpdate += deltaTime;
            if (p.TimeSinceLastUpdate > 0.15f)
                p.Speed = 0.0f;
        }
    }

    std::unordered_map<uint32_t, RemotePlayerData> RemotePlayerManager::GetSnapshot() const
    {
        std::lock_guard lock(m_Mutex);
        return m_Players;
    }

    void RemotePlayerManager::FillSnapshot(std::vector<RemotePlayerData>& outData) const
    {
        std::lock_guard lock(m_Mutex);
        outData.clear();
        outData.reserve(m_Players.size());
        for (const auto& [entityId, player] : m_Players)
            outData.push_back(player);
    }

    bool RemotePlayerManager::TryGetPlayer(uint32_t entityId, RemotePlayerData& outData) const
    {
        std::lock_guard lock(m_Mutex);
        auto it = m_Players.find(entityId);
        if (it == m_Players.end())
            return false;

        outData = it->second;
        return true;
    }

    size_t RemotePlayerManager::Count() const
    {
        std::lock_guard lock(m_Mutex);
        return m_Players.size();
    }
}
