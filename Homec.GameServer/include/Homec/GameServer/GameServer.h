#pragma once
#include "Homec/GameServer/Network/NetworkServer.h"
#include "Homec/GameServer/Network/PacketHandler.h"
#include "Homec/GameServer/Game/WorldManager.h"
#include "Homec/GameServer/Auth/JWTValidator.h"
#include "Homec/GameServer/Database/DatabasePool.h"
#include "Homec/GameServer/Database/AsyncDBQueue.h"
#include "Homec/GameServer/Cache/RedisCache.h"
#include "Homec/GameServer/Log/Logger.h"
#include "Homec/GameServer/Chat/ChatRateLimiter.h"

#include <string>
#include <memory>
#include <atomic>

namespace Homec::GameServer
{
    struct ServerConfig
    {
        // Network
        Network::NetworkConfig  Network;

        // Database
        Database::DBConfig      Database;

        // Redis
        Cache::RedisConfig      Redis;

        // Auth
        std::string             JWTSecretKey;

        // Logging
        std::string             LogFilePath = "gameserver.log";
        Log::LogLevel           LogLevel = Log::LogLevel::Info;

        // Game
        float                   TickRate = 20.0f;   // Game ticks per second
        uint32_t                ChannelId = 0;      // DB channel id this process serves (0 = no isolation)
        std::string             AdvertiseIp;         // If set, updates channels.ip_address in DB on startup
    };

    // Main game server orchestrator.
    // Owns all subsystems and runs the main game loop.
    class GameServer
    {
    public:
        GameServer();
        ~GameServer();

        GameServer(const GameServer&) = delete;
        GameServer& operator=(const GameServer&) = delete;

        bool Initialize(const ServerConfig& config);
        void Run();     // Blocking: runs the main game loop
        void Stop();
        bool IsRunning() const { return m_Running.load(); }

    private:
        void RegisterPacketHandlers();
        void OnClientConnect(Network::Connection::Ptr conn);
        void OnClientDisconnect(Network::Connection::Ptr conn);

        // Packet handlers
        void HandleAuthToken(Network::Connection::Ptr conn, Network::PacketBuffer& packet);
        void HandlePing(Network::Connection::Ptr conn, Network::PacketBuffer& packet);
        void HandleMove(Network::Connection::Ptr conn, Network::PacketBuffer& packet);
        void HandleAttack(Network::Connection::Ptr conn, Network::PacketBuffer& packet);
        void HandleChat(Network::Connection::Ptr conn, Network::PacketBuffer& packet);
        void HandleAllocateSkillPoint(Network::Connection::Ptr conn, Network::PacketBuffer& packet);
        void HandleAssignSkillSlot(Network::Connection::Ptr conn, Network::PacketBuffer& packet);
        void HandleOpenLootBox(Network::Connection::Ptr conn, Network::PacketBuffer& packet);
        void HandleClaimLootBoxSlot(Network::Connection::Ptr conn, Network::PacketBuffer& packet);
        void HandleClaimAllLootBox(Network::Connection::Ptr conn, Network::PacketBuffer& packet);
        void HandleBinaryChat(Network::Connection::Ptr conn, const std::vector<uint8_t>& packet);

        ServerConfig m_Config;
        std::atomic<bool> m_Running{false};

        // Subsystems
        std::unique_ptr<Network::NetworkServer>   m_Network;
        std::unique_ptr<Network::PacketHandler>   m_PacketHandler;
        std::unique_ptr<Game::WorldManager>       m_World;
        std::unique_ptr<Auth::JWTValidator>       m_JWT;
        std::unique_ptr<Database::DatabasePool>   m_DBPool;
        std::unique_ptr<Database::AsyncDBQueue>   m_DBQueue;
        std::unique_ptr<Cache::RedisCache>        m_Redis;
        Chat::ChatRateLimiter                     m_ChatRateLimiter;
    };
}
