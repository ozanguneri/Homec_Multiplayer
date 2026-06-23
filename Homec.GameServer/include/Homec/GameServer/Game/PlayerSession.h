#pragma once
#include "Homec/GameServer/Game/PlayerState.h"

#include <cstdint>
#include <string>
#include <chrono>

namespace Homec::GameServer::Game
{
    struct PlayerStats
    {
        uint16_t Level = 1;
        uint32_t Experience = 0;
        int32_t  CurrentHP = 100;
        int32_t  MaxHP = 100;
        int32_t  CurrentMP = 50;
        int32_t  MaxMP = 50;
        int32_t  Attack = 10;
        int32_t  Defense = 5;
        float    MoveSpeed = 20.0f;
    };

    struct PlayerPosition
    {
        float X = 0.0f;
        float Y = 0.0f;
        float Z = 0.0f;
        float DirX = 0.0f;
        float DirZ = 1.0f;
    };

    // Server-side player session.
    // One per authenticated connected player.
    // Owns the full in-memory PlayerState for the MMO combat/stat system.
    class PlayerSession
    {
    public:
        PlayerSession(uint32_t playerId, uint32_t connectionId, const std::string& username);
        ~PlayerSession() = default;

        uint32_t GetPlayerId() const     { return m_PlayerId; }
        uint32_t GetAccountId() const    { return m_AccountId; }
        uint32_t GetConnectionId() const { return m_ConnectionId; }
        const std::string& GetUsername() const { return m_Username; }

        PlayerStats&    GetStats()    { return m_Stats; }
        PlayerPosition& GetPosition() { return m_Position; }

        const PlayerStats&    GetStats() const    { return m_Stats; }
        const PlayerPosition& GetPosition() const { return m_Position; }

        // MMO PlayerState (full in-memory state for combat, stats, buffs, etc.)
        PlayerState&       GetState()       { return m_State; }
        const PlayerState& GetState() const { return m_State; }

        void SetPosition(float x, float y, float z);
        void SetDirection(float dx, float dz);

        bool IsAlive() const { return m_State.CurrentHP > 0; }

        void TakeDamage(int32_t damage);
        void Heal(int32_t amount);

        // Sync legacy PlayerStats from PlayerState (for packet compat)
        void SyncStatsFromState();

        // Movement timestamp for anti-speed-hack
        void SetLastMoveTime(uint64_t timestamp) { m_LastMoveTimestamp = timestamp; }
        uint64_t GetLastMoveTime() const { return m_LastMoveTimestamp; }

        void SetLastMovePosition(float x, float y, float z);
        void GetLastMovePosition(float& x, float& y, float& z) const;

        // Map tracking
        void SetMapId(uint32_t mapId) { m_MapId = mapId; }
        uint32_t GetMapId() const { return m_MapId; }

        // Channel tracking
        void SetChannelId(uint32_t channelId) { m_ChannelId = channelId; }
        uint32_t GetChannelId() const { return m_ChannelId; }

        void SetAccountId(uint32_t accountId) { m_AccountId = accountId; }

    private:
        uint32_t    m_PlayerId;
        uint32_t    m_AccountId = 0;
        uint32_t    m_ConnectionId;
        std::string m_Username;

        PlayerStats    m_Stats;
        PlayerPosition m_Position;
        PlayerState    m_State;      // Full MMO state
        uint32_t       m_MapId = 1;
        uint32_t       m_ChannelId = 0;

        // Anti-cheat tracking
        uint64_t m_LastMoveTimestamp = 0;
        float    m_LastX = 0.0f;
        float    m_LastY = 0.0f;
        float    m_LastZ = 0.0f;
    };
}
