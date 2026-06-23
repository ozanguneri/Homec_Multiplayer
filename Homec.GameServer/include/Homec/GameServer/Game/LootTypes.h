#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Homec::GameServer::Game
{
    struct WorldPosition
    {
        float X = 0.0f;
        float Y = 0.0f;
        float Z = 0.0f;
    };

    struct LootConfig
    {
        uint32_t LootBoxLifetimeSeconds = 10;
        uint32_t MaxLootBoxSlots = 6;
        float LootBoxOpenDistance = 3.0f;
        float LootBoxSpawnOffsetMin = 0.8f;
        float LootBoxSpawnOffsetMax = 1.5f;
        bool SpawnEmptyLootBoxes = false;
        float FarmGridSize = 30.0f;
        uint32_t DefaultDropModifierBps = 10000;
        uint32_t InventoryCapacity = 40;
        uint32_t LootAuditEnabled = 0;
    };

    inline constexpr uint32_t kMaxLootBoxSlots = 6;
    inline constexpr const char* kLootBoxResourceId = "monster_box";

    enum class LootBoxState : uint8_t
    {
        Active = 0,
        Opened = 1,
        Expired = 2,
        Consumed = 3,
    };

    enum class LootBoxDespawnReason : uint8_t
    {
        Expired = 0,
        Emptied = 1,
        Removed = 2,
        OwnerInvalid = 3,
        ServerCleanup = 4,
    };

    enum class LootBoxClaimReason : uint8_t
    {
        Success = 0,
        TooFar = 1,
        Expired = 2,
        AlreadyClaimed = 3,
        NotOwner = 4,
        InventoryFull = 5,
        InvalidSlot = 6,
        BoxNotFound = 7,
        BoxLocked = 8,
        InvalidPlayer = 9,
        EmptySlot = 10,
    };

    enum class LootBoxAccessMode : uint8_t
    {
        KillerOnly = 0,
        Party = 1,
        PublicAfterDelay = 2,
    };

    struct LootBoxSlot
    {
        uint8_t SlotIndex = 0;
        uint32_t ItemTemplateId = 0;
        uint16_t Quantity = 0;
        uint8_t Rarity = 0;
        uint8_t BindRule = 0;
        bool IsClaimed = false;
        uint32_t ClaimedBy = 0;
        uint64_t ClaimedAtMs = 0;

        bool HasItem() const
        {
            return ItemTemplateId != 0 && Quantity > 0 && !IsClaimed;
        }
    };

    struct LootRollItem
    {
        uint32_t ItemTemplateId = 0;
        uint16_t Quantity = 0;
        uint8_t Rarity = 0;
        int32_t Priority = 0;
        uint32_t BaseDropChanceBps = 0;
        uint32_t EffectiveDropChanceBps = 0;
    };

    struct LootRollResult
    {
        uint32_t LootTableId = 0;
        uint32_t ModifierBps = 10000;
        std::vector<LootRollItem> Items;
    };

    struct MonsterDeathLootContext
    {
        uint32_t SourceMonsterEntityId = 0;
        uint32_t SourceMonsterTypeId = 0;
        uint32_t OwnerPlayerId = 0;
        uint32_t OwnerAccountId = 0;
        uint32_t OwnerPartyId = 0;
        uint32_t KillerPlayerId = 0;
        uint32_t MapId = 1;
        uint32_t ChannelId = 0;
        uint32_t SpawnAreaId = 0;
        uint32_t SpawnGroupId = 0;
        uint32_t SpawnPointId = 0;
        uint32_t GridCellId = 0;
        WorldPosition DeathPosition;
    };

    struct PlayerFarmState
    {
        uint32_t PlayerId = 0;
        uint32_t AccountId = 0;
        uint32_t MapId = 0;
        std::string FarmAreaKey;
        uint64_t FirstSeenAtMs = 0;
        uint64_t LastSeenAtMs = 0;
        uint32_t AccumulatedSeconds = 0;
        uint32_t KillCount = 0;
        uint32_t CurrentModifierBps = 10000;
        bool Dirty = false;
    };

    struct DropModifierRule
    {
        uint32_t Id = 0;
        std::string Name;
        bool Enabled = true;
        std::string ScopeType = "global";
        uint32_t ScopeId = 0;
        uint32_t SameAreaDurationSeconds = 0;
        uint32_t KillCountThreshold = 0;
        uint32_t ModifierBps = 10000;
        uint32_t RecoverySeconds = 1800;
    };
}
