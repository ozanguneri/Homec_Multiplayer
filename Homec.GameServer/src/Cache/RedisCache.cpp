#include "Homec/GameServer/Cache/RedisCache.h"
#include "Homec/GameServer/Log/Logger.h"

// hiredis header — install hiredis library
// Download: https://github.com/redis/hiredis or via vcpkg
// vcpkg install hiredis:x64-windows
#ifdef HAS_HIREDIS
#include <hiredis/hiredis.h>
#endif

#include <cstdarg>

namespace Homec::GameServer::Cache
{
    RedisCache::~RedisCache()
    {
        Disconnect();
    }

    bool RedisCache::Connect(const RedisConfig& config)
    {
        m_Config = config;
#ifdef HAS_HIREDIS
        struct timeval timeout = {};
        timeout.tv_sec = config.TimeoutMs / 1000;
        timeout.tv_usec = (config.TimeoutMs % 1000) * 1000;

        m_Context = redisConnectWithTimeout(config.Host.c_str(), config.Port, timeout);
        if (!m_Context || m_Context->err)
        {
            if (m_Context)
            {
                LOG_ERROR("Redis", "Connection failed: " + std::string(m_Context->errstr));
                redisFree(m_Context);
                m_Context = nullptr;
            }
            else
            {
                LOG_ERROR("Redis", "Cannot allocate redis context");
            }
            return false;
        }

        // Auth if password set
        if (!config.Password.empty())
        {
            auto* reply = static_cast<redisReply*>(
                redisCommand(m_Context, "AUTH %s", config.Password.c_str()));
            if (!reply || reply->type == REDIS_REPLY_ERROR)
            {
                LOG_ERROR("Redis", "AUTH failed");
                if (reply) freeReplyObject(reply);
                redisFree(m_Context);
                m_Context = nullptr;
                return false;
            }
            freeReplyObject(reply);
        }

        // Select database
        if (config.Database != 0)
        {
            auto* reply = static_cast<redisReply*>(
                redisCommand(m_Context, "SELECT %d", config.Database));
            if (reply) freeReplyObject(reply);
        }

        LOG_INFO("Redis", "Connected to " + config.Host + ":" + std::to_string(config.Port));
        return true;
#else
        LOG_WARN("Redis", "hiredis not available — Redis skipped (define HAS_HIREDIS to enable)");
        return true;
#endif
    }

    void RedisCache::Disconnect()
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (m_Context)
        {
            redisFree(m_Context);
            m_Context = nullptr;
        }
#endif
    }

    bool RedisCache::IsConnected() const
    {
#ifdef HAS_HIREDIS
        return m_Context && !m_Context->err;
#else
        return false;
#endif
    }

    bool RedisCache::Reconnect()
    {
        Disconnect();
        return Connect(m_Config);
    }

    // ---- String operations ----

    bool RedisCache::Set(const std::string& key, const std::string& value, int expireSeconds)
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return false;

        redisReply* reply;
        if (expireSeconds > 0)
            reply = static_cast<redisReply*>(
                redisCommand(m_Context, "SET %s %s EX %d",
                             key.c_str(), value.c_str(), expireSeconds));
        else
            reply = static_cast<redisReply*>(
                redisCommand(m_Context, "SET %s %s", key.c_str(), value.c_str()));

        if (!reply) { Reconnect(); return false; }
        bool ok = (reply->type != REDIS_REPLY_ERROR);
        freeReplyObject(reply);
        return ok;
#else
        return false;
#endif
    }

    std::optional<std::string> RedisCache::Get(const std::string& key)
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return std::nullopt;

        auto* reply = static_cast<redisReply*>(
            redisCommand(m_Context, "GET %s", key.c_str()));
        if (!reply) return std::nullopt;

        std::optional<std::string> result;
        if (reply->type == REDIS_REPLY_STRING && reply->str)
            result = std::string(reply->str, reply->len);

        freeReplyObject(reply);
        return result;
#else
        return std::nullopt;
#endif
    }

    bool RedisCache::Del(const std::string& key)
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return false;

        auto* reply = static_cast<redisReply*>(
            redisCommand(m_Context, "DEL %s", key.c_str()));
        if (!reply) return false;
        freeReplyObject(reply);
        return true;
#else
        return false;
#endif
    }

    bool RedisCache::Exists(const std::string& key)
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return false;

        auto* reply = static_cast<redisReply*>(
            redisCommand(m_Context, "EXISTS %s", key.c_str()));
        if (!reply) return false;
        bool exists = (reply->type == REDIS_REPLY_INTEGER && reply->integer > 0);
        freeReplyObject(reply);
        return exists;
#else
        return false;
#endif
    }

    // ---- Hash operations ----

    bool RedisCache::HSet(const std::string& key, const std::string& field,
                           const std::string& value)
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return false;

        auto* reply = static_cast<redisReply*>(
            redisCommand(m_Context, "HSET %s %s %s",
                         key.c_str(), field.c_str(), value.c_str()));
        if (!reply) return false;
        freeReplyObject(reply);
        return true;
#else
        return false;
#endif
    }

    std::optional<std::string> RedisCache::HGet(const std::string& key,
                                                  const std::string& field)
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return std::nullopt;

        auto* reply = static_cast<redisReply*>(
            redisCommand(m_Context, "HGET %s %s", key.c_str(), field.c_str()));
        if (!reply) return std::nullopt;

        std::optional<std::string> result;
        if (reply->type == REDIS_REPLY_STRING && reply->str)
            result = std::string(reply->str, reply->len);

        freeReplyObject(reply);
        return result;
#else
        return std::nullopt;
#endif
    }

    bool RedisCache::HDel(const std::string& key, const std::string& field)
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return false;

        auto* reply = static_cast<redisReply*>(
            redisCommand(m_Context, "HDEL %s %s", key.c_str(), field.c_str()));
        if (!reply) return false;
        freeReplyObject(reply);
        return true;
#else
        return false;
#endif
    }

    // ---- Set operations ----

    bool RedisCache::SAdd(const std::string& key, const std::string& member)
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return false;

        auto* reply = static_cast<redisReply*>(
            redisCommand(m_Context, "SADD %s %s", key.c_str(), member.c_str()));
        if (!reply) return false;
        freeReplyObject(reply);
        return true;
#else
        return false;
#endif
    }

    bool RedisCache::SRem(const std::string& key, const std::string& member)
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return false;

        auto* reply = static_cast<redisReply*>(
            redisCommand(m_Context, "SREM %s %s", key.c_str(), member.c_str()));
        if (!reply) return false;
        freeReplyObject(reply);
        return true;
#else
        return false;
#endif
    }

    bool RedisCache::SIsMember(const std::string& key, const std::string& member)
    {
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return false;

        auto* reply = static_cast<redisReply*>(
            redisCommand(m_Context, "SISMEMBER %s %s", key.c_str(), member.c_str()));
        if (!reply) return false;
        bool isMember = (reply->type == REDIS_REPLY_INTEGER && reply->integer > 0);
        freeReplyObject(reply);
        return isMember;
#else
        return false;
#endif
    }

    std::vector<std::string> RedisCache::SMembers(const std::string& key)
    {
        std::vector<std::string> result;
#ifdef HAS_HIREDIS
        std::lock_guard lock(m_Mutex);
        if (!m_Context) return result;

        auto* reply = static_cast<redisReply*>(
            redisCommand(m_Context, "SMEMBERS %s", key.c_str()));
        if (!reply) return result;

        if (reply->type == REDIS_REPLY_ARRAY)
        {
            for (size_t i = 0; i < reply->elements; i++)
            {
                if (reply->element[i]->type == REDIS_REPLY_STRING)
                    result.emplace_back(reply->element[i]->str, reply->element[i]->len);
            }
        }

        freeReplyObject(reply);
#endif
        return result;
    }

    // ---- Player session helpers ----

    bool RedisCache::SetPlayerOnline(uint32_t playerId, uint32_t connectionId)
    {
        std::string key = "player:" + std::to_string(playerId);
        HSet(key, "online", "1");
        HSet(key, "conn_id", std::to_string(connectionId));
        SAdd("online_players", std::to_string(playerId));
        return true;
    }

    bool RedisCache::SetPlayerOffline(uint32_t playerId)
    {
        std::string key = "player:" + std::to_string(playerId);
        HDel(key, "online");
        HDel(key, "conn_id");
        SRem("online_players", std::to_string(playerId));
        return true;
    }

    bool RedisCache::IsPlayerOnline(uint32_t playerId)
    {
        return SIsMember("online_players", std::to_string(playerId));
    }

    bool RedisCache::CachePlayerData(uint32_t playerId, const std::string& jsonData,
                                      int expireSec)
    {
        return Set("player_data:" + std::to_string(playerId), jsonData, expireSec);
    }

    std::optional<std::string> RedisCache::GetCachedPlayerData(uint32_t playerId)
    {
        return Get("player_data:" + std::to_string(playerId));
    }

    bool RedisCache::StoreSession(const std::string& sessionToken, uint32_t playerId,
                                   int expireSec)
    {
        return Set("session:" + sessionToken, std::to_string(playerId), expireSec);
    }

    std::optional<uint32_t> RedisCache::GetSessionPlayerId(const std::string& sessionToken)
    {
        auto val = Get("session:" + sessionToken);
        if (val.has_value())
            return static_cast<uint32_t>(std::stoul(val.value()));
        return std::nullopt;
    }
}
