#pragma once
#include <cstdint>

namespace Homec::GameServer::Protocol
{
    // Packet header: [uint16 length][uint16 opcode][payload...]
    static constexpr uint16_t PACKET_HEADER_SIZE = 4;
    static constexpr uint16_t MAX_PACKET_SIZE = 8192;

    enum class Opcode : uint16_t
    {
        // ---- Client -> Server (0x0001 - 0x00FF) ----
        CMSG_AUTH_TOKEN         = 0x0001,
        CMSG_PING               = 0x0002,
        CMSG_DISCONNECT          = 0x0003,

        // Movement
        CMSG_MOVE               = 0x0010,
        CMSG_STOP_MOVE           = 0x0011,
        CMSG_JUMP               = 0x0012,

        // Combat
        CMSG_ATTACK             = 0x0020,
        CMSG_USE_SKILL          = 0x0021,

        // Chat
        CMSG_CHAT_MESSAGE       = 0x0030,

        // Inventory
        CMSG_USE_ITEM           = 0x0040,
        CMSG_DROP_ITEM          = 0x0041,
        CMSG_EQUIP_ITEM         = 0x0042,

        // Stats
        CMSG_ALLOCATE_STAT      = 0x0050,
        CMSG_ALLOCATE_SKILL_POINT = 0x0051,
        CMSG_ASSIGN_SKILL_SLOT  = 0x0052,

        // Loot boxes
        CMSG_OPEN_LOOT_BOX      = 0x0060,
        CMSG_CLAIM_LOOT_SLOT    = 0x0061,
        CMSG_CLAIM_LOOT_ALL     = 0x0062,

        // Survival actions
        CMSG_INTERACT           = 0x0070,
        CMSG_HARVEST            = 0x0071,
        CMSG_CRAFT              = 0x0072,
        CMSG_BUILD_PLACE        = 0x0073,
        CMSG_BUILD_REMOVE       = 0x0074,
        CMSG_CONTAINER_DEPOSIT  = 0x0075,
        CMSG_CONTAINER_WITHDRAW = 0x0076,

        // ---- Server -> Client (0x0100 - 0x01FF) ----
        SMSG_AUTH_RESULT        = 0x0100,
        SMSG_PONG               = 0x0101,
        SMSG_SERVER_MESSAGE     = 0x0102,

        // Movement
        SMSG_MOVE_UPDATE        = 0x0110,
        SMSG_PLAYER_SPAWN       = 0x0111,
        SMSG_PLAYER_DESPAWN     = 0x0112,

        // Combat
        SMSG_ATTACK_RESULT      = 0x0120,
        SMSG_DAMAGE_TAKEN       = 0x0121,
        SMSG_PLAYER_DEAD        = 0x0122,

        // Chat
        SMSG_CHAT_MESSAGE       = 0x0130,

        // Inventory
        SMSG_INVENTORY_UPDATE   = 0x0140,

        // Session control
        SMSG_FORCE_LOGOUT       = 0x0103,   // Account logged in from another location
        SMSG_DISCONNECT_NOTIFY  = 0x0104,   // Server-initiated graceful disconnect

        // Game Data (full character state)
        SMSG_INITIAL_DATA       = 0x0150,   // Full character data sent after auth
        SMSG_STAT_UPDATE        = 0x0151,   // Stat allocation changed
        SMSG_COMBAT_UPDATE      = 0x0152,   // HP/MP/Attack/Defense updated

        // Loot boxes
        SMSG_LOOT_BOX_SPAWNED       = 0x0160,
        SMSG_LOOT_BOX_DESPAWNED     = 0x0161,
        SMSG_LOOT_BOX_CONTENT       = 0x0162,
        SMSG_LOOT_BOX_SLOT_UPDATED  = 0x0163,
        SMSG_LOOT_BOX_CLAIM_RESULT  = 0x0164,

        // Monsters
        SMSG_MONSTER_SPAWN      = 0x0170,
        SMSG_MONSTER_DESPAWN    = 0x0171,

        // Survival world/state
        SMSG_WORLD_OBJECT_SPAWN   = 0x0180,
        SMSG_WORLD_OBJECT_DESPAWN = 0x0181,
        SMSG_WORLD_OBJECT_UPDATE  = 0x0182,
        SMSG_SURVIVAL_STATE_UPDATE = 0x0183,
        SMSG_CONTAINER_CONTENT     = 0x0184,

        // Error
        SMSG_ERROR              = 0x01FF,
    };

    inline const char* OpcodeToString(Opcode op)
    {
        switch (op)
        {
        case Opcode::CMSG_AUTH_TOKEN:      return "CMSG_AUTH_TOKEN";
        case Opcode::CMSG_PING:            return "CMSG_PING";
        case Opcode::CMSG_MOVE:            return "CMSG_MOVE";
        case Opcode::CMSG_ATTACK:          return "CMSG_ATTACK";
        case Opcode::CMSG_USE_SKILL:       return "CMSG_USE_SKILL";
        case Opcode::CMSG_CHAT_MESSAGE:    return "CMSG_CHAT_MESSAGE";
        case Opcode::SMSG_AUTH_RESULT:     return "SMSG_AUTH_RESULT";
        case Opcode::SMSG_PONG:            return "SMSG_PONG";
        case Opcode::SMSG_MOVE_UPDATE:     return "SMSG_MOVE_UPDATE";
        case Opcode::SMSG_ATTACK_RESULT:   return "SMSG_ATTACK_RESULT";
        case Opcode::SMSG_CHAT_MESSAGE:    return "SMSG_CHAT_MESSAGE";
        case Opcode::SMSG_FORCE_LOGOUT:     return "SMSG_FORCE_LOGOUT";
        case Opcode::SMSG_DISCONNECT_NOTIFY: return "SMSG_DISCONNECT_NOTIFY";
        case Opcode::SMSG_INITIAL_DATA:     return "SMSG_INITIAL_DATA";
        case Opcode::SMSG_STAT_UPDATE:      return "SMSG_STAT_UPDATE";
        case Opcode::SMSG_COMBAT_UPDATE:    return "SMSG_COMBAT_UPDATE";
        case Opcode::CMSG_ALLOCATE_STAT:   return "CMSG_ALLOCATE_STAT";
        case Opcode::CMSG_ALLOCATE_SKILL_POINT: return "CMSG_ALLOCATE_SKILL_POINT";
        case Opcode::CMSG_ASSIGN_SKILL_SLOT: return "CMSG_ASSIGN_SKILL_SLOT";
        case Opcode::CMSG_OPEN_LOOT_BOX:   return "CMSG_OPEN_LOOT_BOX";
        case Opcode::CMSG_CLAIM_LOOT_SLOT: return "CMSG_CLAIM_LOOT_SLOT";
        case Opcode::CMSG_CLAIM_LOOT_ALL:  return "CMSG_CLAIM_LOOT_ALL";
        case Opcode::CMSG_INTERACT:        return "CMSG_INTERACT";
        case Opcode::CMSG_HARVEST:         return "CMSG_HARVEST";
        case Opcode::CMSG_CRAFT:           return "CMSG_CRAFT";
        case Opcode::CMSG_BUILD_PLACE:     return "CMSG_BUILD_PLACE";
        case Opcode::CMSG_BUILD_REMOVE:    return "CMSG_BUILD_REMOVE";
        case Opcode::CMSG_CONTAINER_DEPOSIT: return "CMSG_CONTAINER_DEPOSIT";
        case Opcode::CMSG_CONTAINER_WITHDRAW: return "CMSG_CONTAINER_WITHDRAW";
        case Opcode::SMSG_LOOT_BOX_SPAWNED: return "SMSG_LOOT_BOX_SPAWNED";
        case Opcode::SMSG_LOOT_BOX_DESPAWNED: return "SMSG_LOOT_BOX_DESPAWNED";
        case Opcode::SMSG_LOOT_BOX_CONTENT: return "SMSG_LOOT_BOX_CONTENT";
        case Opcode::SMSG_LOOT_BOX_SLOT_UPDATED: return "SMSG_LOOT_BOX_SLOT_UPDATED";
        case Opcode::SMSG_LOOT_BOX_CLAIM_RESULT: return "SMSG_LOOT_BOX_CLAIM_RESULT";
        case Opcode::SMSG_MONSTER_SPAWN:    return "SMSG_MONSTER_SPAWN";
        case Opcode::SMSG_MONSTER_DESPAWN:  return "SMSG_MONSTER_DESPAWN";
        case Opcode::SMSG_WORLD_OBJECT_SPAWN: return "SMSG_WORLD_OBJECT_SPAWN";
        case Opcode::SMSG_WORLD_OBJECT_DESPAWN: return "SMSG_WORLD_OBJECT_DESPAWN";
        case Opcode::SMSG_WORLD_OBJECT_UPDATE: return "SMSG_WORLD_OBJECT_UPDATE";
        case Opcode::SMSG_SURVIVAL_STATE_UPDATE: return "SMSG_SURVIVAL_STATE_UPDATE";
        case Opcode::SMSG_CONTAINER_CONTENT: return "SMSG_CONTAINER_CONTENT";
        case Opcode::SMSG_ERROR:           return "SMSG_ERROR";
        default:                           return "UNKNOWN";
        }
    }
}
