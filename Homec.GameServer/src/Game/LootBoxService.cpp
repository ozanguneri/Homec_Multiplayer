#include "Homec/GameServer/Game/LootBoxService.h"
#include "Homec/GameServer/Database/DatabasePool.h"
#include "Homec/GameServer/Game/PlayerSession.h"
#include "Homec/GameServer/Log/Logger.h"
#include "Homec/GameServer/Protocol/Packets.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace Homec::GameServer::Game
{
    namespace
    {
        constexpr float kLootBroadcastRange = 200.0f;

        uint32_t ToU32(const std::string& value, uint32_t fallback = 0)
        {
            if (value.empty()) return fallback;
            return static_cast<uint32_t>(std::stoul(value));
        }
    }

    LootBoxService::LootBoxService()
        : m_Rng(std::random_device{}())
    {
    }

    uint64_t LootBoxService::NowMs()
    {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }

    WorldPosition LootBoxService::ApplySpawnOffset(const WorldPosition& deathPosition)
    {
        std::uniform_real_distribution<float> angleDist(0.0f, 6.28318530718f);
        std::uniform_real_distribution<float> radiusDist(
            m_Config.LootBoxSpawnOffsetMin, m_Config.LootBoxSpawnOffsetMax);

        const float angle = angleDist(m_Rng);
        const float radius = radiusDist(m_Rng);

        WorldPosition result = deathPosition;
        result.X += std::cos(angle) * radius;
        result.Z += std::sin(angle) * radius;
        return result;
    }

    uint32_t LootBoxService::SpawnForMonsterDeath(const MonsterDeathLootContext& context)
    {
        if (context.OwnerPlayerId == 0 || context.SourceMonsterTypeId == 0)
            return 0;

        const uint64_t now = NowMs();
        const uint32_t recoverySeconds = m_DropModifiers ? m_DropModifiers->GetMaxRecoverySeconds() : 1800;

        PlayerFarmState farmState;
        if (m_FarmStates)
        {
            farmState = m_FarmStates->UpdateOnMonsterKill(
                context, now, recoverySeconds, m_Config.FarmGridSize);
        }
        else
        {
            farmState.PlayerId = context.OwnerPlayerId;
            farmState.AccountId = context.OwnerAccountId;
            farmState.MapId = context.MapId;
            farmState.FarmAreaKey = PlayerFarmStateService::BuildFarmAreaKey(context, m_Config.FarmGridSize);
        }

        const uint32_t lootTableId = m_LootTables
            ? m_LootTables->GetLootTableIdForMonster(context.SourceMonsterTypeId)
            : 0;

        const uint32_t modifierBps = m_DropModifiers
            ? m_DropModifiers->GetModifierForKill(context, farmState, lootTableId)
            : m_Config.DefaultDropModifierBps;

        if (m_FarmStates)
            m_FarmStates->SetCurrentModifier(context.OwnerPlayerId, context.OwnerAccountId,
                                             context.MapId, farmState.FarmAreaKey, modifierBps);

        LootRollResult roll;
        if (m_LootTables)
            roll = m_LootTables->RollLoot(context.SourceMonsterTypeId, modifierBps, m_Config.MaxLootBoxSlots);
        roll.ModifierBps = modifierBps;

        if (roll.Items.empty() && !m_Config.SpawnEmptyLootBoxes)
        {
            LOG_DEBUG("LootBox",
                "No loot box spawned: empty roll monsterType=" +
                std::to_string(context.SourceMonsterTypeId) +
                " owner=" + std::to_string(context.OwnerPlayerId) +
                " farmArea=" + farmState.FarmAreaKey);
            return 0;
        }

        LootBox box;
        box.EntityId = m_NextEntityId.fetch_add(1);
        box.SourceMonsterEntityId = context.SourceMonsterEntityId;
        box.SourceMonsterTypeId = context.SourceMonsterTypeId;
        box.OwnerPlayerId = context.OwnerPlayerId;
        box.OwnerAccountId = context.OwnerAccountId;
        box.OwnerPartyId = context.OwnerPartyId;
        box.KillerPlayerId = context.KillerPlayerId != 0 ? context.KillerPlayerId : context.OwnerPlayerId;
        box.MapId = context.MapId;
        box.ChannelId = context.ChannelId;
        box.Position = ApplySpawnOffset(context.DeathPosition);
        box.CreatedAtMs = now;
        box.ExpiresAtMs = now + static_cast<uint64_t>(m_Config.LootBoxLifetimeSeconds) * 1000ULL;
        box.State = LootBoxState::Active;
        box.AppliedDropModifierBps = modifierBps;
        box.SourceAreaId = context.SpawnAreaId;
        box.SpawnGroupId = context.SpawnGroupId;
        box.SpawnPointId = context.SpawnPointId;
        box.GridCellId = context.GridCellId;
        box.FarmAreaKey = farmState.FarmAreaKey;

        for (uint8_t i = 0; i < kMaxLootBoxSlots; ++i)
            box.Slots[i].SlotIndex = i;

        for (size_t i = 0; i < roll.Items.size() && i < box.Slots.size(); ++i)
        {
            box.Slots[i].ItemTemplateId = roll.Items[i].ItemTemplateId;
            box.Slots[i].Quantity = roll.Items[i].Quantity;
            box.Slots[i].Rarity = roll.Items[i].Rarity;
        }

        {
            std::lock_guard lock(m_Mutex);
            m_Boxes[box.EntityId] = box;
        }

        LOG_DEBUG("LootBox",
            "Spawned lootBox=" + std::to_string(box.EntityId) +
            " monsterType=" + std::to_string(context.SourceMonsterTypeId) +
            " lootTable=" + std::to_string(roll.LootTableId) +
            " owner=" + std::to_string(context.OwnerPlayerId) +
            " modifierBps=" + std::to_string(modifierBps) +
            " farmArea=" + farmState.FarmAreaKey +
            " slots=" + std::to_string(roll.Items.size()));

        BroadcastSpawn(box, now);
        return box.EntityId;
    }

    bool LootBoxService::IsExpired(const LootBox& box, uint64_t nowMs) const
    {
        return box.ExpiresAtMs != 0 && nowMs >= box.ExpiresAtMs;
    }

    bool LootBoxService::IsAuthorized(const LootBox& box, const PlayerSession& player, uint64_t) const
    {
        return player.GetPlayerId() == box.OwnerPlayerId;
    }

    bool LootBoxService::IsCloseEnough(const LootBox& box, const PlayerSession& player) const
    {
        const auto& pos = player.GetPosition();
        const float dx = pos.X - box.Position.X;
        const float dy = pos.Y - box.Position.Y;
        const float dz = pos.Z - box.Position.Z;
        const float distSq = dx * dx + dy * dy + dz * dz;
        return distSq <= m_Config.LootBoxOpenDistance * m_Config.LootBoxOpenDistance;
    }

    bool LootBoxService::IsBoxEmpty(const LootBox& box) const
    {
        for (const auto& slot : box.Slots)
        {
            if (slot.HasItem())
                return false;
        }
        return true;
    }

    void LootBoxService::Update(float)
    {
        const uint64_t now = NowMs();
        std::vector<LootBox> expired;

        {
            std::lock_guard lock(m_Mutex);
            for (auto it = m_Boxes.begin(); it != m_Boxes.end(); )
            {
                LootBox& box = it->second;
                if ((box.State == LootBoxState::Active || box.State == LootBoxState::Opened) &&
                    IsExpired(box, now))
                {
                    box.State = LootBoxState::Expired;
                    expired.push_back(box);
                    it = m_Boxes.erase(it);
                    continue;
                }
                ++it;
            }
        }

        for (const auto& box : expired)
        {
            LOG_DEBUG("LootBox", "Expired lootBox=" + std::to_string(box.EntityId));
            BroadcastDespawn(box, LootBoxDespawnReason::Expired);
        }
    }

    void LootBoxService::SendActiveLootBoxesToPlayer(const PlayerSession& player)
    {
        const uint64_t now = NowMs();
        std::vector<LootBox> boxes;

        {
            std::lock_guard lock(m_Mutex);
            for (const auto& [entityId, box] : m_Boxes)
            {
                if (box.MapId != player.GetMapId() || box.ChannelId != player.GetChannelId())
                    continue;
                if (box.State != LootBoxState::Active && box.State != LootBoxState::Opened)
                    continue;
                if (IsExpired(box, now))
                    continue;
                boxes.push_back(box);
            }
        }

        for (const auto& box : boxes)
            SendSpawnToPlayer(player.GetPlayerId(), box, now);
    }

    void LootBoxService::OpenLootBox(PlayerSession& player, uint32_t lootBoxEntityId)
    {
        const uint64_t now = NowMs();
        LootBox box;
        LootBoxClaimReason failReason = LootBoxClaimReason::Success;
        bool ok = false;

        {
            std::lock_guard lock(m_Mutex);
            auto it = m_Boxes.find(lootBoxEntityId);
            if (it == m_Boxes.end())
            {
                failReason = LootBoxClaimReason::BoxNotFound;
            }
            else if (it->second.State != LootBoxState::Active && it->second.State != LootBoxState::Opened)
            {
                failReason = LootBoxClaimReason::Expired;
            }
            else if (IsExpired(it->second, now))
            {
                it->second.State = LootBoxState::Expired;
                box = it->second;
                m_Boxes.erase(it);
                failReason = LootBoxClaimReason::Expired;
            }
            else if (!player.IsAlive())
            {
                failReason = LootBoxClaimReason::InvalidPlayer;
            }
            else if (!IsAuthorized(it->second, player, now))
            {
                failReason = LootBoxClaimReason::NotOwner;
            }
            else if (!IsCloseEnough(it->second, player))
            {
                failReason = LootBoxClaimReason::TooFar;
            }
            else
            {
                it->second.State = LootBoxState::Opened;
                it->second.OpenedByPlayerId = player.GetPlayerId();
                box = it->second;
                ok = true;
            }
        }

        if (!ok)
        {
            SendClaimResult(player.GetPlayerId(), lootBoxEntityId, false, failReason);
            if (failReason == LootBoxClaimReason::Expired && box.EntityId != 0)
                BroadcastDespawn(box, LootBoxDespawnReason::Expired);
            return;
        }

        SendContent(player.GetPlayerId(), box, now);
    }

    LootBoxService::InventoryAddResult LootBoxService::TryAddItemToInventory(
        uint32_t playerId,
        uint32_t itemTemplateId,
        uint16_t quantity) const
    {
        InventoryAddResult result;
        if (!m_DBPool || playerId == 0 || itemTemplateId == 0 || quantity == 0)
        {
            result.Reason = LootBoxClaimReason::InvalidPlayer;
            return result;
        }

        auto countResult = m_DBPool->Execute(
            "SELECT COUNT(*) FROM character_items WHERE character_id = $1 AND is_equipped = FALSE",
            { std::to_string(playerId) });

        uint32_t count = 0;
        if (countResult.Success && countResult.RowCount > 0 && !countResult.Rows[0].empty())
            count = ToU32(countResult.Rows[0][0]);

        if (count >= m_Config.InventoryCapacity)
        {
            result.Reason = LootBoxClaimReason::InventoryFull;
            return result;
        }

        auto insertResult = m_DBPool->Execute(
            "INSERT INTO character_items (character_id, item_id, is_equipped, slot_type, quantity) "
            "SELECT $1, id, FALSE, COALESCE(equip_slot, 0), $3 "
            "FROM items WHERE id = $2 "
            "RETURNING id",
            { std::to_string(playerId), std::to_string(itemTemplateId), std::to_string(quantity) });

        if (!insertResult.Success || insertResult.RowCount == 0)
        {
            result.Reason = LootBoxClaimReason::InventoryFull;
            return result;
        }

        result.Success = true;
        result.Reason = LootBoxClaimReason::Success;
        result.InventorySlot = count;
        return result;
    }

    void LootBoxService::ClaimSlot(PlayerSession& player, uint32_t lootBoxEntityId, uint8_t slotIndex)
    {
        const uint64_t now = NowMs();
        LootBoxClaimReason reason = LootBoxClaimReason::Success;
        LootBoxSlot updatedSlot;
        LootBox consumedBox;
        InventoryAddResult addResult;
        bool success = false;
        bool consumed = false;
        bool expired = false;

        {
            std::lock_guard lock(m_Mutex);
            auto it = m_Boxes.find(lootBoxEntityId);
            if (it == m_Boxes.end())
            {
                reason = LootBoxClaimReason::BoxNotFound;
            }
            else if (slotIndex >= kMaxLootBoxSlots)
            {
                reason = LootBoxClaimReason::InvalidSlot;
            }
            else if (IsExpired(it->second, now))
            {
                it->second.State = LootBoxState::Expired;
                consumedBox = it->second;
                m_Boxes.erase(it);
                reason = LootBoxClaimReason::Expired;
                expired = true;
            }
            else if (!player.IsAlive())
            {
                reason = LootBoxClaimReason::InvalidPlayer;
            }
            else if (!IsAuthorized(it->second, player, now))
            {
                reason = LootBoxClaimReason::NotOwner;
            }
            else if (!IsCloseEnough(it->second, player))
            {
                reason = LootBoxClaimReason::TooFar;
            }
            else
            {
                LootBox& box = it->second;
                LootBoxSlot& slot = box.Slots[slotIndex];
                if (slot.IsClaimed)
                {
                    reason = LootBoxClaimReason::AlreadyClaimed;
                }
                else if (!slot.HasItem())
                {
                    reason = LootBoxClaimReason::EmptySlot;
                }
                else
                {
                    addResult = TryAddItemToInventory(player.GetPlayerId(), slot.ItemTemplateId, slot.Quantity);
                    if (!addResult.Success)
                    {
                        reason = addResult.Reason;
                    }
                    else
                    {
                        slot.IsClaimed = true;
                        slot.ClaimedBy = player.GetPlayerId();
                        slot.ClaimedAtMs = now;
                        updatedSlot = slot;
                        success = true;

                        if (IsBoxEmpty(box))
                        {
                            box.State = LootBoxState::Consumed;
                            consumedBox = box;
                            consumed = true;
                            m_Boxes.erase(it);
                        }
                    }
                }
            }
        }

        if (success)
        {
            SendInventoryUpdate(player.GetPlayerId(), addResult.InventorySlot,
                                updatedSlot.ItemTemplateId, updatedSlot.Quantity);
            SendSlotUpdated(player.GetPlayerId(), lootBoxEntityId, updatedSlot);
        }

        SendClaimResult(player.GetPlayerId(), lootBoxEntityId, success, reason);

        if (consumed)
            BroadcastDespawn(consumedBox, LootBoxDespawnReason::Emptied);
        if (expired)
            BroadcastDespawn(consumedBox, LootBoxDespawnReason::Expired);
    }

    void LootBoxService::ClaimAll(PlayerSession& player, uint32_t lootBoxEntityId)
    {
        const uint64_t now = NowMs();
        std::vector<LootBoxSlot> updatedSlots;
        std::vector<InventoryAddResult> addResults;
        LootBox boxForUpdates;
        LootBox consumedBox;
        LootBoxClaimReason finalReason = LootBoxClaimReason::Success;
        bool anySuccess = false;
        bool consumed = false;
        bool expired = false;

        {
            std::lock_guard lock(m_Mutex);
            auto it = m_Boxes.find(lootBoxEntityId);
            if (it == m_Boxes.end())
            {
                finalReason = LootBoxClaimReason::BoxNotFound;
            }
            else if (IsExpired(it->second, now))
            {
                it->second.State = LootBoxState::Expired;
                consumedBox = it->second;
                m_Boxes.erase(it);
                finalReason = LootBoxClaimReason::Expired;
                expired = true;
            }
            else if (!player.IsAlive())
            {
                finalReason = LootBoxClaimReason::InvalidPlayer;
            }
            else if (!IsAuthorized(it->second, player, now))
            {
                finalReason = LootBoxClaimReason::NotOwner;
            }
            else if (!IsCloseEnough(it->second, player))
            {
                finalReason = LootBoxClaimReason::TooFar;
            }
            else
            {
                LootBox& box = it->second;
                boxForUpdates = box;

                for (auto& slot : box.Slots)
                {
                    if (!slot.HasItem())
                        continue;

                    InventoryAddResult add = TryAddItemToInventory(
                        player.GetPlayerId(), slot.ItemTemplateId, slot.Quantity);
                    if (!add.Success)
                    {
                        finalReason = add.Reason;
                        LOG_DEBUG("LootBox",
                            "TakeAll stopped lootBox=" + std::to_string(lootBoxEntityId) +
                            " player=" + std::to_string(player.GetPlayerId()) +
                            " reason=" + std::to_string(static_cast<uint8_t>(add.Reason)));
                        break;
                    }

                    slot.IsClaimed = true;
                    slot.ClaimedBy = player.GetPlayerId();
                    slot.ClaimedAtMs = now;
                    updatedSlots.push_back(slot);
                    addResults.push_back(add);
                    anySuccess = true;
                }

                if (IsBoxEmpty(box))
                {
                    box.State = LootBoxState::Consumed;
                    consumedBox = box;
                    consumed = true;
                    m_Boxes.erase(it);
                }
            }
        }

        for (size_t i = 0; i < updatedSlots.size(); ++i)
        {
            SendInventoryUpdate(player.GetPlayerId(), addResults[i].InventorySlot,
                                updatedSlots[i].ItemTemplateId, updatedSlots[i].Quantity);
            SendSlotUpdated(player.GetPlayerId(), lootBoxEntityId, updatedSlots[i]);
        }

        SendClaimResult(player.GetPlayerId(), lootBoxEntityId, anySuccess, finalReason);

        if (consumed)
            BroadcastDespawn(consumedBox, LootBoxDespawnReason::Emptied);
        if (expired)
            BroadcastDespawn(consumedBox, LootBoxDespawnReason::Expired);
    }

    void LootBoxService::SendSpawnToPlayer(uint32_t playerId, const LootBox& box, uint64_t nowMs)
    {
        if (!m_SendToPlayer) return;

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_LOOT_BOX_SPAWNED);
        Protocol::SMsgLootBoxSpawned spawn;
        spawn.EntityId = box.EntityId;
        spawn.PosX = box.Position.X;
        spawn.PosY = box.Position.Y;
        spawn.PosZ = box.Position.Z;
        spawn.RemainingLifetimeMs = box.ExpiresAtMs > nowMs
            ? static_cast<uint32_t>(box.ExpiresAtMs - nowMs)
            : 0;
        pkt.WriteStruct(spawn);
        pkt.WriteString(kLootBoxResourceId);
        m_SendToPlayer(playerId, pkt);
    }

    void LootBoxService::BroadcastSpawn(const LootBox& box, uint64_t nowMs)
    {
        if (!m_BroadcastToNearby) return;

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_LOOT_BOX_SPAWNED);
        Protocol::SMsgLootBoxSpawned spawn;
        spawn.EntityId = box.EntityId;
        spawn.PosX = box.Position.X;
        spawn.PosY = box.Position.Y;
        spawn.PosZ = box.Position.Z;
        spawn.RemainingLifetimeMs = box.ExpiresAtMs > nowMs
            ? static_cast<uint32_t>(box.ExpiresAtMs - nowMs)
            : 0;
        pkt.WriteStruct(spawn);
        pkt.WriteString(kLootBoxResourceId);
        m_BroadcastToNearby(box.MapId, box.Position.X, box.Position.Z,
                            kLootBroadcastRange, pkt, 0, box.ChannelId);
    }

    void LootBoxService::BroadcastDespawn(const LootBox& box, LootBoxDespawnReason reason)
    {
        if (!m_BroadcastToNearby) return;

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_LOOT_BOX_DESPAWNED);
        Protocol::SMsgLootBoxDespawned despawn;
        despawn.EntityId = box.EntityId;
        despawn.Reason = static_cast<uint8_t>(reason);
        pkt.WriteStruct(despawn);
        m_BroadcastToNearby(box.MapId, box.Position.X, box.Position.Z,
                            kLootBroadcastRange, pkt, 0, box.ChannelId);
    }

    void LootBoxService::SendContent(uint32_t playerId, const LootBox& box, uint64_t nowMs)
    {
        if (!m_SendToPlayer) return;

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_LOOT_BOX_CONTENT);
        pkt.WriteUInt32(box.EntityId);
        pkt.WriteUInt32(box.ExpiresAtMs > nowMs ? static_cast<uint32_t>(box.ExpiresAtMs - nowMs) : 0);
        pkt.WriteUInt8(static_cast<uint8_t>(kMaxLootBoxSlots));
        for (const auto& slot : box.Slots)
        {
            pkt.WriteUInt8(slot.SlotIndex);
            pkt.WriteUInt32(slot.IsClaimed ? 0 : slot.ItemTemplateId);
            pkt.WriteUInt16(slot.IsClaimed ? 0 : slot.Quantity);
            pkt.WriteUInt8(slot.Rarity);
            pkt.WriteUInt8(slot.IsClaimed ? 1 : 0);
        }
        m_SendToPlayer(playerId, pkt);
    }

    void LootBoxService::SendSlotUpdated(uint32_t playerId, uint32_t lootBoxEntityId, const LootBoxSlot& slot)
    {
        if (!m_SendToPlayer) return;

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_LOOT_BOX_SLOT_UPDATED);
        Protocol::SMsgLootBoxSlotUpdated update;
        update.LootBoxEntityId = lootBoxEntityId;
        update.SlotIndex = slot.SlotIndex;
        update.ItemTemplateId = slot.IsClaimed ? 0 : slot.ItemTemplateId;
        update.Quantity = slot.IsClaimed ? 0 : slot.Quantity;
        update.IsClaimed = slot.IsClaimed ? 1 : 0;
        pkt.WriteStruct(update);
        m_SendToPlayer(playerId, pkt);
    }

    void LootBoxService::SendClaimResult(uint32_t playerId,
                                         uint32_t lootBoxEntityId,
                                         bool success,
                                         LootBoxClaimReason reason)
    {
        if (!m_SendToPlayer) return;

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_LOOT_BOX_CLAIM_RESULT);
        Protocol::SMsgLootBoxClaimResult result;
        result.LootBoxEntityId = lootBoxEntityId;
        result.Success = success ? 1 : 0;
        result.Reason = static_cast<uint8_t>(reason);
        pkt.WriteStruct(result);
        m_SendToPlayer(playerId, pkt);
    }

    void LootBoxService::SendInventoryUpdate(uint32_t playerId,
                                             uint32_t inventorySlot,
                                             uint32_t itemTemplateId,
                                             uint16_t quantity)
    {
        if (!m_SendToPlayer) return;

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_INVENTORY_UPDATE);
        Protocol::SMsgInventoryUpdate inv;
        inv.SlotIndex = inventorySlot;
        inv.ItemId = itemTemplateId;
        inv.Quantity = quantity;
        pkt.WriteStruct(inv);
        m_SendToPlayer(playerId, pkt);
    }
}
