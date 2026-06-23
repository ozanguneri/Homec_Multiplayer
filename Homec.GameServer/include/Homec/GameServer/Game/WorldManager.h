#pragma once
#include "Homec/GameServer/Game/PlayerSession.h"
#include "Homec/GameServer/Game/MovementValidator.h"
#include "Homec/GameServer/Game/CombatService.h"
#include "Homec/GameServer/Network/PacketBuffer.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <shared_mutex>
#include <memory>
#include <functional>
#include <chrono>
#include <atomic>

namespace Homec::GameServer::Network { class NetworkServer; }
namespace Homec::GameServer::Database { class DatabasePool; class AsyncDBQueue; }
namespace Homec::GameServer::Cache { class RedisCache; }

namespace Homec::GameServer::Game
{
    using SendPacketFunc = std::function<void(uint32_t connectionId, Network::PacketBuffer& packet)>;

    // Central game world manager.
    // Owns all player sessions, processes game ticks, and coordinates systems.
    class WorldManager
    {
    public:
        WorldManager();
        ~WorldManager();

        void SetSendFunc(SendPacketFunc func) { m_SendPacket = std::move(func); }
        void SetDBQueue(Database::AsyncDBQueue* queue) { m_DBQueue = queue; }
        void SetRedis(Cache::RedisCache* redis) { m_Redis = redis; }
        void SetDBPool(Database::DatabasePool* pool) { m_DBPool = pool; }

        // Player management
        bool AddPlayer(uint32_t playerId, uint32_t connectionId,
                       const std::string& username, uint32_t channelId);
        void RemovePlayer(uint32_t playerId);
        PlayerSession* GetPlayer(uint32_t playerId);
        PlayerSession* GetPlayerByConnection(uint32_t connectionId);
        size_t GetOnlineCount() const;

        // Game tick (called from main loop)
        void Update(float deltaTime);

        // Packet handlers (called from PacketHandler dispatch)
        void HandleMove(uint32_t playerId, float x, float y, float z,
                        float dirX, float dirZ, float speed, uint32_t timestamp);
        void HandleAttack(uint32_t playerId, uint32_t targetId, uint32_t skillId);
        void HandleChat(uint32_t playerId, uint8_t channel, const std::string& message);

    private:
        void BroadcastToNearby(uint32_t mapId, float x, float z, float radius,
                                Network::PacketBuffer& packet,
                                uint32_t excludePlayerId = 0,
                                uint32_t channelId = 0);
        void SavePlayerPosition(uint32_t playerId);
        void SavePlayerFull(uint32_t playerId);
        void SendToPlayer(uint32_t playerId, Network::PacketBuffer& packet);

        // Load full player state (stats, equipment, passives, skills) from DB into session
        void LoadPlayerStateFromDB(PlayerSession& session);

        // Send full character data (SMSG_INITIAL_DATA) to client after auth + load
        void SendInitialData(PlayerSession& session);

        mutable std::shared_mutex m_PlayersMutex;
        std::unordered_map<uint32_t, std::unique_ptr<PlayerSession>> m_Players;
        std::unordered_map<uint32_t, uint32_t> m_ConnToPlayer; // connectionId -> playerId

        MovementValidator m_MoveValidator;
        CombatService     m_CombatService;
        SendPacketFunc m_SendPacket;

        Database::AsyncDBQueue* m_DBQueue = nullptr;
        Database::DatabasePool* m_DBPool = nullptr;
        Cache::RedisCache* m_Redis = nullptr;

        // Periodic save
        float m_SaveTimer = 0.0f;
        static constexpr float SAVE_INTERVAL = 30.0f;

        static constexpr float NEARBY_RANGE = 200.0f;
    };
}
