#pragma once
#include <cstdint>
#include <string>

namespace Homec::GameServer::Protocol
{
    // All packet payloads are POD where possible.
    // Strings are length-prefixed: [uint16 len][char data...]

#pragma pack(push, 1)

    struct PacketHeader
    {
        uint16_t Length;    // Total packet size including header
        uint16_t Opcode;
    };

    // ---- Client -> Server ----

    struct CMsgAuthToken
    {
        // Followed by a length-prefixed JWT string
    };

    struct CMsgPing
    {
        uint32_t ClientTime;
    };

    struct CMsgMove
    {
        float PosX;
        float PosY;
        float PosZ;
        float DirX;
        float DirZ;
        float Speed;
        uint32_t Timestamp;
    };

    struct CMsgAttack
    {
        uint32_t TargetEntityId;
        uint32_t SkillId;
    };

    struct CMsgChatMessage
    {
        uint8_t Channel;    // 0=say, 1=party, 2=guild, 3=whisper
        // Followed by length-prefixed string (message)
        // If whisper, preceded by length-prefixed string (target name)
    };

    struct CMsgUseItem
    {
        uint32_t SlotIndex;
        uint32_t TargetEntityId;
    };

    // ---- Server -> Client ----

    struct SMsgAuthResult
    {
        uint8_t  Success;       // 0 = fail, 1 = success
        uint32_t PlayerId;
        // Followed by length-prefixed error message if failed
    };

    struct SMsgPong
    {
        uint32_t ClientTime;
        uint32_t ServerTime;
    };

    struct SMsgMoveUpdate
    {
        uint32_t EntityId;
        float PosX;
        float PosY;
        float PosZ;
        float DirX;
        float DirZ;
        float Speed;
    };

    struct SMsgPlayerSpawn
    {
        uint32_t EntityId;
        float PosX;
        float PosY;
        float PosZ;
        uint16_t Level;
        uint32_t CurrentHP;
        uint32_t MaxHP;
        // Followed by length-prefixed name string
    };

    struct SMsgPlayerDespawn
    {
        uint32_t EntityId;
    };

    struct SMsgAttackResult
    {
        uint32_t AttackerId;
        uint32_t TargetId;
        uint32_t SkillId;
        int32_t  Damage;
        uint32_t TargetRemainingHP;
    };

    struct SMsgDamageTaken
    {
        uint32_t AttackerId;
        int32_t  Damage;
        uint32_t CurrentHP;
    };

    struct SMsgInventoryUpdate
    {
        uint32_t SlotIndex;
        uint32_t ItemId;
        uint16_t Quantity;
    };

    struct SMsgError
    {
        uint16_t ErrorCode;
        // Followed by length-prefixed error message
    };

    // Reason codes for force logout and disconnect notifications
    enum class DisconnectReason : uint8_t
    {
        Normal          = 0,
        LoginElsewhere  = 1,    // Same account logged in from another location
        ServerShutdown  = 2,
        Kicked          = 3,
    };

    // Sent to the OLD session when the same account logs in elsewhere.
    // Client shows dialog → user clicks OK → client closes.
    struct SMsgForceLogout
    {
        uint8_t Reason;     // DisconnectReason
        // Followed by length-prefixed reason message string
    };

    // Sent by the server before a graceful disconnect (shutdown, kick, etc.)
    struct SMsgDisconnectNotify
    {
        uint8_t Reason;     // DisconnectReason
        // Followed by length-prefixed reason message string
    };

    // ---- Game Data Packets ----

    // SMSG_INITIAL_DATA is composed dynamically using PacketBuffer writes.
    // Layout:
    //   [uint8  classType]
    //   [uint16 level]
    //   [uint32 experience (low 32)]
    //   [int32  currentHP]
    //   [int32  currentMP]
    //   [int32  totalHP]
    //   [int32  totalMP]
    //   [int32  totalAttack]
    //   [int32  totalDefense]
    //   [float  evasionChance]
    //   [int32  statPoints]
    //   [int32  hpPoints]
    //   [int32  mpPoints]
    //   [int32  str]
    //   [int32  dex]
    //   [int32  intStat]
    //   [float  posX]
    //   [float  posY]
    //   [float  posZ]
    //   [string mapName]
    //   [uint16 equipCount]
    //     for each: [int64 itemId][int32 weapDmg][int32 def][uint8 slot]
    //   [uint16 passiveCount]
    //     for each: [int64 passId][float atkPct][float defPct][float evaPct]
    //   [uint16 skillCount]
    //     for each: [int64 skillId][int32 baseDmg][float dmgPct][float cd]

    struct SMsgStatUpdate
    {
        int32_t StatPoints;
        int32_t HPPoints;
        int32_t MPPoints;
        int32_t STR;
        int32_t DEX;
        int32_t INT;
    };

    struct SMsgCombatUpdate
    {
        int32_t CurrentHP;
        int32_t CurrentMP;
        int32_t TotalHP;
        int32_t TotalMP;
        int32_t TotalAttack;
        int32_t TotalDefense;
    };

    struct CMsgAllocateStat
    {
        uint8_t StatType;   // 0=HP, 1=MP, 2=STR, 3=DEX, 4=INT
        uint8_t Points;     // How many points to allocate
    };

#pragma pack(pop)
}
