#pragma once

#include "Homec/GameServer/Game/DropModifierService.h"
#include "Homec/GameServer/Game/LootTableService.h"
#include "Homec/GameServer/Game/PlayerFarmStateService.h"
#include "Homec/GameServer/Network/PacketBuffer.h"

#include <array>
#include <atomic>
#include <functional>
#include <mutex>
#include <random>
#include <unordered_map>

namespace Homec::GameServer::Database { class DatabasePool; }
namespace Homec::GameServer::Game { class PlayerSession; }

namespace Homec::GameServer::Game
{
    struct LootBox
    {
        uint32_t EntityId = 0;
        uint32_t SourceMonsterEntityId = 0;
        uint32_t SourceMonsterTypeId = 0;
        uint32_t OwnerPlayerId = 0;
        uint32_t OwnerAccountId = 0;
        uint32_t OwnerPartyId = 0;
        uint32_t KillerPlayerId = 0;
        uint32_t MapId = 1;
        uint32_t ChannelId = 0;
        WorldPosition Position;
        uint64_t CreatedAtMs = 0;
        uint64_t ExpiresAtMs = 0;
        LootBoxState State = LootBoxState::Active;
        std::array<LootBoxSlot, kMaxLootBoxSlots> Slots;
        uint32_t OpenedByPlayerId = 0;
        uint32_t AppliedDropModifierBps = 10000;
        uint32_t SourceAreaId = 0;
        uint32_t SpawnGroupId = 0;
        uint32_t SpawnPointId = 0;
        uint32_t GridCellId = 0;
        std::string FarmAreaKey;
    };

    class LootBoxService
    {
    public:
        using SendToPlayerFunc = std::function<void(uint32_t playerId, Network::PacketBuffer& packet)>;
        using BroadcastToNearbyFunc = std::function<void(uint32_t mapId, float x, float z, float radius,
                                                         Network::PacketBuffer& packet,
                                                         uint32_t excludePlayerId,
                                                         uint32_t channelId)>;

        LootBoxService();

        void SetDBPool(Database::DatabasePool* db) { m_DBPool = db; }
        void SetLootTableService(LootTableService* service) { m_LootTables = service; }
        void SetDropModifierService(DropModifierService* service) { m_DropModifiers = service; }
        void SetFarmStateService(PlayerFarmStateService* service) { m_FarmStates = service; }
        void SetSendToPlayer(SendToPlayerFunc func) { m_SendToPlayer = std::move(func); }
        void SetBroadcastToNearby(BroadcastToNearbyFunc func) { m_BroadcastToNearby = std::move(func); }

        const LootConfig& GetConfig() const { return m_Config; }
        LootConfig& MutableConfig() { return m_Config; }

        uint32_t SpawnForMonsterDeath(const MonsterDeathLootContext& context);
        void Update(float deltaTime);

        void SendActiveLootBoxesToPlayer(const PlayerSession& player);
        void OpenLootBox(PlayerSession& player, uint32_t lootBoxEntityId);
        void ClaimSlot(PlayerSession& player, uint32_t lootBoxEntityId, uint8_t slotIndex);
        void ClaimAll(PlayerSession& player, uint32_t lootBoxEntityId);

    private:
        struct InventoryAddResult
        {
            bool Success = false;
            LootBoxClaimReason Reason = LootBoxClaimReason::Success;
            uint32_t InventorySlot = 0;
        };

        static uint64_t NowMs();
        WorldPosition ApplySpawnOffset(const WorldPosition& deathPosition);
        bool IsExpired(const LootBox& box, uint64_t nowMs) const;
        bool IsAuthorized(const LootBox& box, const PlayerSession& player, uint64_t nowMs) const;
        bool IsCloseEnough(const LootBox& box, const PlayerSession& player) const;
        bool IsBoxEmpty(const LootBox& box) const;

        InventoryAddResult TryAddItemToInventory(uint32_t playerId,
                                                 uint32_t itemTemplateId,
                                                 uint16_t quantity) const;

        void SendSpawnToPlayer(uint32_t playerId, const LootBox& box, uint64_t nowMs);
        void BroadcastSpawn(const LootBox& box, uint64_t nowMs);
        void BroadcastDespawn(const LootBox& box, LootBoxDespawnReason reason);
        void SendContent(uint32_t playerId, const LootBox& box, uint64_t nowMs);
        void SendSlotUpdated(uint32_t playerId, uint32_t lootBoxEntityId, const LootBoxSlot& slot);
        void SendClaimResult(uint32_t playerId,
                             uint32_t lootBoxEntityId,
                             bool success,
                             LootBoxClaimReason reason);
        void SendInventoryUpdate(uint32_t playerId,
                                 uint32_t inventorySlot,
                                 uint32_t itemTemplateId,
                                 uint16_t quantity);

        Database::DatabasePool* m_DBPool = nullptr;
        LootTableService* m_LootTables = nullptr;
        DropModifierService* m_DropModifiers = nullptr;
        PlayerFarmStateService* m_FarmStates = nullptr;
        SendToPlayerFunc m_SendToPlayer;
        BroadcastToNearbyFunc m_BroadcastToNearby;

        LootConfig m_Config;
        std::atomic<uint32_t> m_NextEntityId{0x70000000u};
        std::mutex m_Mutex;
        std::unordered_map<uint32_t, LootBox> m_Boxes;
        std::mt19937 m_Rng;
    };
}
