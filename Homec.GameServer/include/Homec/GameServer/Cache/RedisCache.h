#pragma once
#include <string>
#include <cstdint>
#include <vector>
#include <optional>
#include <mutex>

// Forward declare hiredis types
struct redisContext;

namespace Homec::GameServer::Cache
{
    struct RedisConfig
    {
        std::string Host = "127.0.0.1";
        uint16_t    Port = 6379;
        std::string Password;
        int         Database = 0;
        int         TimeoutMs = 3000;
    };

    // Redis cache client.
    // Stores online players, session data, and frequently accessed state.
    class RedisCache
    {
    public:
        RedisCache() = default;
        ~RedisCache();

        bool Connect(const RedisConfig& config);
        void Disconnect();
        bool IsConnected() const;

        // String operations
        bool Set(const std::string& key, const std::string& value, int expireSeconds = 0);
        std::optional<std::string> Get(const std::string& key);
        bool Del(const std::string& key);
        bool Exists(const std::string& key);

        // Hash operations
        bool HSet(const std::string& key, const std::string& field, const std::string& value);
        std::optional<std::string> HGet(const std::string& key, const std::string& field);
        bool HDel(const std::string& key, const std::string& field);

        // Set operations (for online player tracking)
        bool SAdd(const std::string& key, const std::string& member);
        bool SRem(const std::string& key, const std::string& member);
        bool SIsMember(const std::string& key, const std::string& member);
        std::vector<std::string> SMembers(const std::string& key);

        // Player session helpers
        bool SetPlayerOnline(uint32_t playerId, uint32_t connectionId);
        bool SetPlayerOffline(uint32_t playerId);
        bool IsPlayerOnline(uint32_t playerId);

        bool CachePlayerData(uint32_t playerId, const std::string& jsonData, int expireSec = 300);
        std::optional<std::string> GetCachedPlayerData(uint32_t playerId);

        bool StoreSession(const std::string& sessionToken, uint32_t playerId, int expireSec = 3600);
        std::optional<uint32_t> GetSessionPlayerId(const std::string& sessionToken);

    private:
        bool Reconnect();
        bool ExecuteCommand(const char* format, ...);

        redisContext* m_Context = nullptr;
        RedisConfig   m_Config;
        std::mutex    m_Mutex;
    };
}
