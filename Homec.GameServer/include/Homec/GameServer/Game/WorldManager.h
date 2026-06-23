#pragma once
#include "Homec/GameServer/Game/PlayerSession.h"
#include "Homec/GameServer/Game/MovementValidator.h"
#include "Homec/GameServer/Game/CombatService.h"
#include "Homec/GameServer/Game/LootBoxService.h"
#include "Homec/GameServer/Game/LootTableService.h"
#include "Homec/GameServer/Game/DropModifierService.h"
#include "Homec/GameServer/Game/PlayerFarmStateService.h"
#include "Homec/GameServer/Network/PacketBuffer.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <shared_mutex>
#include <memory>
#include <functional>
#include <chrono>
#include <atomic>
#include <vector>

namespace Homec::GameServer::Network { class NetworkServer; }
namespace Homec::GameServer::Database { class DatabasePool; class AsyncDBQueue; }
namespace Homec::GameServer::Cache { class RedisCache; }

namespace Homec::GameServer::Game
{
    using SendPacketFunc = std::function<void(uint32_t connectionId, Network::PacketBuffer& packet)>;
    using SendRawPacketFunc = std::function<void(uint32_t connectionId, const std::vector<uint8_t>& packet)>;

    // Central game world manager.
    // Owns all player sessions, processes game ticks, and coordinates systems.
    class WorldManager
    {
    public:
        WorldManager();
        ~WorldManager();

        void SetSendFunc(SendPacketFunc func) { m_SendPacket = std::move(func); }
        void SetSendRawFunc(SendRawPacketFunc func) { m_SendRawPacket = std::move(func); }
        void SetDBQueue(Database::AsyncDBQueue* queue);
        void SetRedis(Cache::RedisCache* redis) { m_Redis = redis; }
        void SetDBPool(Database::DatabasePool* pool);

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
        void HandleAllocateSkillPoint(uint32_t playerId, uint32_t skillId);
        void HandleAssignSkillSlot(uint32_t playerId, uint32_t skillId, uint8_t pageIndex, uint8_t slotIndex);
        void HandleChat(uint32_t playerId, uint8_t channel, const std::string& message);
        void HandleBinaryChat(uint32_t playerId, uint8_t channel, uint32_t targetId, const std::string& message);
        void HandleOpenLootBox(uint32_t playerId, uint32_t lootBoxEntityId);
        void HandleClaimLootBoxSlot(uint32_t playerId, uint32_t lootBoxEntityId, uint8_t slotIndex);
        void HandleClaimAllLootBox(uint32_t playerId, uint32_t lootBoxEntityId);

        uint32_t SpawnLootBoxForMonsterDeath(const MonsterDeathLootContext& context);
        bool ReloadLootTables();
        bool ReloadDropModifiers();
        void FlushFarmStates();

    private:
        struct ServerMonsterSpawn
        {
            uint32_t EntityId = 0;
            uint64_t SpawnId = 0;
            uint64_t MonsterTypeId = 0;
            std::string MapName;
            std::string MonsterCode;
            std::string DisplayName;
            std::string ModelDir;
            std::string ModelFile;
            std::string TexturePath;
            std::string IdleAnim;
            std::string RunAnim;
            std::string Attack1Anim;
            std::string Attack2Anim;
            std::string DeathAnim;
            float ModelRotationX = 0.0f;
            float ModelRotationY = 0.0f;
            float ModelRotationZ = 0.0f;
            float PosX = 0.0f;
            float PosY = 0.0f;
            float PosZ = 0.0f;
            float RotationY = 0.0f;
            float Scale = 0.02f;
            uint32_t CurrentHP = 100;
            uint32_t MaxHP = 100;
            int32_t AttackDamage = 10;
            int32_t Defense = 0;
            int32_t ExpReward = 1000;
            float RespawnSeconds = 5.0f;
        };

        void BroadcastToNearby(uint32_t mapId, float x, float z, float radius,
                                Network::PacketBuffer& packet,
                                uint32_t excludePlayerId = 0,
                                uint32_t channelId = 0);
        void BroadcastRawToNearby(uint32_t mapId, float x, float z, float radius,
                                  const std::vector<uint8_t>& packet,
                                  uint32_t channelId = 0);
        void SavePlayerPosition(uint32_t playerId);
        void SavePlayerFull(uint32_t playerId);
        void SendToPlayer(uint32_t playerId, Network::PacketBuffer& packet);

        // Load full player state (stats, equipment, passives, skills) from DB into session
        void LoadPlayerStateFromDB(PlayerSession& session);
        bool LoadSkillCatalogForClass(ClassType classType, std::vector<ActiveSkill>& outSkills);

        // Send full character data (SMSG_INITIAL_DATA) to client after auth + load
        void SendInitialData(PlayerSession& session);
        void EnsureSkillPointsForLevel(PlayerSession& session);
        bool RefreshMonsterSpawnsFromDB(bool broadcastChanges);
        void SendMonsterSpawnsToPlayer(const PlayerSession& session);
        void SendMonsterSpawnToConnection(uint32_t connectionId, const ServerMonsterSpawn& spawn);
        void BroadcastMonsterSpawn(const ServerMonsterSpawn& spawn);
        void BroadcastMonsterDespawn(uint32_t entityId, const std::string& mapName);

        mutable std::shared_mutex m_PlayersMutex;
        std::unordered_map<uint32_t, std::unique_ptr<PlayerSession>> m_Players;
        std::unordered_map<uint32_t, uint32_t> m_ConnToPlayer; // connectionId -> playerId
        mutable std::shared_mutex m_SkillCatalogMutex;
        std::unordered_map<int32_t, std::vector<ActiveSkill>> m_SkillCatalogByClass;
        mutable std::shared_mutex m_MonsterSpawnsMutex;
        std::unordered_map<uint64_t, ServerMonsterSpawn> m_MonsterSpawnsById;

        MovementValidator m_MoveValidator;
        CombatService     m_CombatService;
        LootTableService  m_LootTableService;
        DropModifierService m_DropModifierService;
        PlayerFarmStateService m_PlayerFarmStateService;
        LootBoxService    m_LootBoxService;
        SendPacketFunc m_SendPacket;
        SendRawPacketFunc m_SendRawPacket;

        Database::AsyncDBQueue* m_DBQueue = nullptr;
        Database::DatabasePool* m_DBPool = nullptr;
        Cache::RedisCache* m_Redis = nullptr;

        // Periodic save
        float m_SaveTimer = 0.0f;
        float m_MonsterRefreshTimer = 0.0f;
        static constexpr float SAVE_INTERVAL = 30.0f;
        static constexpr float MONSTER_REFRESH_INTERVAL = 5.0f;

        static constexpr float NEARBY_RANGE = 200.0f;
    };
}
