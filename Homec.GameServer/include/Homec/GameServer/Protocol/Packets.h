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

    struct CMsgOpenLootBox
    {
        uint32_t LootBoxEntityId;
    };

    struct CMsgAllocateSkillPoint
    {
        uint32_t SkillId;
    };

    struct CMsgAssignSkillSlot
    {
        uint32_t SkillId;
        uint8_t PageIndex;
        uint8_t SlotIndex;
    };

    struct CMsgClaimLootBoxSlot
    {
        uint32_t LootBoxEntityId;
        uint8_t SlotIndex;
    };

    struct CMsgClaimAllLootBox
    {
        uint32_t LootBoxEntityId;
    };

    struct CMsgInteract
    {
        uint32_t TargetObjectId;
        uint8_t InteractionType;
    };

    struct CMsgHarvest
    {
        uint32_t TargetObjectId;
        uint32_t ToolItemId;
    };

    struct CMsgCraft
    {
        uint32_t RecipeId;
        uint16_t Quantity;
    };

    struct CMsgBuildPlace
    {
        uint32_t BuildableTemplateId;
        float PosX;
        float PosY;
        float PosZ;
        float RotY;
    };

    struct CMsgBuildRemove
    {
        uint32_t WorldObjectId;
    };

    struct CMsgContainerTransfer
    {
        uint32_t WorldObjectId;
        uint32_t ItemTemplateId;
        uint16_t Quantity;
    };

    static_assert(sizeof(CMsgCraft) == 6, "CMsgCraft wire size must remain 6 bytes");
    static_assert(sizeof(CMsgContainerTransfer) == 10, "CMsgContainerTransfer wire size must remain 10 bytes");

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

    struct SMsgLootBoxSpawned
    {
        uint32_t EntityId;
        float PosX;
        float PosY;
        float PosZ;
        uint32_t RemainingLifetimeMs;
        // Followed by length-prefixed model/resource id string.
    };

    struct SMsgLootBoxDespawned
    {
        uint32_t EntityId;
        uint8_t Reason;
    };

    struct SMsgLootBoxSlotUpdated
    {
        uint32_t LootBoxEntityId;
        uint8_t SlotIndex;
        uint32_t ItemTemplateId; // 0 = empty
        uint16_t Quantity;
        uint8_t IsClaimed;
    };

    struct SMsgLootBoxClaimResult
    {
        uint32_t LootBoxEntityId;
        uint8_t Success;
        uint8_t Reason;
    };

    struct SMsgMonsterDespawn
    {
        uint32_t EntityId;
    };

    struct SMsgWorldObjectSpawn
    {
        uint32_t WorldObjectId;
        uint32_t TemplateId;
        uint8_t ObjectType;
        uint8_t State;
        float PosX;
        float PosY;
        float PosZ;
        float RotY;
        uint32_t CurrentHealth;
        uint32_t MaxHealth;
    };

    struct SMsgWorldObjectDespawn
    {
        uint32_t WorldObjectId;
        uint8_t Reason;
    };

    struct SMsgWorldObjectUpdate
    {
        uint32_t WorldObjectId;
        uint8_t State;
        uint32_t CurrentHealth;
        float PosX;
        float PosY;
        float PosZ;
        float RotY;
    };

    struct SMsgSurvivalStateUpdate
    {
        uint32_t PlayerId;
        int32_t CurrentHP;
        int32_t MaxHP;
        int32_t Hunger;
        int32_t Thirst;
        int32_t Stamina;
        int32_t Temperature;
    };

    struct SMsgContainerContent
    {
        uint32_t WorldObjectId;
        uint16_t SlotCount;
        // Followed by SMsgContainerSlot entries.
    };

    struct SMsgContainerSlot
    {
        uint32_t SlotIndex;
        uint32_t ItemTemplateId;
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
    //   [int32  skillPoints]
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
    //     repeated:
    //       [uint64 itemId split as low/high uint32]
    //       [int32  weaponDamage]
    //       [int32  defense]
    //       [uint8  slotType]
    //       [string itemName]
    //       [string visualModelPath]
    //   [uint16 passiveCount]
    //     for each: [int64 passId][float atkPct][float defPct][float evaPct]
    //   [uint16 skillCount]
    //     for each:
    //       [int64 skillId][string code][string name][int32 classType]
    //       [int32 baseDmg][float dmgPct][float cd]
    //       [int32 reqLevel][int32 skillPointsRequired][int32 allocatedPoints]
    //       [int32 requiredLevel][int32 skillPointsRequired]
    //       [string animationPath][string iconPath]
    //       [int32 effectType][float effectChance][int32 effectBaseDamage]
    //       [float effectDamagePct][float effectDuration][float effectTickInterval]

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
