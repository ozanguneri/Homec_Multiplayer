#include "Homec/GameServer/Game/WorldManager.h"
#include "Homec/GameServer/Game/BuffSystem.h"
#include "Homec/GameServer/Game/StatSystem.h"
#include "Homec/GameServer/Network/NetworkServer.h"
#include "Homec/GameServer/Database/DatabasePool.h"
#include "Homec/GameServer/Database/AsyncDBQueue.h"
#include "Homec/GameServer/Cache/RedisCache.h"
#include "Homec/GameServer/Protocol/Packets.h"
#include "Homec/GameServer/Log/Logger.h"
#include <iostream>

namespace Homec::GameServer::Game
{
    WorldManager::WorldManager() = default;
    WorldManager::~WorldManager() = default;

    bool WorldManager::AddPlayer(uint32_t playerId, uint32_t connectionId,
                                  const std::string& username, uint32_t channelId)
    {
        std::unique_lock lock(m_PlayersMutex);

        if (m_Players.find(playerId) != m_Players.end())
        {
            LOG_WARN("World", "Player " + std::to_string(playerId) + " already in world");
            return false;
        }

        auto session = std::make_unique<PlayerSession>(playerId, connectionId, username);
        session->SetChannelId(channelId);

        // Load full player state from DB (stats, equipment, passives, skills)
        LoadPlayerStateFromDB(*session);

        // Send full character data to client
        SendInitialData(*session);

        // Set position from loaded state
        session->SetPosition(session->GetState().PosX, session->GetState().PosY, session->GetState().PosZ);
        session->SetLastMovePosition(session->GetState().PosX, session->GetState().PosY, session->GetState().PosZ);

        m_ConnToPlayer[connectionId] = playerId;
        m_Players[playerId] = std::move(session);

        std::cout << "[WORLD] === AddPlayer ==="
                  << " id=" << playerId
                  << " conn=" << connectionId
                  << " user=" << username
                  << " ch=" << channelId
                  << " totalPlayers=" << m_Players.size() << std::endl;

        // Dump all current players for diagnostics
        for (auto& [eid, es] : m_Players)
        {
            std::cout << "[WORLD]   Player id=" << eid
                      << " conn=" << es->GetConnectionId()
                      << " ch=" << es->GetChannelId()
                      << " map=" << es->GetMapId()
                      << " pos=(" << es->GetPosition().X
                      << "," << es->GetPosition().Y
                      << "," << es->GetPosition().Z << ")" << std::endl;
        }

        LOG_INFO("World", "Player " + username + " (id=" +
            std::to_string(playerId) + ") entered channel " + std::to_string(channelId));

        // Mark online in Redis
        if (m_Redis)
            m_Redis->SetPlayerOnline(playerId, connectionId);

        // Update channel player count in DB
        if (m_DBQueue)
        {
            m_DBQueue->Enqueue([channelId](Database::DatabasePool& pool)
            {
                pool.Execute(
                    "UPDATE channels SET current_players = current_players + 1 WHERE id = $1",
                    { std::to_string(channelId) });
            });
            std::cout << "[WORLD]   DB: current_players++ for channelId=" << channelId << std::endl;
        }

        auto* player = m_Players[playerId].get();

        // 1) Collect existing same-channel nearby players' spawn packets while lock is held
        std::vector<Network::PacketBuffer> existSpawnPkts;
        for (auto& [existId, existSession] : m_Players)
        {
            if (existId == playerId)
            {
                std::cout << "[WORLD]   Step1: skip self id=" << existId << std::endl;
                continue;
            }
            if (existSession->GetChannelId() != channelId)
            {
                std::cout << "[WORLD]   Step1: skip id=" << existId
                          << " ch=" << existSession->GetChannelId()
                          << " (want ch=" << channelId << ")" << std::endl;
                continue;
            }

            auto& pos = existSession->GetPosition();
            float dx = pos.X - player->GetPosition().X;
            float dz = pos.Z - player->GetPosition().Z;
            float distSq = dx * dx + dz * dz;
            if (distSq > NEARBY_RANGE * NEARBY_RANGE)
            {
                std::cout << "[WORLD]   Step1: skip id=" << existId
                          << " too far dist2=" << distSq << std::endl;
                continue;
            }

            std::cout << "[WORLD]   Step1: COLLECT id=" << existId
                      << " " << existSession->GetUsername()
                      << " dist2=" << distSq << std::endl;

            Network::PacketBuffer existPkt(Protocol::Opcode::SMSG_PLAYER_SPAWN);
            Protocol::SMsgPlayerSpawn existSpawn;
            existSpawn.EntityId  = existId;
            existSpawn.PosX      = pos.X;
            existSpawn.PosY      = pos.Y;
            existSpawn.PosZ      = pos.Z;
            existSpawn.Level     = existSession->GetStats().Level;
            existSpawn.CurrentHP = static_cast<uint32_t>(existSession->GetStats().CurrentHP);
            existSpawn.MaxHP     = static_cast<uint32_t>(existSession->GetStats().MaxHP);
            existPkt.WriteStruct(existSpawn);
            existPkt.WriteString(existSession->GetUsername());
            existSpawnPkts.push_back(std::move(existPkt));
        }
        std::cout << "[WORLD]   Step1 result: " << existSpawnPkts.size()
                  << " existing spawns collected" << std::endl;

        // 2) Prepare new player's spawn packet (still under lock)
        Network::PacketBuffer spawnPkt(Protocol::Opcode::SMSG_PLAYER_SPAWN);
        Protocol::SMsgPlayerSpawn spawn;
        spawn.EntityId = playerId;
        spawn.PosX = player->GetPosition().X;
        spawn.PosY = player->GetPosition().Y;
        spawn.PosZ = player->GetPosition().Z;
        spawn.Level = player->GetStats().Level;
        spawn.CurrentHP = static_cast<uint32_t>(player->GetStats().CurrentHP);
        spawn.MaxHP = static_cast<uint32_t>(player->GetStats().MaxHP);
        spawnPkt.WriteStruct(spawn);
        spawnPkt.WriteString(username);

        lock.unlock();

        // 3) Send existing players to the new player (outside lock)
        std::cout << "[WORLD]   Step3: sending " << existSpawnPkts.size()
                  << " spawn pkts to new player conn=" << connectionId << std::endl;
        for (auto& pkt : existSpawnPkts)
        {
            if (m_SendPacket)
                m_SendPacket(connectionId, pkt);
            else
                std::cout << "[WORLD]   Step3: ERROR m_SendPacket is null!" << std::endl;
        }

        // 4) Broadcast new player to all nearby same-channel players
        std::cout << "[WORLD]   Step4: BroadcastToNearby mapId=1"
                  << " pos=(" << spawn.PosX << "," << spawn.PosZ << ")"
                  << " exclude=" << playerId
                  << " ch=" << channelId << std::endl;
        BroadcastToNearby(1, spawn.PosX, spawn.PosZ, NEARBY_RANGE, spawnPkt, playerId, channelId);

        return true;
    }

    void WorldManager::RemovePlayer(uint32_t playerId)
    {
        std::unique_lock lock(m_PlayersMutex);

        auto it = m_Players.find(playerId);
        if (it == m_Players.end()) return;

        auto& player = it->second;
        uint32_t connId = player->GetConnectionId();
        uint32_t mapId = player->GetMapId();
        uint32_t channelId = player->GetChannelId();
        float px = player->GetPosition().X;
        float pz = player->GetPosition().Z;

        // Save position to DB async
        if (m_DBQueue)
        {
            float x = player->GetPosition().X;
            float y = player->GetPosition().Y;
            float z = player->GetPosition().Z;
            uint32_t pid = playerId;

            // Full save on logout (position + stats + combat cache)
            auto& state = player->GetState();
            int32_t hp = state.CurrentHP;
            int32_t mp = state.CurrentMP;
            uint16_t level = state.Level;
            uint64_t exp = state.Experience;

            m_DBQueue->Enqueue([pid, x, y, z, hp, mp, level, exp](Database::DatabasePool& pool)
            {
                pool.Execute(
                    "UPDATE characters SET pos_x=$1, pos_y=$2, pos_z=$3, "
                    "hp=$4, mp=$5, level=$6, experience=$7, "
                    "last_online_at=NOW() WHERE id=$8",
                    { std::to_string(x), std::to_string(y), std::to_string(z),
                      std::to_string(hp), std::to_string(mp),
                      std::to_string(level), std::to_string(exp),
                      std::to_string(pid) });
            });
        }

        // Mark offline in Redis
        if (m_Redis)
            m_Redis->SetPlayerOffline(playerId);

        // Update channel player count in DB
        if (m_DBQueue)
        {
            m_DBQueue->Enqueue([channelId](Database::DatabasePool& pool)
            {
                pool.Execute(
                    "UPDATE channels SET current_players = GREATEST(0, current_players - 1) WHERE id = $1",
                    { std::to_string(channelId) });
            });
        }

        m_ConnToPlayer.erase(connId);
        m_Players.erase(it);

        lock.unlock();

        // Notify same-channel players
        Network::PacketBuffer despawnPkt(Protocol::Opcode::SMSG_PLAYER_DESPAWN);
        Protocol::SMsgPlayerDespawn despawn;
        despawn.EntityId = playerId;
        despawnPkt.WriteStruct(despawn);

        BroadcastToNearby(mapId, px, pz, NEARBY_RANGE, despawnPkt, playerId, channelId);

        LOG_INFO("World", "Player " + std::to_string(playerId) + " removed from world");
    }

    PlayerSession* WorldManager::GetPlayer(uint32_t playerId)
    {
        std::shared_lock lock(m_PlayersMutex);
        auto it = m_Players.find(playerId);
        return (it != m_Players.end()) ? it->second.get() : nullptr;
    }

    PlayerSession* WorldManager::GetPlayerByConnection(uint32_t connectionId)
    {
        std::shared_lock lock(m_PlayersMutex);
        auto it = m_ConnToPlayer.find(connectionId);
        if (it == m_ConnToPlayer.end()) return nullptr;
        auto pit = m_Players.find(it->second);
        return (pit != m_Players.end()) ? pit->second.get() : nullptr;
    }

    size_t WorldManager::GetOnlineCount() const
    {
        std::shared_lock lock(m_PlayersMutex);
        return m_Players.size();
    }

    void WorldManager::Update(float deltaTime)
    {
        // Tick buffs, cooldowns, and regen for all online players
        {
            std::shared_lock lock(m_PlayersMutex);
            for (auto& [pid, session] : m_Players)
            {
                UpdatePlayerTimers(session->GetState(), deltaTime);
            }
        }

        // Periodic save of all player positions
        m_SaveTimer += deltaTime;
        if (m_SaveTimer >= SAVE_INTERVAL)
        {
            m_SaveTimer = 0.0f;

            std::shared_lock lock(m_PlayersMutex);
            for (auto& [pid, session] : m_Players)
            {
                SavePlayerPosition(pid);

                // Also save full state if dirty
                if (session->GetState().NeedsSave)
                {
                    SavePlayerFull(pid);
                    session->GetState().NeedsSave = false;
                }
            }
        }
    }

    void WorldManager::HandleMove(uint32_t playerId, float x, float y, float z,
                                    float dirX, float dirZ, float speed,
                                    uint32_t timestamp)
    {
        auto* player = GetPlayer(playerId);
        if (!player || !player->IsAlive()) return;

        auto result = m_MoveValidator.Validate(*player, x, y, z, timestamp);

        float finalX = result.CorrectedX;
        float finalY = result.CorrectedY;
        float finalZ = result.CorrectedZ;

        player->SetPosition(finalX, finalY, finalZ);
        player->SetDirection(dirX, dirZ);
        player->SetLastMovePosition(finalX, finalY, finalZ);
        player->SetLastMoveTime(timestamp);

        // Broadcast movement to nearby players
        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_MOVE_UPDATE);
        Protocol::SMsgMoveUpdate update;
        update.EntityId = playerId;
        update.PosX = finalX;
        update.PosY = finalY;
        update.PosZ = finalZ;
        update.DirX = dirX;
        update.DirZ = dirZ;
        update.Speed = speed;
        pkt.WriteStruct(update);

        BroadcastToNearby(player->GetMapId(), finalX, finalZ,
                          NEARBY_RANGE, pkt, playerId, player->GetChannelId());

        // If corrected, also send correction to the player
        if (!result.Valid)
        {
            Network::PacketBuffer corrPkt(Protocol::Opcode::SMSG_MOVE_UPDATE);
            Protocol::SMsgMoveUpdate corr;
            corr.EntityId = playerId;
            corr.PosX = finalX;
            corr.PosY = finalY;
            corr.PosZ = finalZ;
            corr.DirX = dirX;
            corr.DirZ = dirZ;
            corr.Speed = 0.0f;
            corrPkt.WriteStruct(corr);
            SendToPlayer(playerId, corrPkt);
        }
    }

    void WorldManager::HandleAttack(uint32_t playerId, uint32_t targetId, uint32_t skillId)
    {
        auto* attacker = GetPlayer(playerId);
        auto* target = GetPlayer(targetId);

        if (!attacker || !target) return;
        if (!attacker->IsAlive() || !target->IsAlive()) return;

        // Use CombatService for the full pipeline (RAM only, no DB)
        auto combatResult = m_CombatService.ProcessAttack(
            attacker->GetState(), target->GetState(), skillId);

        // Sync legacy stats for packet compat
        attacker->SyncStatsFromState();
        target->SyncStatsFromState();

        if (combatResult.FinalDamage == 0 && skillId != 0)
        {
            // Skill on cooldown — silently ignore
            return;
        }

        // Send attack result to attacker
        Network::PacketBuffer resultPkt(Protocol::Opcode::SMSG_ATTACK_RESULT);
        Protocol::SMsgAttackResult atk;
        atk.AttackerId = playerId;
        atk.TargetId = targetId;
        atk.SkillId = skillId;
        atk.Damage = combatResult.FinalDamage;
        atk.TargetRemainingHP = static_cast<uint32_t>(combatResult.TargetRemainingHP);
        resultPkt.WriteStruct(atk);
        SendToPlayer(playerId, resultPkt);

        // Send damage notification to target
        Network::PacketBuffer dmgPkt(Protocol::Opcode::SMSG_DAMAGE_TAKEN);
        Protocol::SMsgDamageTaken dmg;
        dmg.AttackerId = playerId;
        dmg.Damage = combatResult.FinalDamage;
        dmg.CurrentHP = static_cast<uint32_t>(combatResult.TargetRemainingHP);
        dmgPkt.WriteStruct(dmg);
        SendToPlayer(targetId, dmgPkt);

        // Check death
        if (combatResult.TargetDead)
        {
            Network::PacketBuffer deadPkt(Protocol::Opcode::SMSG_PLAYER_DEAD);
            Protocol::SMsgPlayerDespawn dead;
            dead.EntityId = targetId;
            deadPkt.WriteStruct(dead);

            BroadcastToNearby(target->GetMapId(),
                              target->GetPosition().X, target->GetPosition().Z,
                              NEARBY_RANGE, deadPkt, 0, target->GetChannelId());

            LOG_INFO("Combat", "Player " + std::to_string(targetId) +
                " killed by " + std::to_string(playerId) +
                " dmg=" + std::to_string(combatResult.FinalDamage) +
                (combatResult.Evaded ? " [EVADED]" : ""));
        }
    }

    void WorldManager::HandleChat(uint32_t playerId, uint8_t channel,
                                    const std::string& message)
    {
        auto* player = GetPlayer(playerId);
        if (!player) return;

        // Input validation
        if (message.empty() || message.size() > 256)
            return;

        Network::PacketBuffer chatPkt(Protocol::Opcode::SMSG_CHAT_MESSAGE);
        chatPkt.WriteUInt8(channel);
        chatPkt.WriteUInt32(playerId);
        chatPkt.WriteString(player->GetUsername());
        chatPkt.WriteString(message);

        if (channel == 0) // Say — broadcast to nearby same-channel players
        {
            BroadcastToNearby(player->GetMapId(),
                              player->GetPosition().X, player->GetPosition().Z,
                              NEARBY_RANGE, chatPkt, 0, player->GetChannelId());
        }

        // Log chat for moderation
        if (m_DBQueue)
        {
            uint32_t pid = playerId;
            uint8_t ch = channel;
            std::string msg = message;

            m_DBQueue->Enqueue([pid, ch, msg](Database::DatabasePool& pool)
            {
                pool.Execute(
                    "INSERT INTO chat_logs (player_id, channel, message, created_at) "
                    "VALUES ($1, $2, $3, NOW())",
                    { std::to_string(pid), std::to_string(ch), msg });
            });
        }
    }

    void WorldManager::BroadcastToNearby(uint32_t mapId, float x, float z, float radius,
                                           Network::PacketBuffer& packet,
                                           uint32_t excludePlayerId,
                                           uint32_t channelId)
    {
        std::shared_lock lock(m_PlayersMutex);
        float r2 = radius * radius;
        int checked = 0, sent = 0;

        for (auto& [pid, session] : m_Players)
        {
            checked++;
            if (pid == excludePlayerId) continue;
            if (session->GetMapId() != mapId)
            {
                std::cout << "[BROADCAST] skip id=" << pid
                          << " mapId=" << session->GetMapId()
                          << " (want " << mapId << ")" << std::endl;
                continue;
            }
            if (session->GetChannelId() != channelId)
            {
                std::cout << "[BROADCAST] skip id=" << pid
                          << " ch=" << session->GetChannelId()
                          << " (want " << channelId << ")" << std::endl;
                continue;
            }

            float dx = session->GetPosition().X - x;
            float dz = session->GetPosition().Z - z;
            float distSq = dx * dx + dz * dz;
            if (distSq <= r2)
            {
                if (m_SendPacket)
                {
                    m_SendPacket(session->GetConnectionId(), packet);
                    sent++;
                    std::cout << "[BROADCAST] SENT to id=" << pid
                              << " conn=" << session->GetConnectionId()
                              << " dist2=" << distSq << std::endl;
                }
                else
                {
                    std::cout << "[BROADCAST] ERROR m_SendPacket is null!" << std::endl;
                }
            }
        }
        std::cout << "[BROADCAST] summary: checked=" << checked
                  << " sent=" << sent
                  << " opcode=0x" << std::hex << static_cast<uint16_t>(packet.GetOpcode())
                  << std::dec << std::endl;
    }

    void WorldManager::SendToPlayer(uint32_t playerId, Network::PacketBuffer& packet)
    {
        auto* player = GetPlayer(playerId);
        if (player && m_SendPacket)
            m_SendPacket(player->GetConnectionId(), packet);
    }

    void WorldManager::SavePlayerPosition(uint32_t playerId)
    {
        auto* player = GetPlayer(playerId);
        if (!player || !m_DBQueue) return;

        float x = player->GetPosition().X;
        float y = player->GetPosition().Y;
        float z = player->GetPosition().Z;
        uint32_t pid = playerId;

        m_DBQueue->Enqueue([pid, x, y, z](Database::DatabasePool& pool)
        {
            pool.Execute(
                "UPDATE characters SET pos_x=$1, pos_y=$2, pos_z=$3, "
                "last_online_at=NOW() WHERE id=$4",
                { std::to_string(x), std::to_string(y), std::to_string(z),
                  std::to_string(pid) });
        });
    }

    void WorldManager::SavePlayerFull(uint32_t playerId)
    {
        auto* player = GetPlayer(playerId);
        if (!player || !m_DBQueue) return;

        auto& state = player->GetState();
        uint32_t pid = playerId;
        int32_t hp = state.CurrentHP;
        int32_t mp = state.CurrentMP;
        uint16_t level = state.Level;
        uint64_t exp = state.Experience;
        float x = state.PosX;
        float y = state.PosY;
        float z = state.PosZ;

        // Save character core
        m_DBQueue->Enqueue([pid, hp, mp, level, exp, x, y, z](Database::DatabasePool& pool)
        {
            pool.Execute(
                "UPDATE characters SET hp=$1, max_hp=$2, mp=$3, max_mp=$4, "
                "level=$5, experience=$6, pos_x=$7, pos_y=$8, pos_z=$9, "
                "last_online_at=NOW() WHERE id=$10",
                { std::to_string(hp), std::to_string(hp),
                  std::to_string(mp), std::to_string(mp),
                  std::to_string(level), std::to_string(exp),
                  std::to_string(x), std::to_string(y), std::to_string(z),
                  std::to_string(pid) });
        });

        // Save stat allocation
        int32_t str = state.Stats.STR;
        int32_t dex = state.Stats.DEX;
        int32_t intStat = state.Stats.INT;
        int32_t hpPts = state.Stats.HPPoints;
        int32_t mpPts = state.Stats.MPPoints;
        int32_t spPts = state.Stats.StatPoints;
        int32_t baseHp = GetClassBaseStats(state.Class).BaseHP;
        int32_t baseMp = GetClassBaseStats(state.Class).BaseMP;

        m_DBQueue->Enqueue([pid, str, dex, intStat, hpPts, mpPts, spPts, baseHp, baseMp](Database::DatabasePool& pool)
        {
            pool.Execute(
                "INSERT INTO char_stats (character_id, str, dex, int_stat, hp_points, mp_points, stat_points, base_hp, base_mp) "
                "VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9) "
                "ON CONFLICT (character_id) DO UPDATE SET "
                "str=$2, dex=$3, int_stat=$4, hp_points=$5, mp_points=$6, stat_points=$7, base_hp=$8, base_mp=$9",
                { std::to_string(pid), std::to_string(str), std::to_string(dex),
                  std::to_string(intStat), std::to_string(hpPts), std::to_string(mpPts),
                  std::to_string(spPts), std::to_string(baseHp), std::to_string(baseMp) });
        });

        // Update combat cache
        auto& combat = state.Combat;
        int32_t totalAtk = combat.TotalAttack;
        int32_t totalDef = combat.TotalDefense;
        int32_t totalHp = combat.TotalHP;
        int32_t totalMp = combat.TotalMP;

        m_DBQueue->Enqueue([pid, totalHp, totalMp, totalAtk, totalDef](Database::DatabasePool& pool)
        {
            pool.Execute(
                "INSERT INTO char_combat_cache (character_id, total_hp, total_mp, total_attack, total_defense, updated_at) "
                "VALUES ($1,$2,$3,$4,$5,NOW()) "
                "ON CONFLICT (character_id) DO UPDATE SET "
                "total_hp=$2, total_mp=$3, total_attack=$4, total_defense=$5, updated_at=NOW()",
                { std::to_string(pid), std::to_string(totalHp), std::to_string(totalMp),
                  std::to_string(totalAtk), std::to_string(totalDef) });
        });

        LOG_INFO("World", "Full save for player " + std::to_string(pid));
    }

    void WorldManager::LoadPlayerStateFromDB(PlayerSession& session)
    {
        if (!m_DBPool) return;

        uint32_t pid = session.GetPlayerId();
        auto& state = session.GetState();

        // Load character base info
        auto charResult = m_DBPool->Execute(
            "SELECT level, experience, hp, max_hp, mp, max_mp, attack, defense, "
            "pos_x, pos_y, pos_z, map_name, COALESCE(class_type,0) "
            "FROM characters WHERE id=$1",
            { std::to_string(pid) });

        if (charResult.Success && charResult.RowCount > 0)
        {
            auto& row = charResult.Rows[0];
            state.Level      = static_cast<uint16_t>(std::stoi(row[0]));
            state.Experience = static_cast<uint64_t>(std::stoll(row[1]));
            state.CurrentHP  = std::stoi(row[2]);
            state.CurrentMP  = std::stoi(row[4]);
            state.PosX       = std::stof(row[8]);
            state.PosY       = std::stof(row[9]);
            state.PosZ       = std::stof(row[10]);
            state.MapName    = row[11];
            state.Class      = static_cast<ClassType>(std::stoi(row[12]));
            state.PlayerId   = pid;
        }

        // Load stat allocation
        auto statResult = m_DBPool->Execute(
            "SELECT stat_points, hp_points, mp_points, str, dex, int_stat, base_hp, base_mp "
            "FROM char_stats WHERE character_id=$1",
            { std::to_string(pid) });

        if (statResult.Success && statResult.RowCount > 0)
        {
            auto& row = statResult.Rows[0];
            state.Stats.StatPoints = std::stoi(row[0]);
            state.Stats.HPPoints   = std::stoi(row[1]);
            state.Stats.MPPoints   = std::stoi(row[2]);
            state.Stats.STR        = std::stoi(row[3]);
            state.Stats.DEX        = std::stoi(row[4]);
            state.Stats.INT        = std::stoi(row[5]);
        }

        // Load equipped items
        state.Equipment.clear();
        auto itemResult = m_DBPool->Execute(
            "SELECT ci.item_id, i.weapon_damage, i.defense, ci.slot_type "
            "FROM character_items ci JOIN items i ON ci.item_id = i.id "
            "WHERE ci.character_id=$1 AND ci.is_equipped=TRUE",
            { std::to_string(pid) });

        if (itemResult.Success)
        {
            for (auto& row : itemResult.Rows)
            {
                EquippedItem item;
                item.ItemId       = std::stoll(row[0]);
                item.WeaponDamage = std::stoi(row[1]);
                item.Defense      = std::stoi(row[2]);
                item.SlotType     = static_cast<uint8_t>(std::stoi(row[3]));
                state.Equipment.push_back(item);
            }
        }

        // Load passives
        state.Passives.clear();
        auto passiveResult = m_DBPool->Execute(
            "SELECT ps.id, ps.attack_percent, ps.defense_percent, ps.evasion_percent "
            "FROM character_passives cp JOIN passive_skills ps ON cp.passive_skill_id = ps.id "
            "WHERE cp.character_id=$1",
            { std::to_string(pid) });

        if (passiveResult.Success)
        {
            for (auto& row : passiveResult.Rows)
            {
                PassiveBonus p;
                p.PassiveId      = std::stoll(row[0]);
                p.AttackPercent  = std::stof(row[1]);
                p.DefensePercent = std::stof(row[2]);
                p.EvasionPercent = std::stof(row[3]);
                state.Passives.push_back(p);
            }
        }

        // Load skills
        state.Skills.clear();
        auto skillResult = m_DBPool->Execute(
            "SELECT s.id, s.base_damage, s.damage_percent, s.cooldown "
            "FROM character_skills cs JOIN skills s ON cs.skill_id = s.id "
            "WHERE cs.character_id=$1",
            { std::to_string(pid) });

        if (skillResult.Success)
        {
            for (auto& row : skillResult.Rows)
            {
                ActiveSkill sk;
                sk.SkillId       = std::stoll(row[0]);
                sk.BaseDamage    = std::stoi(row[1]);
                sk.DamagePercent = std::stof(row[2]);
                sk.Cooldown      = std::stof(row[3]);
                sk.RemainingCD   = 0.0f;
                state.Skills.push_back(sk);
            }
        }

        // Recalculate combat stats
        RecalculateCombatStats(state);

        // Ensure current HP/MP don't exceed maximums
        if (state.CurrentHP <= 0 || state.CurrentHP > state.Combat.TotalHP)
            state.CurrentHP = state.Combat.TotalHP;
        if (state.CurrentMP <= 0 || state.CurrentMP > state.Combat.TotalMP)
            state.CurrentMP = state.Combat.TotalMP;

        // Sync legacy stats
        session.SyncStatsFromState();

        LOG_INFO("World", "Loaded state for player " + std::to_string(pid) +
            " class=" + ClassTypeToString(state.Class) +
            " lv=" + std::to_string(state.Level) +
            " hp=" + std::to_string(state.CurrentHP) + "/" + std::to_string(state.Combat.TotalHP) +
            " atk=" + std::to_string(state.Combat.TotalAttack) +
            " def=" + std::to_string(state.Combat.TotalDefense));
    }

    void WorldManager::SendInitialData(PlayerSession& session)
    {
        auto& state = session.GetState();
        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_INITIAL_DATA);

        // Identity & vitals
        pkt.WriteUInt8(static_cast<uint8_t>(state.Class));
        pkt.WriteUInt16(state.Level);
        pkt.WriteUInt32(static_cast<uint32_t>(state.Experience));
        pkt.WriteInt32(state.CurrentHP);
        pkt.WriteInt32(state.CurrentMP);

        // Computed combat stats
        pkt.WriteInt32(state.Combat.TotalHP);
        pkt.WriteInt32(state.Combat.TotalMP);
        pkt.WriteInt32(state.Combat.TotalAttack);
        pkt.WriteInt32(state.Combat.TotalDefense);
        pkt.WriteFloat(state.Combat.EvasionChance);

        // Stat allocation
        pkt.WriteInt32(state.Stats.StatPoints);
        pkt.WriteInt32(state.Stats.HPPoints);
        pkt.WriteInt32(state.Stats.MPPoints);
        pkt.WriteInt32(state.Stats.STR);
        pkt.WriteInt32(state.Stats.DEX);
        pkt.WriteInt32(state.Stats.INT);

        // Position
        pkt.WriteFloat(state.PosX);
        pkt.WriteFloat(state.PosY);
        pkt.WriteFloat(state.PosZ);
        pkt.WriteString(state.MapName);

        // Equipment
        pkt.WriteUInt16(static_cast<uint16_t>(state.Equipment.size()));
        for (auto& eq : state.Equipment)
        {
            pkt.WriteUInt32(static_cast<uint32_t>(eq.ItemId & 0xFFFFFFFF));
            pkt.WriteUInt32(static_cast<uint32_t>((eq.ItemId >> 32) & 0xFFFFFFFF));
            pkt.WriteInt32(eq.WeaponDamage);
            pkt.WriteInt32(eq.Defense);
            pkt.WriteUInt8(eq.SlotType);
        }

        // Passives
        pkt.WriteUInt16(static_cast<uint16_t>(state.Passives.size()));
        for (auto& ps : state.Passives)
        {
            pkt.WriteUInt32(static_cast<uint32_t>(ps.PassiveId & 0xFFFFFFFF));
            pkt.WriteUInt32(static_cast<uint32_t>((ps.PassiveId >> 32) & 0xFFFFFFFF));
            pkt.WriteFloat(ps.AttackPercent);
            pkt.WriteFloat(ps.DefensePercent);
            pkt.WriteFloat(ps.EvasionPercent);
        }

        // Skills
        pkt.WriteUInt16(static_cast<uint16_t>(state.Skills.size()));
        for (auto& sk : state.Skills)
        {
            pkt.WriteUInt32(static_cast<uint32_t>(sk.SkillId & 0xFFFFFFFF));
            pkt.WriteUInt32(static_cast<uint32_t>((sk.SkillId >> 32) & 0xFFFFFFFF));
            pkt.WriteInt32(sk.BaseDamage);
            pkt.WriteFloat(sk.DamagePercent);
            pkt.WriteFloat(sk.Cooldown);
        }

        pkt.Finalize();

        if (m_SendPacket)
            m_SendPacket(session.GetConnectionId(), pkt);

        LOG_INFO("World", "Sent SMSG_INITIAL_DATA to player " +
            std::to_string(session.GetPlayerId()) + " (" +
            std::to_string(pkt.Size()) + " bytes)");
    }
}
