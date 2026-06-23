#include "Homec/GameServer/Game/WorldManager.h"
#include "Chat/ChatProtocol.h"
#include "Homec/GameServer/Game/BuffSystem.h"
#include "Homec/GameServer/Game/StatSystem.h"
#include "Homec/GameServer/Game/SurvivalContainerStore.h"
#include "Homec/GameServer/Game/SurvivalInventoryStore.h"
#include "Homec/GameServer/Game/WorldObjectFileStore.h"
#include "Homec/GameServer/Game/WorldObjectPersistence.h"
#include "Homec/GameServer/Game/WorldObjectTemplateCatalog.h"
#include "Homec/GameServer/Network/NetworkServer.h"
#include "Homec/GameServer/Database/DatabasePool.h"
#include "Homec/GameServer/Database/AsyncDBQueue.h"
#include "Homec/GameServer/Cache/RedisCache.h"
#include "Homec/GameServer/Protocol/Packets.h"
#include "Homec/GameServer/Log/Logger.h"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

namespace Homec::GameServer::Game
{
    namespace
    {
        constexpr int32_t SkillTreeCount = 5;
        constexpr uint32_t SkillTreePointRequestBase = 0xFFFFFF00u;
        constexpr float ServerMonsterAggroRange = 18.0f;
        constexpr float ServerMonsterAttackRange = 2.75f;
        constexpr float ServerMonsterAttackCooldown = 1.5f;
        constexpr float SurvivalBuildActionRange = 8.0f;
        constexpr float SurvivalHarvestActionRange = 4.0f;
        constexpr uint32_t SurvivalHarvestDamage = 25;
        constexpr float SurvivalHungerDrainInterval = 30.0f;
        constexpr float SurvivalThirstDrainInterval = 20.0f;
        constexpr uint8_t SurvivalInteractionOpenContainer = 1;

        struct StarterResourceSeed
        {
            uint32_t TemplateId = 0;
            float PosX = 0.0f;
            float PosY = 0.0f;
            float PosZ = 0.0f;
            float RotY = 0.0f;
        };

        struct SurvivalCraftIngredient
        {
            uint32_t ItemTemplateId = 0;
            uint32_t Quantity = 0;
        };

        struct SurvivalCraftRecipe
        {
            uint32_t RecipeId = 0;
            const char* Code = "";
            uint32_t OutputItemTemplateId = 0;
            const char* OutputItemCode = "";
            uint32_t OutputQuantity = 0;
            std::array<SurvivalCraftIngredient, 2> Ingredients = {};
        };

        struct CoopPlayerStateRecord
        {
            uint32_t PlayerId = 0;
            float PosX = 210.0f;
            float PosY = 6.3f;
            float PosZ = 620.0f;
            int32_t CurrentHP = 0;
            int32_t CurrentMP = 0;
            int32_t Hunger = 100;
            int32_t Thirst = 100;
            int32_t Stamina = 100;
            int32_t Temperature = 20;
        };

        constexpr std::array<StarterResourceSeed, 6> StarterIslandResourceSeeds = {{
            { 1, 215.0f, 6.3f, 623.0f, 0.25f },
            { 1, 197.0f, 6.3f, 611.0f, 1.10f },
            { 2, 210.0f, 6.3f, 606.0f, 0.00f },
            { 2, 222.0f, 6.3f, 616.0f, 0.60f },
            { 3, 201.0f, 6.3f, 629.0f, 2.40f },
            { 3, 218.0f, 6.3f, 632.0f, 1.75f },
        }};

        constexpr std::array<SurvivalCraftRecipe, 1> SurvivalCraftRecipes = {{
            { 1, "lashing", kSurvivalItemLashing, "lashing", 1,
                {{
                    { kSurvivalItemFiber, 3 },
                    {}
                }} },
        }};

        const SurvivalCraftRecipe* FindSurvivalCraftRecipe(uint32_t recipeId)
        {
            for (const auto& recipe : SurvivalCraftRecipes)
            {
                if (recipe.RecipeId == recipeId)
                    return &recipe;
            }
            return nullptr;
        }

        std::vector<SurvivalInventoryRequirement> CraftIngredientsToRequirements(
            const SurvivalCraftRecipe& recipe,
            uint32_t quantity)
        {
            std::vector<SurvivalInventoryRequirement> requirements;
            for (const auto& ingredient : recipe.Ingredients)
            {
                if (ingredient.ItemTemplateId == 0 || ingredient.Quantity == 0)
                    continue;

                requirements.push_back(SurvivalInventoryRequirement{
                    ingredient.ItemTemplateId,
                    ingredient.Quantity * quantity
                });
            }
            return requirements;
        }

        std::vector<SurvivalInventoryRequirement> BuildCostToRequirements(
            const WorldObjectTemplateDefinition& buildTemplate)
        {
            std::vector<SurvivalInventoryRequirement> requirements;
            for (const auto& cost : buildTemplate.BuildCost)
            {
                if (cost.ItemTemplateId == 0 || cost.Quantity == 0)
                    continue;

                requirements.push_back(SurvivalInventoryRequirement{
                    cost.ItemTemplateId,
                    cost.Quantity
                });
            }
            return requirements;
        }

        bool IsFileBackedCoopPlayer(const WorldRuntimeConfig& config, uint32_t playerId)
        {
            return config.Mode == ServerMode::CoopSurvival &&
                Homec::GameServer::IsCoopSurvivalGuestPlayerId(playerId);
        }

        std::mutex& CoopPlayerStateFileMutex()
        {
            static std::mutex mutex;
            return mutex;
        }

        std::string CoopPlayerStateSavePath(const WorldRuntimeConfig& config)
        {
            const std::filesystem::path inventoryPath =
                config.SurvivalInventorySavePath.empty()
                    ? std::filesystem::path("saves/island/inventory.txt")
                    : std::filesystem::path(config.SurvivalInventorySavePath);
            const auto dir = inventoryPath.parent_path().empty()
                ? std::filesystem::path("saves/island")
                : inventoryPath.parent_path();
            return (dir / "player_state.txt").string();
        }

        std::vector<std::string> SplitPipeFields(const std::string& line)
        {
            std::vector<std::string> fields;
            std::string field;
            std::istringstream input(line);
            while (std::getline(input, field, '|'))
                fields.push_back(field);
            return fields;
        }

        bool TryParseCoopPlayerStateRecord(const std::string& line,
                                           CoopPlayerStateRecord& outRecord)
        {
            if (line.empty() || line[0] == '#')
                return false;

            const auto fields = SplitPipeFields(line);
            if (fields.size() < 10)
                return false;

            try
            {
                CoopPlayerStateRecord record;
                record.PlayerId = static_cast<uint32_t>(std::stoul(fields[0]));
                record.PosX = std::stof(fields[1]);
                record.PosY = std::stof(fields[2]);
                record.PosZ = std::stof(fields[3]);
                record.CurrentHP = std::stoi(fields[4]);
                record.CurrentMP = std::stoi(fields[5]);
                record.Hunger = (std::clamp)(std::stoi(fields[6]), 0, 100);
                record.Thirst = (std::clamp)(std::stoi(fields[7]), 0, 100);
                record.Stamina = (std::clamp)(std::stoi(fields[8]), 0, 100);
                record.Temperature = std::stoi(fields[9]);
                outRecord = record;
                return outRecord.PlayerId != 0;
            }
            catch (...)
            {
                return false;
            }
        }

        std::string SerializeCoopPlayerStateRecord(const CoopPlayerStateRecord& record)
        {
            std::ostringstream output;
            output << record.PlayerId << '|'
                   << std::fixed << std::setprecision(3)
                   << record.PosX << '|'
                   << record.PosY << '|'
                   << record.PosZ << '|'
                   << record.CurrentHP << '|'
                   << record.CurrentMP << '|'
                   << (std::clamp)(record.Hunger, 0, 100) << '|'
                   << (std::clamp)(record.Thirst, 0, 100) << '|'
                   << (std::clamp)(record.Stamina, 0, 100) << '|'
                   << record.Temperature;
            return output.str();
        }

        bool TryLoadCoopPlayerStateRecord(const WorldRuntimeConfig& config,
                                          uint32_t playerId,
                                          CoopPlayerStateRecord& outRecord)
        {
            std::lock_guard fileLock(CoopPlayerStateFileMutex());
            std::ifstream input(CoopPlayerStateSavePath(config));
            if (!input)
                return false;

            std::string line;
            while (std::getline(input, line))
            {
                CoopPlayerStateRecord record;
                if (TryParseCoopPlayerStateRecord(line, record) &&
                    record.PlayerId == playerId)
                {
                    outRecord = record;
                    return true;
                }
            }

            return false;
        }

        void SaveCoopPlayerStateRecord(const WorldRuntimeConfig& config,
                                       const CoopPlayerStateRecord& record)
        {
            try
            {
                const std::filesystem::path path = CoopPlayerStateSavePath(config);
                const auto dir = path.parent_path();
                if (!dir.empty())
                    std::filesystem::create_directories(dir);

                std::lock_guard fileLock(CoopPlayerStateFileMutex());
                std::vector<std::string> lines;
                bool replaced = false;

                {
                    std::ifstream input(path);
                    std::string line;
                    while (std::getline(input, line))
                    {
                        CoopPlayerStateRecord existing;
                        if (TryParseCoopPlayerStateRecord(line, existing) &&
                            existing.PlayerId == record.PlayerId)
                        {
                            lines.push_back(SerializeCoopPlayerStateRecord(record));
                            replaced = true;
                        }
                        else
                        {
                            lines.push_back(line);
                        }
                    }
                }

                if (!replaced)
                    lines.push_back(SerializeCoopPlayerStateRecord(record));

                const auto tmpPath = path.string() + ".tmp";
                {
                    std::ofstream output(tmpPath, std::ios::trunc);
                    for (const auto& line : lines)
                        output << line << '\n';
                }

                std::error_code ec;
                if (std::filesystem::exists(path, ec))
                    std::filesystem::remove(path, ec);
                ec.clear();
                std::filesystem::rename(tmpPath, path, ec);
                if (ec)
                    throw std::runtime_error(ec.message());
            }
            catch (const std::exception& ex)
            {
                LOG_WARN("World", std::string("Could not save co-op player state: ") + ex.what());
            }
        }

        CoopPlayerStateRecord BuildCoopPlayerStateRecord(
            const PlayerSession& session,
            int32_t hunger,
            int32_t thirst,
            int32_t stamina,
            int32_t temperature)
        {
            const auto& state = session.GetState();
            const auto& pos = session.GetPosition();
            CoopPlayerStateRecord record;
            record.PlayerId = session.GetPlayerId();
            record.PosX = pos.X;
            record.PosY = pos.Y;
            record.PosZ = pos.Z;
            record.CurrentHP = state.CurrentHP;
            record.CurrentMP = state.CurrentMP;
            record.Hunger = hunger;
            record.Thirst = thirst;
            record.Stamina = stamina;
            record.Temperature = temperature;
            return record;
        }

        void InitializeCoopGuestState(PlayerSession& session, const WorldRuntimeConfig& config)
        {
            auto& state = session.GetState();
            state = PlayerState{};
            state.PlayerId = session.GetPlayerId();
            state.Class = ClassType::Warrior;
            state.Level = 1;
            state.Experience = 0;
            state.MapName = config.DefaultMapName.empty() ? "OakHollow" : config.DefaultMapName;
            state.PosX = 210.0f;
            state.PosY = 6.3f;
            state.PosZ = 620.0f;
            state.Combat.Dirty = true;

            RecalculateCombatStats(state);
            state.CurrentHP = state.Combat.TotalHP;
            state.CurrentMP = state.Combat.TotalMP;
            session.SyncStatsFromState();

            LOG_INFO("World", "Initialized file-backed co-op guest player " +
                std::to_string(state.PlayerId) + " at " + state.MapName);
        }

        bool IsSkillTreePointRequestId(int64_t skillId)
        {
            return skillId >= static_cast<int64_t>(SkillTreePointRequestBase) &&
                skillId < static_cast<int64_t>(SkillTreePointRequestBase + SkillTreeCount);
        }

        int32_t SkillTreeFromPointRequestId(int64_t skillId)
        {
            return IsSkillTreePointRequestId(skillId)
                ? static_cast<int32_t>(skillId - static_cast<int64_t>(SkillTreePointRequestBase))
                : -1;
        }

        const char* SkillTreeName(int32_t skillTreeType)
        {
            switch (skillTreeType)
            {
            case 0: return "Sword";
            case 1: return "Spear";
            case 2: return "Axe";
            case 3: return "Attack";
            case 4: return "Defence";
            default: return "Skill Tree";
            }
        }

        ActiveSkill MakeSkillTreePointHolder(int32_t skillTreeType, int32_t allocatedPoints)
        {
            ActiveSkill holder;
            holder.SkillId = static_cast<int64_t>(SkillTreePointRequestBase + static_cast<uint32_t>(skillTreeType));
            holder.Code = std::string("__skill_tree_") + std::to_string(skillTreeType);
            holder.Name = SkillTreeName(skillTreeType);
            holder.ClassType = -1;
            holder.SkillTreeType = skillTreeType;
            holder.RequiredLevel = 1;
            holder.SkillPointsRequired = 0;
            holder.AllocatedPoints = allocatedPoints;
            holder.HotbarPage = -1;
            holder.HotbarSlot = -1;
            return holder;
        }

        void SetSkillTreeAllocatedPoints(PlayerState& state, int32_t skillTreeType, int32_t allocatedPoints)
        {
            const int64_t holderId = static_cast<int64_t>(SkillTreePointRequestBase + static_cast<uint32_t>(skillTreeType));
            auto it = std::find_if(state.Skills.begin(), state.Skills.end(),
                [holderId](const ActiveSkill& skill) { return skill.SkillId == holderId; });
            if (it != state.Skills.end())
            {
                it->AllocatedPoints = allocatedPoints;
                return;
            }
            state.Skills.push_back(MakeSkillTreePointHolder(skillTreeType, allocatedPoints));
        }

        uint64_t ParseUInt64(const std::string& value, uint64_t fallback = 0)
        {
            if (value.empty()) return fallback;
            try { return static_cast<uint64_t>(std::stoull(value)); }
            catch (...) { return fallback; }
        }

        uint32_t ParseUInt32(const std::string& value, uint32_t fallback = 0)
        {
            const uint64_t parsed = ParseUInt64(value, fallback);
            return parsed > 0xFFFFFFFFull ? fallback : static_cast<uint32_t>(parsed);
        }

        int32_t ParseInt32(const std::string& value, int32_t fallback = 0)
        {
            if (value.empty()) return fallback;
            try { return static_cast<int32_t>(std::stol(value)); }
            catch (...) { return fallback; }
        }

        float ParseFloat(const std::string& value, float fallback = 0.0f)
        {
            if (value.empty()) return fallback;
            try { return std::stof(value); }
            catch (...) { return fallback; }
        }

        int32_t GetSkillTreeAllocatedPoints(const PlayerState& state, int32_t skillTreeType)
        {
            int32_t points = 0;
            for (const auto& skill : state.Skills)
            {
                if (skill.SkillTreeType == skillTreeType)
                    points = (std::max)(points, skill.AllocatedPoints);
            }
            return points;
        }

        bool IsSkillUnlockedForPlayer(const PlayerState& state, const ActiveSkill& skill)
        {
            const int32_t requiredLevel = (std::max)(1, skill.RequiredLevel);
            const int32_t requiredPoints = (std::max)(0, skill.SkillPointsRequired);
            return skill.ClassType == static_cast<int32_t>(state.Class) &&
                state.Level >= static_cast<uint16_t>(requiredLevel) &&
                GetSkillTreeAllocatedPoints(state, skill.SkillTreeType) >= requiredPoints;
        }

        uint32_t MonsterEntityIdFromSpawnId(uint64_t spawnId)
        {
            return 0x80000000u | static_cast<uint32_t>(spawnId & 0x7FFFFFFFull);
        }

        bool IsMonsterEntityId(uint32_t entityId)
        {
            return (entityId & 0x80000000u) != 0;
        }

        bool IsWithinXZRange(float ax, float az, float bx, float bz, float range)
        {
            const float dx = ax - bx;
            const float dz = az - bz;
            return dx * dx + dz * dz <= range * range;
        }

        void WriteUInt64Parts(Network::PacketBuffer& pkt, uint64_t value)
        {
            pkt.WriteUInt32(static_cast<uint32_t>(value & 0xFFFFFFFFull));
            pkt.WriteUInt32(static_cast<uint32_t>((value >> 32) & 0xFFFFFFFFull));
        }
    }

    WorldManager::WorldManager()
    {
        m_LootBoxService.SetLootTableService(&m_LootTableService);
        m_LootBoxService.SetDropModifierService(&m_DropModifierService);
        m_LootBoxService.SetFarmStateService(&m_PlayerFarmStateService);
        m_LootBoxService.SetSendToPlayer([this](uint32_t playerId, Network::PacketBuffer& packet)
        {
            SendToPlayer(playerId, packet);
        });
        m_LootBoxService.SetBroadcastToNearby(
            [this](uint32_t mapId, float x, float z, float radius,
                   Network::PacketBuffer& packet, uint32_t excludePlayerId, uint32_t channelId)
            {
                BroadcastToNearby(mapId, x, z, radius, packet, excludePlayerId, channelId);
            });
    }
    WorldManager::~WorldManager() = default;

    void WorldManager::SetDBQueue(Database::AsyncDBQueue* queue)
    {
        m_DBQueue = queue;
        m_PlayerFarmStateService.SetDBQueue(queue);
    }

    void WorldManager::SetDBPool(Database::DatabasePool* pool)
    {
        m_DBPool = pool;
        m_LootTableService.SetDBPool(pool);
        m_DropModifierService.SetDBPool(pool);
        m_LootBoxService.SetDBPool(pool);
        ReloadLootTables();
        ReloadDropModifiers();
        RefreshMonsterSpawnsFromDB(false);
        LoadWorldObjectsFromStore();
    }

    bool WorldManager::AddPlayer(uint32_t playerId, uint32_t connectionId,
                                  const std::string& username, uint32_t channelId)
    {
        RefreshMonsterSpawnsFromDB(false);

        std::unique_lock lock(m_PlayersMutex);

        if (m_Players.find(playerId) != m_Players.end())
        {
            LOG_WARN("World", "Player " + std::to_string(playerId) + " already in world");
            return false;
        }

        if (m_RuntimeConfig.MaxPlayers > 0 && m_Players.size() >= m_RuntimeConfig.MaxPlayers)
        {
            LOG_WARN("World", "World is full; rejecting player " + std::to_string(playerId));
            return false;
        }

        auto session = std::make_unique<PlayerSession>(playerId, connectionId, username);
        const uint32_t effectiveChannelId = m_RuntimeConfig.UseChannelIsolation ? channelId : 0;
        session->SetChannelId(effectiveChannelId);
        const bool fileBackedCoopPlayer = IsFileBackedCoopPlayer(m_RuntimeConfig, playerId);
        SurvivalRuntimeState loadedSurvival;

        if (fileBackedCoopPlayer)
        {
            InitializeCoopGuestState(*session, m_RuntimeConfig);
            LoadCoopPlayerState(*session, loadedSurvival);
        }
        else
        {
            LoadPlayerStateFromDB(*session);
        }

        // Send full character data to client
        SendInitialData(*session);

        // Set position from loaded state
        session->SetPosition(session->GetState().PosX, session->GetState().PosY, session->GetState().PosZ);
        session->SetLastMovePosition(session->GetState().PosX, session->GetState().PosY, session->GetState().PosZ);

        m_ConnToPlayer[connectionId] = playerId;
        m_Players[playerId] = std::move(session);

        if (m_RuntimeConfig.Mode == ServerMode::CoopSurvival)
        {
            std::lock_guard survivalLock(m_SurvivalMutex);
            auto [survivalIt, inserted] = m_SurvivalStates.try_emplace(playerId);
            if (fileBackedCoopPlayer)
                survivalIt->second = loadedSurvival;
        }

        std::cout << "[WORLD] === AddPlayer ==="
                  << " id=" << playerId
                  << " conn=" << connectionId
                  << " user=" << username
                  << " ch=" << effectiveChannelId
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
            std::to_string(playerId) + ") entered channel " + std::to_string(effectiveChannelId));

        // Mark online in Redis
        if (m_RuntimeConfig.UseRedisPresence && m_Redis)
            m_Redis->SetPlayerOnline(playerId, connectionId);

        // Update channel player count in DB
        if (m_RuntimeConfig.TrackChannelPopulation && m_DBQueue && effectiveChannelId != 0)
        {
            m_DBQueue->Enqueue([effectiveChannelId](Database::DatabasePool& pool)
            {
                pool.Execute(
                    "UPDATE channels SET current_players = current_players + 1 WHERE id = $1",
                    { std::to_string(effectiveChannelId) });
            });
            std::cout << "[WORLD]   DB: current_players++ for channelId=" << effectiveChannelId << std::endl;
        }

        auto* player = m_Players[playerId].get();
        const std::string playerMapName = player->GetState().MapName;

        // 1) Collect existing same-channel nearby players' spawn packets while lock is held
        std::vector<Network::PacketBuffer> existSpawnPkts;
        for (auto& [existId, existSession] : m_Players)
        {
            if (existId == playerId)
            {
                std::cout << "[WORLD]   Step1: skip self id=" << existId << std::endl;
                continue;
            }
            if (m_RuntimeConfig.UseChannelIsolation && existSession->GetChannelId() != effectiveChannelId)
            {
                std::cout << "[WORLD]   Step1: skip id=" << existId
                          << " ch=" << existSession->GetChannelId()
                          << " (want ch=" << effectiveChannelId << ")" << std::endl;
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
        const uint32_t playerMapId = player->GetMapId();

        std::cout << "[WORLD]   Step4: BroadcastToNearby mapId=" << playerMapId
                  << " pos=(" << spawn.PosX << "," << spawn.PosZ << ")"
                  << " exclude=" << playerId
                  << " ch=" << effectiveChannelId << std::endl;
        BroadcastToNearby(playerMapId, spawn.PosX, spawn.PosZ, NEARBY_RANGE, spawnPkt, playerId, effectiveChannelId);
        m_LootBoxService.SendActiveLootBoxesToPlayer(*player);
        SendMonsterSpawnsToPlayer(*player);
        SendWorldObjectsToPlayer(connectionId, playerId, playerMapName);
        SendSurvivalInventoryToPlayer(playerId);
        SendSurvivalStateToPlayer(playerId);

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
        const bool fileBackedCoopPlayer = IsFileBackedCoopPlayer(m_RuntimeConfig, playerId);
        CoopPlayerStateRecord coopStateRecord;
        bool shouldSaveCoopState = false;

        if (fileBackedCoopPlayer)
        {
            SurvivalRuntimeState survival;
            {
                std::lock_guard survivalLock(m_SurvivalMutex);
                auto survivalIt = m_SurvivalStates.find(playerId);
                if (survivalIt != m_SurvivalStates.end())
                    survival = survivalIt->second;
            }

            coopStateRecord = BuildCoopPlayerStateRecord(
                *player,
                survival.Hunger,
                survival.Thirst,
                survival.Stamina,
                survival.Temperature);
            shouldSaveCoopState = true;
        }

        // Save position to DB async
        if (!fileBackedCoopPlayer && m_DBQueue)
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
        if (m_RuntimeConfig.UseRedisPresence && m_Redis)
            m_Redis->SetPlayerOffline(playerId);

        // Update channel player count in DB
        if (m_RuntimeConfig.TrackChannelPopulation && m_DBQueue && channelId != 0)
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

        if (shouldSaveCoopState)
            SaveCoopPlayerStateRecord(m_RuntimeConfig, coopStateRecord);

        if (m_RuntimeConfig.Mode == ServerMode::CoopSurvival)
        {
            std::lock_guard survivalLock(m_SurvivalMutex);
            m_SurvivalStates.erase(playerId);
        }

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

    bool WorldManager::CanAcceptPlayer(uint32_t playerId) const
    {
        std::shared_lock lock(m_PlayersMutex);
        if (m_Players.find(playerId) != m_Players.end())
            return true;

        return m_RuntimeConfig.MaxPlayers == 0 || m_Players.size() < m_RuntimeConfig.MaxPlayers;
    }

    void WorldManager::Update(float deltaTime)
    {
        struct PendingDotDamage
        {
            uint32_t TargetPlayerId = 0;
            uint32_t TargetConnectionId = 0;
            uint32_t SourcePlayerId = 0;
            uint32_t MapId = 0;
            uint32_t ChannelId = 0;
            float PosX = 0.0f;
            float PosZ = 0.0f;
            int32_t Damage = 0;
            int32_t CurrentHP = 0;
            bool TargetDead = false;
        };

        std::vector<PendingDotDamage> dotDamageEvents;

        // Tick buffs, cooldowns, and regen for all online players
        {
            std::shared_lock lock(m_PlayersMutex);
            for (auto& [pid, session] : m_Players)
            {
                auto events = UpdatePlayerTimers(session->GetState(), deltaTime);
                if (!events.empty())
                {
                    session->SyncStatsFromState();
                    const auto& pos = session->GetPosition();
                    for (const auto& event : events)
                    {
                        dotDamageEvents.push_back(PendingDotDamage{
                            pid,
                            session->GetConnectionId(),
                            event.SourcePlayerId,
                            session->GetMapId(),
                            session->GetChannelId(),
                            pos.X,
                            pos.Z,
                            event.Damage,
                            event.CurrentHP,
                            event.TargetDead
                        });
                    }
                }
            }
        }

        for (const auto& event : dotDamageEvents)
        {
            if (m_SendPacket)
            {
                Network::PacketBuffer dmgPkt(Protocol::Opcode::SMSG_DAMAGE_TAKEN);
                Protocol::SMsgDamageTaken dmg;
                dmg.AttackerId = event.SourcePlayerId;
                dmg.Damage = event.Damage;
                dmg.CurrentHP = static_cast<uint32_t>(event.CurrentHP);
                dmgPkt.WriteStruct(dmg);
                m_SendPacket(event.TargetConnectionId, dmgPkt);
            }

            if (event.TargetDead)
            {
                Network::PacketBuffer deadPkt(Protocol::Opcode::SMSG_PLAYER_DEAD);
                Protocol::SMsgPlayerDespawn dead;
                dead.EntityId = event.TargetPlayerId;
                deadPkt.WriteStruct(dead);

                BroadcastToNearby(event.MapId, event.PosX, event.PosZ,
                                  NEARBY_RANGE, deadPkt, 0, event.ChannelId);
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

        m_MonsterRefreshTimer += deltaTime;
        if (m_MonsterRefreshTimer >= MONSTER_REFRESH_INTERVAL)
        {
            m_MonsterRefreshTimer = 0.0f;
            RefreshMonsterSpawnsFromDB(true);
        }

        UpdateMonsterAI(deltaTime);
        UpdateMonsterRespawns(deltaTime);
        UpdateSurvivalStates(deltaTime);
        m_LootBoxService.Update(deltaTime);
        m_PlayerFarmStateService.UpdateFlush(deltaTime);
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
        if (!attacker || !attacker->IsAlive()) return;

        if (IsMonsterEntityId(targetId))
        {
            HandleMonsterAttack(playerId, targetId, skillId);
            return;
        }

        auto* target = GetPlayer(targetId);

        if (!target) return;
        if (!target->IsAlive()) return;

        // Use CombatService for the full pipeline (RAM only, no DB)
        auto combatResult = m_CombatService.ProcessAttack(
            attacker->GetState(), target->GetState(), skillId);

        // Sync legacy stats for packet compat
        attacker->SyncStatsFromState();
        target->SyncStatsFromState();

        if (combatResult.FinalDamage == 0 && skillId != 0)
        {
            // Skill on cooldown � silently ignore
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

    bool WorldManager::HandleMonsterAttack(uint32_t playerId, uint32_t targetEntityId, uint32_t skillId)
    {
        auto* attacker = GetPlayer(playerId);
        if (!attacker || !attacker->IsAlive())
            return false;

        auto& attackerState = attacker->GetState();
        if (attackerState.Combat.Dirty)
        {
            RecalculateCombatStats(attackerState);
            attacker->SyncStatsFromState();
        }

        int32_t baseDamage = (std::max)(1, attackerState.Combat.TotalAttack);
        float maxRange = 4.0f;

        if (skillId != 0)
        {
            auto skillIt = std::find_if(attackerState.Skills.begin(), attackerState.Skills.end(),
                [skillId](const ActiveSkill& skill)
                {
                    return static_cast<uint32_t>(skill.SkillId) == skillId;
                });

            if (skillIt == attackerState.Skills.end())
                return false;
            if (!IsSkillUnlockedForPlayer(attackerState, *skillIt))
                return false;
            if (skillIt->RemainingCD > 0.0f)
                return false;

            baseDamage = static_cast<int32_t>(
                (baseDamage + skillIt->BaseDamage) * (std::max)(0.0f, skillIt->DamagePercent));
            baseDamage = (std::max)(1, baseDamage);
            maxRange = (std::max)(maxRange, skillIt->CastRange);
            skillIt->RemainingCD = skillIt->Cooldown;
        }

        ServerMonsterSpawn monster;
        int32_t finalDamage = 0;
        uint32_t remainingHp = 0;
        bool killed = false;

        {
            std::unique_lock lock(m_MonsterSpawnsMutex);

            auto spawnIt = std::find_if(m_MonsterSpawnsById.begin(), m_MonsterSpawnsById.end(),
                [targetEntityId](const auto& entry)
                {
                    return entry.second.EntityId == targetEntityId;
                });

            if (spawnIt == m_MonsterSpawnsById.end())
                return false;

            auto& spawn = spawnIt->second;
            auto& runtime = m_MonsterRuntimeBySpawnId[spawnIt->first];
            if (runtime.CurrentHP == 0)
                runtime.CurrentHP = spawn.MaxHP;

            if (!runtime.Alive)
                return false;

            const auto& attackerPos = attacker->GetPosition();
            const float dx = attackerPos.X - spawn.PosX;
            const float dz = attackerPos.Z - spawn.PosZ;
            const float allowedRange = maxRange + 1.5f;
            if (dx * dx + dz * dz > allowedRange * allowedRange)
                return false;

            finalDamage = Homec::Combat::CalculateFinalDamage(
                baseDamage,
                spawn.Defense,
                1.0f,
                1.0f);
            finalDamage = (std::max)(1, finalDamage);

            runtime.CurrentHP = static_cast<uint32_t>(
                (runtime.CurrentHP > static_cast<uint32_t>(finalDamage))
                    ? runtime.CurrentHP - static_cast<uint32_t>(finalDamage)
                    : 0);

            remainingHp = runtime.CurrentHP;
            killed = (runtime.CurrentHP == 0);
            if (killed)
            {
                runtime.Alive = false;
                runtime.RespawnRemaining = spawn.RespawnSeconds;
                runtime.AggroPlayerId = 0;
                runtime.AttackCooldownRemaining = 0.0f;
            }

            monster = spawn;
            monster.CurrentHP = remainingHp;
        }

        Network::PacketBuffer resultPkt(Protocol::Opcode::SMSG_ATTACK_RESULT);
        Protocol::SMsgAttackResult result;
        result.AttackerId = playerId;
        result.TargetId = targetEntityId;
        result.SkillId = skillId;
        result.Damage = finalDamage;
        result.TargetRemainingHP = remainingHp;
        resultPkt.WriteStruct(result);
        BroadcastToNearby(attacker->GetMapId(), monster.PosX, monster.PosZ,
                          NEARBY_RANGE, resultPkt, 0, attacker->GetChannelId());

        if (killed)
        {
            BroadcastMonsterDespawn(monster.EntityId, monster.MapName);

            MonsterDeathLootContext lootContext;
            lootContext.SourceMonsterEntityId = monster.EntityId;
            lootContext.SourceMonsterTypeId = static_cast<uint32_t>(monster.MonsterTypeId & 0xFFFFFFFFull);
            lootContext.OwnerPlayerId = playerId;
            lootContext.OwnerAccountId = attacker->GetAccountId();
            lootContext.KillerPlayerId = playerId;
            lootContext.MapId = attacker->GetMapId();
            lootContext.ChannelId = attacker->GetChannelId();
            lootContext.SpawnPointId = static_cast<uint32_t>(monster.SpawnId & 0xFFFFFFFFull);
            lootContext.DeathPosition = { monster.PosX, monster.PosY, monster.PosZ };
            SpawnLootBoxForMonsterDeath(lootContext);

            LOG_INFO("Combat", "Monster " + std::to_string(monster.EntityId) +
                " killed by player " + std::to_string(playerId) +
                " dmg=" + std::to_string(finalDamage));
        }

        return true;
    }

    void WorldManager::UpdateMonsterAI(float deltaTime)
    {
        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
            return;

        struct PlayerSnapshot
        {
            uint32_t PlayerId = 0;
            uint32_t ConnectionId = 0;
            uint32_t MapId = 0;
            uint32_t ChannelId = 0;
            std::string MapName;
            float PosX = 0.0f;
            float PosZ = 0.0f;
            bool Alive = false;
        };

        struct MonsterAttackEvent
        {
            uint32_t MonsterEntityId = 0;
            uint32_t TargetPlayerId = 0;
            uint32_t TargetConnectionId = 0;
            uint32_t MapId = 0;
            uint32_t ChannelId = 0;
            float TargetX = 0.0f;
            float TargetZ = 0.0f;
            int32_t RawDamage = 0;
        };

        std::vector<PlayerSnapshot> players;
        {
            std::shared_lock lock(m_PlayersMutex);
            players.reserve(m_Players.size());
            for (const auto& [pid, session] : m_Players)
            {
                if (!session)
                    continue;

                const auto& pos = session->GetPosition();
                players.push_back(PlayerSnapshot{
                    pid,
                    session->GetConnectionId(),
                    session->GetMapId(),
                    session->GetChannelId(),
                    session->GetState().MapName,
                    pos.X,
                    pos.Z,
                    session->IsAlive()
                });
            }
        }

        if (players.empty())
            return;

        std::vector<MonsterAttackEvent> attacks;

        {
            std::unique_lock lock(m_MonsterSpawnsMutex);
            for (auto& [spawnId, spawn] : m_MonsterSpawnsById)
            {
                auto& runtime = m_MonsterRuntimeBySpawnId[spawnId];
                if (!runtime.Alive)
                    continue;

                runtime.AttackCooldownRemaining =
                    (std::max)(0.0f, runtime.AttackCooldownRemaining - deltaTime);

                const PlayerSnapshot* target = nullptr;
                float targetDistanceSq = ServerMonsterAggroRange * ServerMonsterAggroRange;

                auto isCandidate = [&](const PlayerSnapshot& player)
                {
                    if (!player.Alive)
                        return false;
                    if (!spawn.MapName.empty() && spawn.MapName != player.MapName)
                        return false;
                    const float dx = player.PosX - spawn.PosX;
                    const float dz = player.PosZ - spawn.PosZ;
                    return dx * dx + dz * dz <= ServerMonsterAggroRange * ServerMonsterAggroRange;
                };

                if (runtime.AggroPlayerId != 0)
                {
                    auto aggroIt = std::find_if(players.begin(), players.end(),
                        [&](const PlayerSnapshot& player)
                        {
                            return player.PlayerId == runtime.AggroPlayerId && isCandidate(player);
                        });

                    if (aggroIt != players.end())
                    {
                        target = &(*aggroIt);
                        const float dx = target->PosX - spawn.PosX;
                        const float dz = target->PosZ - spawn.PosZ;
                        targetDistanceSq = dx * dx + dz * dz;
                    }
                }

                if (!target)
                {
                    for (const auto& player : players)
                    {
                        if (!isCandidate(player))
                            continue;

                        const float dx = player.PosX - spawn.PosX;
                        const float dz = player.PosZ - spawn.PosZ;
                        const float distSq = dx * dx + dz * dz;
                        if (distSq <= targetDistanceSq)
                        {
                            target = &player;
                            targetDistanceSq = distSq;
                        }
                    }
                }

                if (!target)
                {
                    runtime.AggroPlayerId = 0;
                    continue;
                }

                runtime.AggroPlayerId = target->PlayerId;

                if (targetDistanceSq > ServerMonsterAttackRange * ServerMonsterAttackRange)
                    continue;
                if (runtime.AttackCooldownRemaining > 0.0f)
                    continue;

                runtime.AttackCooldownRemaining = ServerMonsterAttackCooldown;
                attacks.push_back(MonsterAttackEvent{
                    spawn.EntityId,
                    target->PlayerId,
                    target->ConnectionId,
                    target->MapId,
                    target->ChannelId,
                    target->PosX,
                    target->PosZ,
                    (std::max)(1, spawn.AttackDamage)
                });
            }
        }

        for (const auto& attack : attacks)
        {
            auto* target = GetPlayer(attack.TargetPlayerId);
            if (!target || !target->IsAlive())
                continue;

            auto& targetState = target->GetState();
            if (targetState.Combat.Dirty)
                RecalculateCombatStats(targetState);

            const int32_t finalDamage = (std::max)(1, Homec::Combat::CalculateFinalDamage(
                attack.RawDamage,
                targetState.Combat.TotalDefense,
                1.0f,
                1.0f));

            targetState.CurrentHP = (std::max)(0, targetState.CurrentHP - finalDamage);
            targetState.NeedsSave = true;
            const bool targetDead = targetState.CurrentHP <= 0;
            target->SyncStatsFromState();

            if (m_SendPacket)
            {
                Network::PacketBuffer dmgPkt(Protocol::Opcode::SMSG_DAMAGE_TAKEN);
                Protocol::SMsgDamageTaken dmg;
                dmg.AttackerId = attack.MonsterEntityId;
                dmg.Damage = finalDamage;
                dmg.CurrentHP = static_cast<uint32_t>(targetState.CurrentHP);
                dmgPkt.WriteStruct(dmg);
                m_SendPacket(attack.TargetConnectionId, dmgPkt);
            }

            if (targetDead)
            {
                Network::PacketBuffer deadPkt(Protocol::Opcode::SMSG_PLAYER_DEAD);
                Protocol::SMsgPlayerDespawn dead;
                dead.EntityId = attack.TargetPlayerId;
                deadPkt.WriteStruct(dead);

                BroadcastToNearby(attack.MapId, attack.TargetX, attack.TargetZ,
                                  NEARBY_RANGE, deadPkt, 0, attack.ChannelId);

                LOG_INFO("Combat", "Player " + std::to_string(attack.TargetPlayerId) +
                    " killed by monster " + std::to_string(attack.MonsterEntityId) +
                    " dmg=" + std::to_string(finalDamage));
            }
        }
    }

    void WorldManager::UpdateMonsterRespawns(float deltaTime)
    {
        std::vector<ServerMonsterSpawn> respawns;

        {
            std::unique_lock lock(m_MonsterSpawnsMutex);
            for (auto& [spawnId, runtime] : m_MonsterRuntimeBySpawnId)
            {
                if (runtime.Alive)
                    continue;

                runtime.RespawnRemaining -= deltaTime;
                if (runtime.RespawnRemaining > 0.0f)
                    continue;

                auto spawnIt = m_MonsterSpawnsById.find(spawnId);
                if (spawnIt == m_MonsterSpawnsById.end())
                    continue;

                runtime.Alive = true;
                runtime.CurrentHP = spawnIt->second.MaxHP;
                runtime.RespawnRemaining = 0.0f;
                runtime.AggroPlayerId = 0;
                runtime.AttackCooldownRemaining = 0.0f;

                auto spawn = spawnIt->second;
                spawn.CurrentHP = runtime.CurrentHP;
                respawns.push_back(std::move(spawn));
            }
        }

        for (const auto& spawn : respawns)
            BroadcastMonsterSpawn(spawn);
    }

    void WorldManager::HandleAllocateSkillPoint(uint32_t playerId, uint32_t skillId)
    {
        auto* player = GetPlayer(playerId);
        if (!player || skillId == 0) return;

        auto& state = player->GetState();
        if (state.Stats.SkillPoints <= 0) return;

        int32_t skillTreeType = SkillTreeFromPointRequestId(skillId);
        if (skillTreeType < 0)
        {
            auto it = std::find_if(state.Skills.begin(), state.Skills.end(),
                [skillId](const ActiveSkill& skill)
                {
                    return static_cast<uint32_t>(skill.SkillId) == skillId;
                });
            if (it == state.Skills.end()) return;
            skillTreeType = it->SkillTreeType;
        }

        if (skillTreeType < 0 || skillTreeType >= SkillTreeCount) return;

        const int32_t maxPoints = (std::max)(1, static_cast<int32_t>(state.Level));
        const int32_t currentTreePoints = GetSkillTreeAllocatedPoints(state, skillTreeType);
        if (currentTreePoints >= maxPoints) return;

        int32_t dbSkillPoints = state.Stats.SkillPoints - 1;
        int32_t dbAllocatedPoints = currentTreePoints + 1;

        if (m_DBPool)
        {
            const auto ensureStats = m_DBPool->Execute(
                "INSERT INTO char_stats (character_id, skill_points) VALUES ($1, 0) "
                "ON CONFLICT (character_id) DO NOTHING",
                { std::to_string(playerId) });
            if (!ensureStats.Success)
            {
                LOG_WARN("Skills", "Could not ensure char_stats for player " +
                    std::to_string(playerId) + ": " + ensureStats.Error);
                return;
            }

            const auto result = m_DBPool->Execute(
                "WITH current_points AS ("
                "  SELECT COALESCE(("
                "    SELECT allocated_points FROM character_skill_tree_points "
                "    WHERE character_id=$1 AND skill_tree_type=$2"
                "  ), 0) AS points"
                "), eligible AS ("
                "  SELECT 1 FROM current_points WHERE points < $3"
                "), updated_stats AS ("
                "  UPDATE char_stats SET skill_points = skill_points - 1 "
                "  WHERE character_id=$1 AND skill_points > 0 AND EXISTS (SELECT 1 FROM eligible) "
                "  RETURNING skill_points"
                "), upserted AS ("
                "  INSERT INTO character_skill_tree_points (character_id, skill_tree_type, allocated_points) "
                "  SELECT $1, $2, 1 WHERE EXISTS (SELECT 1 FROM updated_stats) "
                "  ON CONFLICT (character_id, skill_tree_type) DO UPDATE SET "
                "    allocated_points = LEAST($3, character_skill_tree_points.allocated_points + 1) "
                "  RETURNING allocated_points"
                ") "
                "SELECT COALESCE((SELECT skill_points FROM updated_stats), -1), "
                "       COALESCE((SELECT allocated_points FROM upserted), -1)",
                {
                    std::to_string(playerId),
                    std::to_string(skillTreeType),
                    std::to_string(maxPoints)
                });

            if (!result.Success || result.RowCount == 0)
            {
                LOG_WARN("Skills", "Skill point allocation failed for player " +
                    std::to_string(playerId) + ": " + result.Error);
                return;
            }

            dbSkillPoints = std::stoi(result.Rows[0][0]);
            dbAllocatedPoints = std::stoi(result.Rows[0][1]);
            if (dbSkillPoints < 0 || dbAllocatedPoints < 0)
                return;
        }

        state.Stats.SkillPoints = dbSkillPoints;
        SetSkillTreeAllocatedPoints(state, skillTreeType, dbAllocatedPoints);
        state.NeedsSave = true;

        SendInitialData(*player);
        LOG_INFO("Skills", "Player " + std::to_string(playerId) +
            " allocated skill point to tree " + std::to_string(skillTreeType) +
            " remaining=" + std::to_string(state.Stats.SkillPoints) +
            " allocated=" + std::to_string(dbAllocatedPoints));
    }

    void WorldManager::HandleAssignSkillSlot(uint32_t playerId, uint32_t skillId, uint8_t pageIndex, uint8_t slotIndex)
    {
        auto* player = GetPlayer(playerId);
        if (!player || skillId == 0) return;

        const int32_t page = (std::clamp)(static_cast<int32_t>(pageIndex), 0, 7);
        const int32_t slot = (std::clamp)(static_cast<int32_t>(slotIndex), 0, 9);
        auto& state = player->GetState();
        auto it = std::find_if(state.Skills.begin(), state.Skills.end(),
            [skillId](const ActiveSkill& skill)
            {
                return static_cast<uint32_t>(skill.SkillId) == skillId;
            });
        if (it == state.Skills.end()) return;
        if (!IsSkillUnlockedForPlayer(state, *it)) return;

        if (m_DBPool)
        {
            const auto result = m_DBPool->Execute(
                "INSERT INTO character_skill_slots (character_id, page_index, slot_index, skill_id, updated_at) "
                "SELECT $1, $2, $3, s.id, NOW() "
                "FROM skills s "
                "WHERE s.id=$4 AND COALESCE(s.enabled, TRUE)=TRUE AND COALESCE(s.class_type, 0)=$5 "
                "ON CONFLICT (character_id, page_index, slot_index) DO UPDATE SET "
                "  skill_id = EXCLUDED.skill_id, updated_at = NOW()",
                {
                    std::to_string(playerId),
                    std::to_string(page),
                    std::to_string(slot),
                    std::to_string(skillId),
                    std::to_string(static_cast<int32_t>(state.Class))
                });
            if (!result.Success)
            {
                LOG_WARN("Skills", "Skill slot assign failed for player " +
                    std::to_string(playerId) + ": " + result.Error);
                return;
            }

            m_DBPool->Execute(
                "DELETE FROM character_skill_slots "
                "WHERE character_id=$1 AND skill_id=$2 AND NOT (page_index=$3 AND slot_index=$4)",
                {
                    std::to_string(playerId),
                    std::to_string(skillId),
                    std::to_string(page),
                    std::to_string(slot)
                });
        }

        for (auto& skill : state.Skills)
        {
            const bool sameBinding = skill.HotbarPage == page && skill.HotbarSlot == slot;
            const bool sameSkill = skill.SkillId == it->SkillId;
            if (sameBinding || sameSkill)
            {
                skill.HotbarPage = -1;
                skill.HotbarSlot = -1;
            }
        }

        it->HotbarPage = page;
        it->HotbarSlot = slot;
        state.NeedsSave = true;

        SendInitialData(*player);
        LOG_INFO("Skills", "Player " + std::to_string(playerId) +
            " assigned skill " + std::to_string(skillId) +
            " to page=" + std::to_string(page) + " slot=" + std::to_string(slot));
    }

    void WorldManager::HandleChat(uint32_t playerId, uint8_t channel,
                                    const std::string& message)
    {
        auto* player = GetPlayer(playerId);
        if (!player) return;

#ifdef _DEBUG
        if (message == "/reload_loot_tables")
        {
            const bool ok = ReloadLootTables();
            LOG_INFO("LootTable", std::string("Debug reload_loot_tables ") + (ok ? "ok" : "failed"));
            return;
        }
        if (message == "/reload_drop_modifiers")
        {
            const bool ok = ReloadDropModifiers();
            LOG_INFO("DropModifier", std::string("Debug reload_drop_modifiers ") + (ok ? "ok" : "failed"));
            return;
        }
        if (message.rfind("/debug_spawn_lootbox", 0) == 0)
        {
            uint32_t monsterTypeId = 1;
            const size_t sep = message.find(' ');
            if (sep != std::string::npos)
            {
                try { monsterTypeId = static_cast<uint32_t>(std::stoul(message.substr(sep + 1))); }
                catch (...) { monsterTypeId = 1; }
            }

            MonsterDeathLootContext lootContext;
            lootContext.SourceMonsterEntityId = 0xDEAD0000u | (playerId & 0xFFFFu);
            lootContext.SourceMonsterTypeId = monsterTypeId;
            lootContext.OwnerPlayerId = playerId;
            lootContext.OwnerAccountId = player->GetAccountId();
            lootContext.KillerPlayerId = playerId;
            lootContext.MapId = player->GetMapId();
            lootContext.ChannelId = player->GetChannelId();
            lootContext.DeathPosition = { player->GetPosition().X + 1.0f,
                                          player->GetPosition().Y,
                                          player->GetPosition().Z + 1.0f };
            const uint32_t lootBoxId = SpawnLootBoxForMonsterDeath(lootContext);
            LOG_INFO("LootBox", "Debug spawn_lootbox monsterType=" +
                std::to_string(monsterTypeId) + " lootBox=" + std::to_string(lootBoxId));
            return;
        }
#endif

        // Input validation
        if (message.empty() || message.size() > 256)
            return;

        Network::PacketBuffer chatPkt(Protocol::Opcode::SMSG_CHAT_MESSAGE);
        chatPkt.WriteUInt8(channel);
        chatPkt.WriteUInt32(playerId);
        chatPkt.WriteString(player->GetUsername());
        chatPkt.WriteString(message);

        if (channel == 0) // Say � broadcast to nearby same-channel players
        {
            BroadcastToNearby(player->GetMapId(),
                              player->GetPosition().X, player->GetPosition().Z,
                              NEARBY_RANGE, chatPkt, 0, player->GetChannelId());
        }

        // Log chat for moderation
        if (m_RuntimeConfig.PersistChatLogs && m_DBQueue)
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


    void WorldManager::HandleBinaryChat(uint32_t playerId, uint8_t channel, uint32_t targetId, const std::string& message)
    {
        auto* player = GetPlayer(playerId);
        if (!player || message.empty() || message.size() > Homec::Chat::CHAT_MAX_MESSAGE_LENGTH)
            return;

        Homec::Chat::ChatMessage outgoing;
        outgoing.Channel = static_cast<Homec::Chat::ChatChannel>(channel);
        outgoing.SenderId = playerId;
        outgoing.TargetId = targetId;
        outgoing.Message = message;

        std::string error;
        if (!Homec::Chat::ValidateChatMessage(outgoing, false, &error))
        {
            LOG_WARN("Chat", error);
            return;
        }

        const std::vector<uint8_t> chatPacket = Homec::Chat::SerializeChatMessage(outgoing, true);
        if (chatPacket.empty())
            return;

        switch (outgoing.Channel)
        {
        case Homec::Chat::ChatChannel::Local:
            BroadcastRawToNearby(player->GetMapId(), player->GetPosition().X, player->GetPosition().Z,
                                 30.0f, chatPacket, player->GetChannelId());
            break;
        case Homec::Chat::ChatChannel::Whisper:
        {
            auto* target = GetPlayer(targetId);
            if (!target)
            {
                LOG_WARN("Chat", "whisper target not found");
                break;
            }
            if (m_SendRawPacket)
            {
                m_SendRawPacket(player->GetConnectionId(), chatPacket);
                if (target->GetPlayerId() != playerId)
                    m_SendRawPacket(target->GetConnectionId(), chatPacket);
            }
            break;
        }
        case Homec::Chat::ChatChannel::Global:
        {
            std::shared_lock lock(m_PlayersMutex);
            for (auto& [pid, session] : m_Players)
            {
                if (session && m_SendRawPacket)
                    m_SendRawPacket(session->GetConnectionId(), chatPacket);
            }
            break;
        }
        case Homec::Chat::ChatChannel::Party:
        case Homec::Chat::ChatChannel::Guild:
        case Homec::Chat::ChatChannel::System:
        default:
            LOG_WARN("Chat", "unsupported binary chat channel");
            break;
        }
    }
    void WorldManager::HandleOpenLootBox(uint32_t playerId, uint32_t lootBoxEntityId)
    {
        auto* player = GetPlayer(playerId);
        if (!player) return;
        m_LootBoxService.OpenLootBox(*player, lootBoxEntityId);
    }

    void WorldManager::HandleClaimLootBoxSlot(uint32_t playerId, uint32_t lootBoxEntityId, uint8_t slotIndex)
    {
        auto* player = GetPlayer(playerId);
        if (!player) return;
        m_LootBoxService.ClaimSlot(*player, lootBoxEntityId, slotIndex);
    }

    void WorldManager::HandleClaimAllLootBox(uint32_t playerId, uint32_t lootBoxEntityId)
    {
        auto* player = GetPlayer(playerId);
        if (!player) return;
        m_LootBoxService.ClaimAll(*player, lootBoxEntityId);
    }

    void WorldManager::HandleInteract(uint32_t playerId, const Protocol::CMsgInteract& request)
    {
        if (request.InteractionType != SurvivalInteractionOpenContainer)
        {
            LOG_WARN("Survival", "Interact ignored: unsupported interaction type playerId=" +
                std::to_string(playerId) +
                " targetObjectId=" + std::to_string(request.TargetObjectId) +
                " interactionType=" + std::to_string(request.InteractionType));
            return;
        }

        PlayerSession* player = nullptr;
        WorldObject object;
        const WorldObjectTemplateDefinition* objectTemplate = nullptr;
        if (!ValidateSurvivalContainerAccess(playerId,
                                             request.TargetObjectId,
                                             "Interact",
                                             player,
                                             object,
                                             objectTemplate))
            return;

        SurvivalContainerStore containerStore(m_RuntimeConfig.SurvivalContainerSavePath);
        const auto containerResult = containerStore.LoadContainer(object.ObjectId);
        if (!containerResult.Success)
        {
            LOG_WARN("Survival", "Container interact failed: snapshot load failed playerId=" +
                std::to_string(playerId) +
                " targetObjectId=" + std::to_string(request.TargetObjectId) +
                " path=" + m_RuntimeConfig.SurvivalContainerSavePath +
                " error=" + containerResult.Error);
            return;
        }

        SendSurvivalContainerSnapshotToPlayer(playerId,
                                              object.ObjectId,
                                              containerResult.Items);

        LOG_INFO("Survival", "Container interact accepted playerId=" +
            std::to_string(playerId) +
            " targetObjectId=" + std::to_string(request.TargetObjectId) +
            " ownerPlayerId=" + std::to_string(object.OwnerPlayerId) +
            " templateId=" + std::to_string(object.TemplateId) +
            " templateCode=" + std::string(objectTemplate->Code) +
            " interactionType=" + std::to_string(request.InteractionType) +
            " slotCount=" + std::to_string(containerResult.Items.size()) +
            " path=" + m_RuntimeConfig.SurvivalContainerSavePath);
    }

    void WorldManager::HandleContainerDeposit(
        uint32_t playerId,
        const Protocol::CMsgContainerTransfer& request)
    {
        if (request.ItemTemplateId == 0 || request.Quantity == 0)
        {
            LOG_WARN("Survival", "ContainerDeposit ignored: invalid item request playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId) +
                " itemTemplateId=" + std::to_string(request.ItemTemplateId) +
                " quantity=" + std::to_string(request.Quantity));
            return;
        }

        PlayerSession* player = nullptr;
        WorldObject object;
        const WorldObjectTemplateDefinition* objectTemplate = nullptr;
        if (!ValidateSurvivalContainerAccess(playerId,
                                             request.WorldObjectId,
                                             "ContainerDeposit",
                                             player,
                                             object,
                                             objectTemplate))
            return;

        SurvivalInventoryStore inventoryStore(m_RuntimeConfig.SurvivalInventorySavePath);
        SurvivalContainerStore containerStore(m_RuntimeConfig.SurvivalContainerSavePath);

        const auto consumeResult = inventoryStore.ConsumeItems(
            playerId,
            std::vector<SurvivalInventoryRequirement>{ SurvivalInventoryRequirement{
                request.ItemTemplateId,
                request.Quantity
            } });
        if (!consumeResult.Success)
        {
            LOG_WARN("Survival", "ContainerDeposit ignored: inventory consume failed playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId) +
                " itemTemplateId=" + std::to_string(request.ItemTemplateId) +
                " quantity=" + std::to_string(request.Quantity) +
                " error=" + consumeResult.Error);
            return;
        }

        const auto addResult = containerStore.AddItem(object.ObjectId,
                                                     request.ItemTemplateId,
                                                     request.Quantity);
        if (!addResult.Success)
        {
            const auto refundResult = inventoryStore.AddItem(playerId,
                                                             request.ItemTemplateId,
                                                             request.Quantity);
            for (const auto& updatedItem : consumeResult.UpdatedItems)
            {
                SendSurvivalInventoryUpdate(playerId,
                                            updatedItem.SlotIndex,
                                            updatedItem.ItemTemplateId,
                                            updatedItem.Quantity);
            }
            if (refundResult.Success)
            {
                SendSurvivalInventoryUpdate(playerId,
                                            refundResult.SlotIndex,
                                            request.ItemTemplateId,
                                            refundResult.NewQuantity);
            }
            LOG_WARN("Survival", "ContainerDeposit failed: container add failed playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(object.ObjectId) +
                " itemTemplateId=" + std::to_string(request.ItemTemplateId) +
                " quantity=" + std::to_string(request.Quantity) +
                " refundSuccess=" + std::to_string(refundResult.Success ? 1 : 0) +
                " error=" + addResult.Error);
            return;
        }

        for (const auto& updatedItem : consumeResult.UpdatedItems)
        {
            SendSurvivalInventoryUpdate(playerId,
                                        updatedItem.SlotIndex,
                                        updatedItem.ItemTemplateId,
                                        updatedItem.Quantity);
        }

        const auto snapshot = containerStore.LoadContainer(object.ObjectId);
        if (snapshot.Success)
            SendSurvivalContainerSnapshotToPlayer(playerId, object.ObjectId, snapshot.Items);
        else
            LOG_WARN("Survival", "ContainerDeposit snapshot reload failed playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(object.ObjectId) +
                " error=" + snapshot.Error);

        LOG_INFO("Survival", "ContainerDeposit moved item playerId=" +
            std::to_string(playerId) +
            " worldObjectId=" + std::to_string(object.ObjectId) +
            " itemTemplateId=" + std::to_string(request.ItemTemplateId) +
            " quantity=" + std::to_string(request.Quantity) +
            " ownerPlayerId=" + std::to_string(object.OwnerPlayerId) +
            " templateCode=" + std::string(objectTemplate ? objectTemplate->Code : "unknown"));
    }

    void WorldManager::HandleContainerWithdraw(
        uint32_t playerId,
        const Protocol::CMsgContainerTransfer& request)
    {
        if (request.ItemTemplateId == 0 || request.Quantity == 0)
        {
            LOG_WARN("Survival", "ContainerWithdraw ignored: invalid item request playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId) +
                " itemTemplateId=" + std::to_string(request.ItemTemplateId) +
                " quantity=" + std::to_string(request.Quantity));
            return;
        }

        PlayerSession* player = nullptr;
        WorldObject object;
        const WorldObjectTemplateDefinition* objectTemplate = nullptr;
        if (!ValidateSurvivalContainerAccess(playerId,
                                             request.WorldObjectId,
                                             "ContainerWithdraw",
                                             player,
                                             object,
                                             objectTemplate))
            return;

        SurvivalInventoryStore inventoryStore(m_RuntimeConfig.SurvivalInventorySavePath);
        SurvivalContainerStore containerStore(m_RuntimeConfig.SurvivalContainerSavePath);

        const auto removeResult = containerStore.RemoveItems(
            object.ObjectId,
            std::vector<SurvivalContainerRequirement>{ SurvivalContainerRequirement{
                request.ItemTemplateId,
                request.Quantity
            } });
        if (!removeResult.Success)
        {
            LOG_WARN("Survival", "ContainerWithdraw ignored: container remove failed playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId) +
                " itemTemplateId=" + std::to_string(request.ItemTemplateId) +
                " quantity=" + std::to_string(request.Quantity) +
                " error=" + removeResult.Error);
            return;
        }

        const auto addResult = inventoryStore.AddItem(playerId,
                                                     request.ItemTemplateId,
                                                     request.Quantity);
        if (!addResult.Success)
        {
            const auto restoreResult = containerStore.AddItem(object.ObjectId,
                                                              request.ItemTemplateId,
                                                              request.Quantity);
            const auto snapshot = containerStore.LoadContainer(object.ObjectId);
            if (snapshot.Success)
                SendSurvivalContainerSnapshotToPlayer(playerId, object.ObjectId, snapshot.Items);
            else
                LOG_WARN("Survival", "ContainerWithdraw rollback snapshot reload failed playerId=" +
                    std::to_string(playerId) +
                    " worldObjectId=" + std::to_string(object.ObjectId) +
                    " error=" + snapshot.Error);

            LOG_WARN("Survival", "ContainerWithdraw failed: inventory add failed playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(object.ObjectId) +
                " itemTemplateId=" + std::to_string(request.ItemTemplateId) +
                " quantity=" + std::to_string(request.Quantity) +
                " restoreSuccess=" + std::to_string(restoreResult.Success ? 1 : 0) +
                " error=" + addResult.Error);
            return;
        }

        SendSurvivalInventoryUpdate(playerId,
                                    addResult.SlotIndex,
                                    request.ItemTemplateId,
                                    addResult.NewQuantity);

        const auto snapshot = containerStore.LoadContainer(object.ObjectId);
        if (snapshot.Success)
            SendSurvivalContainerSnapshotToPlayer(playerId, object.ObjectId, snapshot.Items);
        else
            LOG_WARN("Survival", "ContainerWithdraw snapshot reload failed playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(object.ObjectId) +
                " error=" + snapshot.Error);

        LOG_INFO("Survival", "ContainerWithdraw moved item playerId=" +
            std::to_string(playerId) +
            " worldObjectId=" + std::to_string(object.ObjectId) +
            " itemTemplateId=" + std::to_string(request.ItemTemplateId) +
            " quantity=" + std::to_string(request.Quantity) +
            " ownerPlayerId=" + std::to_string(object.OwnerPlayerId) +
            " templateCode=" + std::string(objectTemplate ? objectTemplate->Code : "unknown"));
    }

    void WorldManager::HandleHarvest(uint32_t playerId, const Protocol::CMsgHarvest& request)
    {
        auto* player = GetPlayer(playerId);
        if (!player)
        {
            LOG_WARN("Survival", "Harvest ignored: missing player playerId=" +
                std::to_string(playerId) +
                " targetObjectId=" + std::to_string(request.TargetObjectId));
            return;
        }

        if (!player->IsAlive())
        {
            LOG_WARN("Survival", "Harvest ignored: dead player playerId=" +
                std::to_string(playerId) +
                " targetObjectId=" + std::to_string(request.TargetObjectId));
            return;
        }

        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
        {
            LOG_WARN("Survival", "Harvest ignored outside co-op mode playerId=" +
                std::to_string(playerId) +
                " mode=" + ToString(m_RuntimeConfig.Mode) +
                " targetObjectId=" + std::to_string(request.TargetObjectId));
            return;
        }

        WorldObject object;
        if (!m_WorldObjects.TryGet(request.TargetObjectId, object) ||
            object.State == WorldObjectState::Removed)
        {
            LOG_WARN("Survival", "Harvest ignored: object not found playerId=" +
                std::to_string(playerId) +
                " targetObjectId=" + std::to_string(request.TargetObjectId));
            return;
        }

        std::string mapName = player->GetState().MapName;
        if (mapName.empty())
            mapName = m_RuntimeConfig.DefaultMapName;
        if (object.WorldId != m_RuntimeConfig.WorldId || object.MapName != mapName)
        {
            LOG_WARN("Survival", "Harvest ignored: wrong world/map playerId=" +
                std::to_string(playerId) +
                " targetObjectId=" + std::to_string(request.TargetObjectId) +
                " objectWorldId=" + object.WorldId +
                " objectMapName=" + object.MapName);
            return;
        }

        const WorldObjectTemplateDefinition* objectTemplate =
            FindWorldObjectTemplate(object.TemplateId);
        if (!objectTemplate || !objectTemplate->Harvestable ||
            object.Type != WorldObjectType::Resource)
        {
            LOG_WARN("Survival", "Harvest ignored: object template is not harvestable playerId=" +
                std::to_string(playerId) +
                " targetObjectId=" + std::to_string(request.TargetObjectId) +
                " templateId=" + std::to_string(object.TemplateId));
            return;
        }

        if (object.State != WorldObjectState::Active || object.CurrentHealth == 0)
        {
            LOG_WARN("Survival", "Harvest ignored: object is not active playerId=" +
                std::to_string(playerId) +
                " targetObjectId=" + std::to_string(request.TargetObjectId));
            return;
        }

        const auto& playerPos = player->GetPosition();
        if (!IsWithinXZRange(playerPos.X, playerPos.Z,
                             object.Transform.PosX, object.Transform.PosZ,
                             SurvivalHarvestActionRange))
        {
            LOG_WARN("Survival", "Harvest ignored: out of range playerId=" +
                std::to_string(playerId) +
                " targetObjectId=" + std::to_string(request.TargetObjectId));
            return;
        }

        WorldObject previous = object;
        const uint32_t damage = (std::min)(object.CurrentHealth, SurvivalHarvestDamage);
        object.CurrentHealth -= damage;
        if (object.CurrentHealth == 0)
            object.State = WorldObjectState::Depleted;

        m_WorldObjects.AddOrUpdate(object);
        if (!PersistWorldObjectUpsert(object))
        {
            m_WorldObjects.AddOrUpdate(previous);
            LOG_WARN("Survival", "Harvest persistence failed; restored objectId=" +
                std::to_string(object.ObjectId) +
                " playerId=" + std::to_string(playerId));
            return;
        }

        BroadcastWorldObjectUpdate(object, player->GetMapId(), player->GetChannelId());

        const auto& reward = objectTemplate->HarvestReward;
        uint32_t rewardQuantity = reward.QuantityPerHit;
        if (object.State == WorldObjectState::Depleted && previous.State != WorldObjectState::Depleted)
            rewardQuantity += reward.DepletedBonusQuantity;

        if (reward.ItemTemplateId != 0 && rewardQuantity > 0)
        {
            SurvivalInventoryStore inventoryStore(m_RuntimeConfig.SurvivalInventorySavePath);
            const auto inventoryResult =
                inventoryStore.AddItem(playerId, reward.ItemTemplateId, rewardQuantity);

            if (!inventoryResult.Success)
            {
                LOG_WARN("Survival", "Harvest reward inventory failed playerId=" +
                    std::to_string(playerId) +
                    " targetObjectId=" + std::to_string(object.ObjectId) +
                    " templateId=" + std::to_string(object.TemplateId) +
                    " itemTemplateId=" + std::to_string(reward.ItemTemplateId) +
                    " itemCode=" + std::string(reward.ItemCode) +
                    " quantity=" + std::to_string(rewardQuantity) +
                    " path=" + m_RuntimeConfig.SurvivalInventorySavePath +
                    " error=" + inventoryResult.Error);
            }
            else
            {
                SendSurvivalInventoryUpdate(playerId,
                                            inventoryResult.SlotIndex,
                                            reward.ItemTemplateId,
                                            inventoryResult.NewQuantity);

                LOG_INFO("Survival", "Harvest reward granted playerId=" +
                    std::to_string(playerId) +
                    " targetObjectId=" + std::to_string(object.ObjectId) +
                    " templateId=" + std::to_string(object.TemplateId) +
                    " itemTemplateId=" + std::to_string(reward.ItemTemplateId) +
                    " itemCode=" + std::string(reward.ItemCode) +
                    " quantity=" + std::to_string(rewardQuantity) +
                    " slotIndex=" + std::to_string(inventoryResult.SlotIndex) +
                    " newQuantity=" + std::to_string(inventoryResult.NewQuantity) +
                    " inventoryMutation=file");
            }
        }

        LOG_INFO("Survival", "Harvest applied playerId=" + std::to_string(playerId) +
            " targetObjectId=" + std::to_string(object.ObjectId) +
            " templateId=" + std::to_string(object.TemplateId) +
            " damage=" + std::to_string(damage) +
            " hp=" + std::to_string(object.CurrentHealth) +
            " toolItemId=" + std::to_string(request.ToolItemId));
    }

    void WorldManager::HandleCraft(uint32_t playerId, const Protocol::CMsgCraft& request)
    {
        if (request.Quantity == 0)
        {
            LOG_WARN("Survival", "Craft ignored: invalid quantity playerId=" +
                std::to_string(playerId) +
                " recipeId=" + std::to_string(request.RecipeId));
            return;
        }

        auto* player = GetPlayer(playerId);
        if (!player)
        {
            LOG_WARN("Survival", "Craft ignored: missing player playerId=" +
                std::to_string(playerId) +
                " recipeId=" + std::to_string(request.RecipeId));
            return;
        }

        if (!player->IsAlive())
        {
            LOG_WARN("Survival", "Craft ignored: dead player playerId=" +
                std::to_string(playerId) +
                " recipeId=" + std::to_string(request.RecipeId));
            return;
        }

        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
        {
            LOG_WARN("Survival", "Craft ignored outside co-op mode playerId=" +
                std::to_string(playerId) +
                " mode=" + ToString(m_RuntimeConfig.Mode) +
                " recipeId=" + std::to_string(request.RecipeId));
            return;
        }

        const SurvivalCraftRecipe* recipe = FindSurvivalCraftRecipe(request.RecipeId);
        if (!recipe)
        {
            LOG_WARN("Survival", "Craft ignored: unknown recipe playerId=" +
                std::to_string(playerId) +
                " recipeId=" + std::to_string(request.RecipeId));
            return;
        }

        const uint32_t craftQuantity = request.Quantity;
        const std::vector<SurvivalInventoryRequirement> requirements =
            CraftIngredientsToRequirements(*recipe, craftQuantity);
        if (requirements.empty())
        {
            LOG_WARN("Survival", "Craft ignored: recipe has no requirements playerId=" +
                std::to_string(playerId) +
                " recipeId=" + std::to_string(request.RecipeId) +
                " recipeCode=" + std::string(recipe->Code));
            return;
        }

        SurvivalInventoryStore inventoryStore(m_RuntimeConfig.SurvivalInventorySavePath);
        const auto consumeResult = inventoryStore.ConsumeItems(playerId, requirements);
        if (!consumeResult.Success)
        {
            LOG_WARN("Survival", "Craft ignored: insufficient ingredients playerId=" +
                std::to_string(playerId) +
                " recipeId=" + std::to_string(request.RecipeId) +
                " recipeCode=" + std::string(recipe->Code) +
                " quantity=" + std::to_string(request.Quantity) +
                " error=" + consumeResult.Error);
            return;
        }

        const uint32_t outputQuantity = recipe->OutputQuantity * craftQuantity;
        const auto addResult = inventoryStore.AddItem(playerId,
                                                      recipe->OutputItemTemplateId,
                                                      outputQuantity);
        if (!addResult.Success)
        {
            for (const auto& updatedItem : consumeResult.UpdatedItems)
            {
                SendSurvivalInventoryUpdate(playerId,
                                            updatedItem.SlotIndex,
                                            updatedItem.ItemTemplateId,
                                            updatedItem.Quantity);
            }

            bool allRefundsSucceeded = true;
            for (const auto& requirement : requirements)
            {
                const auto refundResult =
                    inventoryStore.AddItem(playerId,
                                           requirement.ItemTemplateId,
                                           requirement.Quantity);
                allRefundsSucceeded = allRefundsSucceeded && refundResult.Success;
                if (refundResult.Success)
                {
                    SendSurvivalInventoryUpdate(playerId,
                                                refundResult.SlotIndex,
                                                requirement.ItemTemplateId,
                                                refundResult.NewQuantity);
                }
                else
                {
                    LOG_WARN("Survival", "Craft refund failed playerId=" +
                        std::to_string(playerId) +
                        " recipeId=" + std::to_string(request.RecipeId) +
                        " itemTemplateId=" + std::to_string(requirement.ItemTemplateId) +
                        " quantity=" + std::to_string(requirement.Quantity) +
                        " error=" + refundResult.Error);
                }
            }

            LOG_WARN("Survival", "Craft failed: output add failed playerId=" +
                std::to_string(playerId) +
                " recipeId=" + std::to_string(request.RecipeId) +
                " recipeCode=" + std::string(recipe->Code) +
                " outputItemTemplateId=" + std::to_string(recipe->OutputItemTemplateId) +
                " outputQuantity=" + std::to_string(outputQuantity) +
                " allRefundsSucceeded=" + std::to_string(allRefundsSucceeded ? 1 : 0) +
                " error=" + addResult.Error);
            return;
        }

        for (const auto& updatedItem : consumeResult.UpdatedItems)
        {
            SendSurvivalInventoryUpdate(playerId,
                                        updatedItem.SlotIndex,
                                        updatedItem.ItemTemplateId,
                                        updatedItem.Quantity);
        }
        SendSurvivalInventoryUpdate(playerId,
                                    addResult.SlotIndex,
                                    recipe->OutputItemTemplateId,
                                    addResult.NewQuantity);

        LOG_INFO("Survival", "Craft completed playerId=" + std::to_string(playerId) +
            " recipeId=" + std::to_string(request.RecipeId) +
            " recipeCode=" + std::string(recipe->Code) +
            " quantity=" + std::to_string(request.Quantity) +
            " outputItemTemplateId=" + std::to_string(recipe->OutputItemTemplateId) +
            " outputItemCode=" + std::string(recipe->OutputItemCode) +
            " outputQuantity=" + std::to_string(outputQuantity) +
            " slotIndex=" + std::to_string(addResult.SlotIndex) +
            " newQuantity=" + std::to_string(addResult.NewQuantity));
    }

    void WorldManager::HandleBuildPlace(uint32_t playerId, const Protocol::CMsgBuildPlace& request)
    {
        auto* player = GetPlayer(playerId);
        if (!player)
        {
            LOG_WARN("Survival", "BuildPlace ignored: missing player playerId=" +
                std::to_string(playerId) +
                " templateId=" + std::to_string(request.BuildableTemplateId));
            return;
        }

        if (!player->IsAlive())
        {
            LOG_WARN("Survival", "BuildPlace ignored: dead player playerId=" +
                std::to_string(playerId) +
                " templateId=" + std::to_string(request.BuildableTemplateId));
            return;
        }

        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
        {
            LOG_WARN("Survival", "BuildPlace ignored outside co-op mode playerId=" +
                std::to_string(playerId) +
                " mode=" + ToString(m_RuntimeConfig.Mode) +
                " templateId=" + std::to_string(request.BuildableTemplateId));
            return;
        }

        const WorldObjectTemplateDefinition* buildTemplate =
            FindWorldObjectTemplate(request.BuildableTemplateId);
        if (!buildTemplate || !buildTemplate->Buildable ||
            (buildTemplate->Type != WorldObjectType::PlacedBuilding &&
             buildTemplate->Type != WorldObjectType::Container))
        {
            LOG_WARN("Survival", "BuildPlace ignored: invalid template playerId=" +
                std::to_string(playerId) +
                " templateId=" + std::to_string(request.BuildableTemplateId));
            return;
        }

        const auto& playerPos = player->GetPosition();
        if (!IsWithinXZRange(playerPos.X, playerPos.Z,
                             request.PosX, request.PosZ,
                             SurvivalBuildActionRange))
        {
            LOG_WARN("Survival", "BuildPlace ignored: out of range playerId=" +
                std::to_string(playerId) +
                " templateId=" + std::to_string(request.BuildableTemplateId));
            return;
        }

        std::string mapName = player->GetState().MapName;
        if (mapName.empty())
            mapName = m_RuntimeConfig.DefaultMapName;
        const uint32_t playerMapId = player->GetMapId();
        const uint32_t playerChannelId = player->GetChannelId();
        const std::vector<SurvivalInventoryRequirement> buildCost =
            BuildCostToRequirements(*buildTemplate);
        SurvivalInventoryConsumeResult costResult;
        if (!buildCost.empty())
        {
            SurvivalInventoryStore inventoryStore(m_RuntimeConfig.SurvivalInventorySavePath);
            costResult = inventoryStore.ConsumeItems(playerId, buildCost);
            if (!costResult.Success)
            {
                LOG_WARN("Survival", "BuildPlace ignored: insufficient build cost playerId=" +
                    std::to_string(playerId) +
                    " templateId=" + std::to_string(request.BuildableTemplateId) +
                    " templateCode=" + std::string(buildTemplate->Code) +
                    " error=" + costResult.Error);
                return;
            }
        }

        WorldObjectCreateParams params;
        params.TemplateId = request.BuildableTemplateId;
        params.Type = buildTemplate->Type;
        params.State = WorldObjectState::Active;
        params.WorldId = m_RuntimeConfig.WorldId;
        params.MapName = mapName;
        params.Transform.PosX = request.PosX;
        params.Transform.PosY = request.PosY;
        params.Transform.PosZ = request.PosZ;
        params.Transform.RotY = request.RotY;
        params.CurrentHealth = buildTemplate->MaxHealth;
        params.MaxHealth = buildTemplate->MaxHealth;
        params.OwnerPlayerId = playerId;

        WorldObject object = m_WorldObjects.Create(params);
        if (!PersistWorldObjectUpsert(object))
        {
            m_WorldObjects.Remove(object.ObjectId);
            if (!buildCost.empty())
            {
                SurvivalInventoryStore inventoryStore(m_RuntimeConfig.SurvivalInventorySavePath);
                for (const auto& requirement : buildCost)
                {
                    const auto refundResult =
                        inventoryStore.AddItem(playerId,
                                               requirement.ItemTemplateId,
                                               requirement.Quantity);
                    if (refundResult.Success)
                    {
                        SendSurvivalInventoryUpdate(playerId,
                                                    refundResult.SlotIndex,
                                                    requirement.ItemTemplateId,
                                                    refundResult.NewQuantity);
                    }
                    else
                    {
                        LOG_WARN("Survival", "BuildPlace cost refund failed playerId=" +
                            std::to_string(playerId) +
                            " templateId=" + std::to_string(request.BuildableTemplateId) +
                            " itemTemplateId=" + std::to_string(requirement.ItemTemplateId) +
                            " quantity=" + std::to_string(requirement.Quantity) +
                            " error=" + refundResult.Error);
                    }
                }
            }

            LOG_WARN("Survival", "BuildPlace persistence failed; rolled back objectId=" +
                std::to_string(object.ObjectId) +
                " playerId=" + std::to_string(playerId));
            return;
        }

        for (const auto& updatedItem : costResult.UpdatedItems)
        {
            SendSurvivalInventoryUpdate(playerId,
                                        updatedItem.SlotIndex,
                                        updatedItem.ItemTemplateId,
                                        updatedItem.Quantity);
        }

        BroadcastWorldObjectSpawn(object, playerMapId, playerChannelId);

        LOG_INFO("Survival", "BuildPlace created objectId=" +
            std::to_string(object.ObjectId) +
            " playerId=" + std::to_string(playerId) +
            " templateId=" + std::to_string(object.TemplateId) +
            " templateCode=" + std::string(buildTemplate->Code) +
            " mapName=" + mapName +
            " consumedCostEntries=" + std::to_string(costResult.AffectedRows));
    }

    void WorldManager::HandleBuildRemove(uint32_t playerId, const Protocol::CMsgBuildRemove& request)
    {
        auto* player = GetPlayer(playerId);
        if (!player)
        {
            LOG_WARN("Survival", "BuildRemove ignored: missing player playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId));
            return;
        }

        if (!player->IsAlive())
        {
            LOG_WARN("Survival", "BuildRemove ignored: dead player playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId));
            return;
        }

        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
        {
            LOG_WARN("Survival", "BuildRemove ignored outside co-op mode playerId=" +
                std::to_string(playerId) +
                " mode=" + ToString(m_RuntimeConfig.Mode) +
                " worldObjectId=" + std::to_string(request.WorldObjectId));
            return;
        }

        WorldObject object;
        if (!m_WorldObjects.TryGet(request.WorldObjectId, object) ||
            object.State == WorldObjectState::Removed)
        {
            LOG_WARN("Survival", "BuildRemove ignored: object not found playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId));
            return;
        }

        std::string mapName = player->GetState().MapName;
        if (mapName.empty())
            mapName = m_RuntimeConfig.DefaultMapName;
        if (object.WorldId != m_RuntimeConfig.WorldId || object.MapName != mapName)
        {
            LOG_WARN("Survival", "BuildRemove ignored: wrong world/map playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId) +
                " objectWorldId=" + object.WorldId +
                " objectMapName=" + object.MapName);
            return;
        }

        const WorldObjectTemplateDefinition* objectTemplate =
            FindWorldObjectTemplate(object.TemplateId);
        if (!objectTemplate || !objectTemplate->Removable ||
            (object.Type != WorldObjectType::PlacedBuilding &&
             object.Type != WorldObjectType::Container))
        {
            LOG_WARN("Survival", "BuildRemove ignored: object template is not removable playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId) +
                " templateId=" + std::to_string(object.TemplateId));
            return;
        }

        const uint32_t playerMapId = player->GetMapId();
        const uint32_t playerChannelId = player->GetChannelId();
        const auto& playerPos = player->GetPosition();
        if (!IsWithinXZRange(playerPos.X, playerPos.Z,
                             object.Transform.PosX, object.Transform.PosZ,
                             SurvivalBuildActionRange))
        {
            LOG_WARN("Survival", "BuildRemove ignored: out of range playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId));
            return;
        }

        WorldObject previous = object;
        if (!m_WorldObjects.MarkRemoved(object.ObjectId))
        {
            LOG_WARN("Survival", "BuildRemove ignored: failed to mark registry removed playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(request.WorldObjectId));
            return;
        }

        if (!PersistWorldObjectRemoved(object.ObjectId))
        {
            m_WorldObjects.AddOrUpdate(previous);
            LOG_WARN("Survival", "BuildRemove persistence failed; restored objectId=" +
                std::to_string(object.ObjectId) +
                " playerId=" + std::to_string(playerId));
            return;
        }

        object.State = WorldObjectState::Removed;
        object.CurrentHealth = 0;
        BroadcastWorldObjectDespawn(object, 0, playerMapId, playerChannelId);

        uint32_t refundedEntries = 0;
        const std::vector<SurvivalInventoryRequirement> refundCost =
            BuildCostToRequirements(*objectTemplate);
        if (!refundCost.empty())
        {
            SurvivalInventoryStore inventoryStore(m_RuntimeConfig.SurvivalInventorySavePath);
            for (const auto& requirement : refundCost)
            {
                const auto refundResult =
                    inventoryStore.AddItem(playerId,
                                           requirement.ItemTemplateId,
                                           requirement.Quantity);
                if (refundResult.Success)
                {
                    ++refundedEntries;
                    SendSurvivalInventoryUpdate(playerId,
                                                refundResult.SlotIndex,
                                                requirement.ItemTemplateId,
                                                refundResult.NewQuantity);
                }
                else
                {
                    LOG_WARN("Survival", "BuildRemove refund failed playerId=" +
                        std::to_string(playerId) +
                        " ownerPlayerId=" + std::to_string(object.OwnerPlayerId) +
                        " objectId=" + std::to_string(object.ObjectId) +
                        " refundReceiverId=" + std::to_string(playerId) +
                        " refundPolicy=shared_base_refund_to_remover" +
                        " itemTemplateId=" + std::to_string(requirement.ItemTemplateId) +
                        " quantity=" + std::to_string(requirement.Quantity) +
                        " error=" + refundResult.Error);
                }
            }
        }

        LOG_INFO("Survival", "BuildRemove removed objectId=" +
            std::to_string(object.ObjectId) +
            " playerId=" + std::to_string(playerId) +
            " ownerPlayerId=" + std::to_string(object.OwnerPlayerId) +
            " templateId=" + std::to_string(object.TemplateId) +
            " templateCode=" + std::string(objectTemplate->Code) +
            " refundReceiverId=" + std::to_string(playerId) +
            " refundPolicy=shared_base_refund_to_remover" +
            " refundedCostEntries=" + std::to_string(refundedEntries));
    }

    uint32_t WorldManager::SpawnLootBoxForMonsterDeath(const MonsterDeathLootContext& context)
    {
        return m_LootBoxService.SpawnForMonsterDeath(context);
    }

    bool WorldManager::ReloadLootTables()
    {
        return m_LootTableService.Reload();
    }

    bool WorldManager::ReloadDropModifiers()
    {
        return m_DropModifierService.Reload();
    }

    void WorldManager::FlushFarmStates()
    {
        m_PlayerFarmStateService.FlushDirty();
    }

    bool WorldManager::RefreshMonsterSpawnsFromDB(bool broadcastChanges)
    {
        if (!m_DBPool)
            return false;

        auto result = m_DBPool->Execute(
            "SELECT ms.id, mt.id, mt.code, mt.display_name, mt.model_dir, mt.model_file, "
            "COALESCE(mt.texture_path, ''), COALESCE(mt.model_rotation_x, 0), "
            "COALESCE(mt.model_rotation_y, 0), COALESCE(mt.model_rotation_z, 0), "
            "COALESCE(mt.idle_anim, ''), COALESCE(mt.run_anim, ''), "
            "COALESCE(mt.attack1_anim, ''), COALESCE(mt.attack2_anim, ''), "
            "COALESCE(mt.death_anim, ''), ms.map_name, "
            "ms.pos_x, ms.pos_y, ms.pos_z, ms.rotation_y, "
            "COALESCE(ms.scale_override, mt.scale), "
            "COALESCE(ms.max_hp_override, mt.max_hp), "
            "COALESCE(ms.attack_damage_override, mt.attack_damage), "
            "COALESCE(ms.defense_override, mt.defense), "
            "COALESCE(ms.exp_reward_override, mt.exp_reward), "
            "COALESCE(ms.respawn_seconds_override, mt.respawn_seconds) "
            "FROM monster_spawns ms "
            "JOIN monster_types mt ON mt.id = ms.monster_type_id "
            "WHERE ms.enabled = TRUE AND mt.enabled = TRUE "
            "ORDER BY ms.id");

        if (!result.Success)
        {
            LOG_WARN("Monsters", "Could not load monster spawns: " + result.Error);
            return false;
        }

        std::unordered_map<uint64_t, ServerMonsterSpawn> next;
        next.reserve(result.Rows.size());

        for (const auto& row : result.Rows)
        {
            if (row.size() < 26)
                continue;

            ServerMonsterSpawn spawn;
            spawn.SpawnId = ParseUInt64(row[0]);
            if (spawn.SpawnId == 0)
                continue;

            spawn.EntityId = MonsterEntityIdFromSpawnId(spawn.SpawnId);
            spawn.MonsterTypeId = ParseUInt64(row[1]);
            spawn.MonsterCode = row[2];
            spawn.DisplayName = row[3];
            spawn.ModelDir = row[4];
            spawn.ModelFile = row[5];
            spawn.TexturePath = row[6];
            spawn.ModelRotationX = ParseFloat(row[7]);
            spawn.ModelRotationY = ParseFloat(row[8]);
            spawn.ModelRotationZ = ParseFloat(row[9]);
            spawn.IdleAnim = row[10];
            spawn.RunAnim = row[11];
            spawn.Attack1Anim = row[12];
            spawn.Attack2Anim = row[13];
            spawn.DeathAnim = row[14];
            spawn.MapName = row[15];
            spawn.PosX = ParseFloat(row[16]);
            spawn.PosY = ParseFloat(row[17]);
            spawn.PosZ = ParseFloat(row[18]);
            spawn.RotationY = ParseFloat(row[19]);
            spawn.Scale = (std::max)(0.001f, ParseFloat(row[20], 0.02f));
            spawn.MaxHP = (std::max)(1u, ParseUInt32(row[21], 100));
            spawn.CurrentHP = spawn.MaxHP;
            spawn.AttackDamage = (std::max)(0, ParseInt32(row[22], 10));
            spawn.Defense = (std::max)(0, ParseInt32(row[23], 0));
            spawn.ExpReward = (std::max)(0, ParseInt32(row[24], 1000));
            spawn.RespawnSeconds = (std::max)(0.0f, ParseFloat(row[25], 5.0f));

            next[spawn.SpawnId] = std::move(spawn);
        }

        auto sameSpawn = [](const ServerMonsterSpawn& a, const ServerMonsterSpawn& b)
        {
            return a.EntityId == b.EntityId &&
                a.SpawnId == b.SpawnId &&
                a.MonsterTypeId == b.MonsterTypeId &&
                a.MapName == b.MapName &&
                a.MonsterCode == b.MonsterCode &&
                a.DisplayName == b.DisplayName &&
                a.ModelDir == b.ModelDir &&
                a.ModelFile == b.ModelFile &&
                a.TexturePath == b.TexturePath &&
                a.IdleAnim == b.IdleAnim &&
                a.RunAnim == b.RunAnim &&
                a.Attack1Anim == b.Attack1Anim &&
                a.Attack2Anim == b.Attack2Anim &&
                a.DeathAnim == b.DeathAnim &&
                a.ModelRotationX == b.ModelRotationX &&
                a.ModelRotationY == b.ModelRotationY &&
                a.ModelRotationZ == b.ModelRotationZ &&
                a.PosX == b.PosX &&
                a.PosY == b.PosY &&
                a.PosZ == b.PosZ &&
                a.RotationY == b.RotationY &&
                a.Scale == b.Scale &&
                a.MaxHP == b.MaxHP &&
                a.AttackDamage == b.AttackDamage &&
                a.Defense == b.Defense &&
                a.ExpReward == b.ExpReward &&
                a.RespawnSeconds == b.RespawnSeconds;
        };

        std::vector<std::pair<uint32_t, std::string>> despawns;
        std::vector<ServerMonsterSpawn> spawns;

        {
            std::unique_lock lock(m_MonsterSpawnsMutex);

            for (const auto& [spawnId, oldSpawn] : m_MonsterSpawnsById)
            {
                auto it = next.find(spawnId);
                if (it == next.end())
                {
                    despawns.emplace_back(oldSpawn.EntityId, oldSpawn.MapName);
                    m_MonsterRuntimeBySpawnId.erase(spawnId);
                }
                else if (!sameSpawn(oldSpawn, it->second))
                {
                    despawns.emplace_back(oldSpawn.EntityId, oldSpawn.MapName);

                    ServerMonsterRuntime runtime;
                    runtime.CurrentHP = it->second.MaxHP;
                    runtime.Alive = true;
                    runtime.RespawnRemaining = 0.0f;
                    m_MonsterRuntimeBySpawnId[spawnId] = runtime;

                    auto spawn = it->second;
                    spawn.CurrentHP = runtime.CurrentHP;
                    spawns.push_back(std::move(spawn));
                }
            }

            for (const auto& [spawnId, newSpawn] : next)
            {
                if (m_MonsterSpawnsById.find(spawnId) == m_MonsterSpawnsById.end())
                {
                    ServerMonsterRuntime runtime;
                    runtime.CurrentHP = newSpawn.MaxHP;
                    runtime.Alive = true;
                    runtime.RespawnRemaining = 0.0f;
                    m_MonsterRuntimeBySpawnId[spawnId] = runtime;

                    auto spawn = newSpawn;
                    spawn.CurrentHP = runtime.CurrentHP;
                    spawns.push_back(std::move(spawn));
                }
                else
                {
                    auto& runtime = m_MonsterRuntimeBySpawnId[spawnId];
                    if (runtime.CurrentHP == 0 && runtime.Alive)
                        runtime.CurrentHP = newSpawn.MaxHP;
                    runtime.CurrentHP = (std::min)(runtime.CurrentHP, newSpawn.MaxHP);
                }
            }

            m_MonsterSpawnsById = std::move(next);
        }

        if (broadcastChanges)
        {
            for (const auto& [entityId, mapName] : despawns)
                BroadcastMonsterDespawn(entityId, mapName);
            for (const auto& spawn : spawns)
                BroadcastMonsterSpawn(spawn);
        }

        if (!spawns.empty() || !despawns.empty())
        {
            LOG_INFO("Monsters", "DB monster sync: active=" +
                std::to_string(result.RowCount) +
                " spawns=" + std::to_string(spawns.size()) +
                " despawns=" + std::to_string(despawns.size()));
        }

        return true;
    }

    bool WorldManager::LoadWorldObjectsFromStore()
    {
        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
        {
            LOG_INFO("Survival", "World object load skipped outside co-op mode");
            return true;
        }

        if (m_RuntimeConfig.WorldObjectStore == WorldObjectStoreKind::File)
        {
            WorldObjectFileStore store(m_RuntimeConfig.WorldObjectSavePath);
            auto result = store.LoadIntoRegistry(
                m_RuntimeConfig.WorldId,
                m_RuntimeConfig.DefaultMapName,
                m_WorldObjects);

            if (!result.Success)
            {
                LOG_WARN("Survival", "World object file load failed for worldId=" +
                    m_RuntimeConfig.WorldId +
                    " mapName=" + m_RuntimeConfig.DefaultMapName +
                    " path=" + m_RuntimeConfig.WorldObjectSavePath +
                    " error=" + result.Error);
                return false;
            }

            LOG_INFO("Survival", "Loaded " + std::to_string(result.AffectedRows) +
                " persisted world objects from file path=" + m_RuntimeConfig.WorldObjectSavePath +
                " worldId=" + m_RuntimeConfig.WorldId +
                " mapName=" + m_RuntimeConfig.DefaultMapName);
            return EnsureStarterIslandResourcesSeeded();
        }

        if (!m_DBPool)
        {
            LOG_WARN("Survival", "World object DB load skipped: DB pool is not configured");
            return false;
        }

        WorldObjectPersistence persistence(*m_DBPool);
        auto result = persistence.LoadIntoRegistry(
            m_RuntimeConfig.WorldId,
            m_RuntimeConfig.DefaultMapName,
            m_WorldObjects);

        if (!result.Success)
        {
            LOG_WARN("Survival", "World object DB load failed for worldId=" +
                m_RuntimeConfig.WorldId +
                " mapName=" + m_RuntimeConfig.DefaultMapName +
                " error=" + result.Error);
            return false;
        }

        LOG_INFO("Survival", "Loaded " + std::to_string(result.AffectedRows) +
            " persisted world objects for worldId=" + m_RuntimeConfig.WorldId +
            " mapName=" + m_RuntimeConfig.DefaultMapName);
        return true;
    }

    bool WorldManager::EnsureStarterIslandResourcesSeeded()
    {
        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival ||
            m_RuntimeConfig.WorldObjectStore != WorldObjectStoreKind::File)
        {
            return true;
        }

        auto snapshot = m_WorldObjects.SnapshotByWorldMap(
            m_RuntimeConfig.WorldId,
            m_RuntimeConfig.DefaultMapName);
        if (!snapshot.empty())
            return true;

        size_t createdCount = 0;
        for (const auto& seed : StarterIslandResourceSeeds)
        {
            const WorldObjectTemplateDefinition* definition =
                FindWorldObjectTemplate(seed.TemplateId);
            if (!definition || definition->Type != WorldObjectType::Resource)
            {
                LOG_WARN("Survival", "Starter resource seed skipped invalid templateId=" +
                    std::to_string(seed.TemplateId));
                continue;
            }

            WorldObjectCreateParams params;
            params.TemplateId = seed.TemplateId;
            params.Type = definition->Type;
            params.State = WorldObjectState::Active;
            params.WorldId = m_RuntimeConfig.WorldId;
            params.MapName = m_RuntimeConfig.DefaultMapName;
            params.Transform.PosX = seed.PosX;
            params.Transform.PosY = seed.PosY;
            params.Transform.PosZ = seed.PosZ;
            params.Transform.RotY = seed.RotY;
            params.CurrentHealth = definition->MaxHealth;
            params.MaxHealth = definition->MaxHealth;
            params.OwnerPlayerId = 0;

            WorldObject object = m_WorldObjects.Create(params);
            if (!PersistWorldObjectUpsert(object))
            {
                m_WorldObjects.Remove(object.ObjectId);
                LOG_WARN("Survival", "Starter resource seed failed objectId=" +
                    std::to_string(object.ObjectId) +
                    " templateId=" + std::to_string(seed.TemplateId));
                return false;
            }

            ++createdCount;
        }

        LOG_INFO("Survival", "Seeded " + std::to_string(createdCount) +
            " starter island resources worldId=" + m_RuntimeConfig.WorldId +
            " mapName=" + m_RuntimeConfig.DefaultMapName +
            " path=" + m_RuntimeConfig.WorldObjectSavePath);

        return true;
    }

    bool WorldManager::PersistWorldObjectUpsert(const WorldObject& object)
    {
        if (m_RuntimeConfig.WorldObjectStore == WorldObjectStoreKind::File)
        {
            WorldObjectFileStore store(m_RuntimeConfig.WorldObjectSavePath);
            auto result = store.Upsert(object);
            if (!result.Success)
            {
                LOG_WARN("Survival", "World object file upsert failed objectId=" +
                    std::to_string(object.ObjectId) +
                    " path=" + m_RuntimeConfig.WorldObjectSavePath +
                    " error=" + result.Error);
                return false;
            }
            return true;
        }

        if (!m_DBPool)
        {
            LOG_WARN("Survival", "World object SQL upsert skipped: DB pool is not configured objectId=" +
                std::to_string(object.ObjectId));
            return false;
        }

        WorldObjectPersistence persistence(*m_DBPool);
        auto result = persistence.Upsert(object);
        if (!result.Success)
        {
            LOG_WARN("Survival", "World object SQL upsert failed objectId=" +
                std::to_string(object.ObjectId) +
                " error=" + result.Error);
            return false;
        }

        return true;
    }

    bool WorldManager::PersistWorldObjectRemoved(uint32_t objectId)
    {
        if (m_RuntimeConfig.WorldObjectStore == WorldObjectStoreKind::File)
        {
            WorldObjectFileStore store(m_RuntimeConfig.WorldObjectSavePath);
            auto result = store.MarkRemoved(objectId);
            if (!result.Success)
            {
                LOG_WARN("Survival", "World object file remove failed objectId=" +
                    std::to_string(objectId) +
                    " path=" + m_RuntimeConfig.WorldObjectSavePath +
                    " error=" + result.Error);
                return false;
            }
            return true;
        }

        if (!m_DBPool)
        {
            LOG_WARN("Survival", "World object SQL remove skipped: DB pool is not configured objectId=" +
                std::to_string(objectId));
            return false;
        }

        WorldObjectPersistence persistence(*m_DBPool);
        auto result = persistence.MarkRemoved(objectId);
        if (!result.Success)
        {
            LOG_WARN("Survival", "World object SQL remove failed objectId=" +
                std::to_string(objectId) +
                " error=" + result.Error);
            return false;
        }

        return true;
    }

    void WorldManager::SendWorldObjectsToPlayer(uint32_t connectionId,
                                                uint32_t playerId,
                                                const std::string& playerMapName)
    {
        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
            return;

        std::string mapName = playerMapName;
        if (mapName.empty())
            mapName = m_RuntimeConfig.DefaultMapName;

        auto snapshot = m_WorldObjects.SnapshotByWorldMap(m_RuntimeConfig.WorldId, mapName);
        size_t sentCount = 0;
        for (const auto& object : snapshot)
        {
            if (object.State == WorldObjectState::Removed)
                continue;

            SendWorldObjectSpawnToConnection(connectionId, object);
            ++sentCount;
        }

        if (sentCount > 0)
        {
            LOG_INFO("Survival", "Sent " + std::to_string(sentCount) +
                " world objects to player " + std::to_string(playerId) +
                " worldId=" + m_RuntimeConfig.WorldId +
                " mapName=" + mapName);
        }
    }

    void WorldManager::SendSurvivalInventoryToPlayer(uint32_t playerId)
    {
        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
            return;

        SurvivalInventoryStore inventoryStore(m_RuntimeConfig.SurvivalInventorySavePath);
        const auto result = inventoryStore.LoadPlayerInventory(playerId);
        if (!result.Success)
        {
            LOG_WARN("Survival", "Inventory snapshot load failed playerId=" +
                std::to_string(playerId) +
                " path=" + m_RuntimeConfig.SurvivalInventorySavePath +
                " error=" + result.Error);
            return;
        }

        for (const auto& item : result.Items)
            SendSurvivalInventoryUpdate(playerId, item.SlotIndex, item.ItemTemplateId, item.Quantity);

        if (!result.Items.empty())
        {
            LOG_INFO("Survival", "Sent " + std::to_string(result.Items.size()) +
                " inventory slots to player " + std::to_string(playerId));
        }
    }

    bool WorldManager::ValidateSurvivalContainerAccess(
        uint32_t playerId,
        uint32_t worldObjectId,
        const char* action,
        PlayerSession*& outPlayer,
        WorldObject& outObject,
        const WorldObjectTemplateDefinition*& outTemplate)
    {
        outPlayer = nullptr;
        outObject = {};
        outTemplate = nullptr;

        auto* player = GetPlayer(playerId);
        if (!player)
        {
            LOG_WARN("Survival", std::string(action) +
                " ignored: missing player playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(worldObjectId));
            return false;
        }

        if (!player->IsAlive())
        {
            LOG_WARN("Survival", std::string(action) +
                " ignored: dead player playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(worldObjectId));
            return false;
        }

        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
        {
            LOG_WARN("Survival", std::string(action) +
                " ignored outside co-op mode playerId=" +
                std::to_string(playerId) +
                " mode=" + ToString(m_RuntimeConfig.Mode) +
                " worldObjectId=" + std::to_string(worldObjectId));
            return false;
        }

        WorldObject object;
        if (!m_WorldObjects.TryGet(worldObjectId, object) ||
            object.State != WorldObjectState::Active)
        {
            LOG_WARN("Survival", std::string(action) +
                " ignored: container not found or inactive playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(worldObjectId));
            return false;
        }

        std::string mapName = player->GetState().MapName;
        if (mapName.empty())
            mapName = m_RuntimeConfig.DefaultMapName;
        if (object.WorldId != m_RuntimeConfig.WorldId || object.MapName != mapName)
        {
            LOG_WARN("Survival", std::string(action) +
                " ignored: wrong world/map playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(worldObjectId) +
                " objectWorldId=" + object.WorldId +
                " objectMapName=" + object.MapName);
            return false;
        }

        const WorldObjectTemplateDefinition* objectTemplate =
            FindWorldObjectTemplate(object.TemplateId);
        if (!objectTemplate || object.Type != WorldObjectType::Container)
        {
            LOG_WARN("Survival", std::string(action) +
                " ignored: target is not a container playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(worldObjectId) +
                " templateId=" + std::to_string(object.TemplateId));
            return false;
        }

        const auto& playerPos = player->GetPosition();
        if (!IsWithinXZRange(playerPos.X, playerPos.Z,
                             object.Transform.PosX, object.Transform.PosZ,
                             SurvivalBuildActionRange))
        {
            LOG_WARN("Survival", std::string(action) +
                " ignored: container out of range playerId=" +
                std::to_string(playerId) +
                " worldObjectId=" + std::to_string(worldObjectId));
            return false;
        }

        outPlayer = player;
        outObject = object;
        outTemplate = objectTemplate;
        return true;
    }

    void WorldManager::SendSurvivalContainerSnapshotToPlayer(
        uint32_t playerId,
        uint32_t worldObjectId,
        const std::vector<SurvivalContainerItem>& items)
    {
        Network::PacketBuffer containerPkt(Protocol::Opcode::SMSG_CONTAINER_CONTENT);
        const uint16_t slotCount =
            static_cast<uint16_t>((std::min<size_t>)(items.size(), 64));
        containerPkt.WriteUInt32(worldObjectId);
        containerPkt.WriteUInt16(slotCount);
        for (uint16_t i = 0; i < slotCount; ++i)
        {
            const auto& item = items[i];
            containerPkt.WriteUInt32(item.SlotIndex);
            containerPkt.WriteUInt32(item.ItemTemplateId);
            containerPkt.WriteUInt16(
                static_cast<uint16_t>((std::min<uint32_t>)(item.Quantity, 65535u)));
        }
        SendToPlayer(playerId, containerPkt);
    }

    void WorldManager::SendSurvivalStateToPlayer(uint32_t playerId)
    {
        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
            return;

        auto* player = GetPlayer(playerId);
        if (!player)
            return;

        SurvivalRuntimeState survival;
        {
            std::lock_guard survivalLock(m_SurvivalMutex);
            survival = m_SurvivalStates.try_emplace(playerId).first->second;
        }

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_SURVIVAL_STATE_UPDATE);
        Protocol::SMsgSurvivalStateUpdate update;
        update.PlayerId = playerId;
        update.CurrentHP = player->GetStats().CurrentHP;
        update.MaxHP = player->GetStats().MaxHP;
        update.Hunger = survival.Hunger;
        update.Thirst = survival.Thirst;
        update.Stamina = survival.Stamina;
        update.Temperature = survival.Temperature;
        pkt.WriteStruct(update);
        SendToPlayer(playerId, pkt);
    }

    void WorldManager::UpdateSurvivalStates(float deltaTime)
    {
        if (m_RuntimeConfig.Mode != ServerMode::CoopSurvival)
            return;

        deltaTime = (std::max)(0.0f, deltaTime);
        m_SurvivalStateBroadcastTimer += deltaTime;
        const bool shouldBroadcast =
            m_SurvivalStateBroadcastTimer >= SURVIVAL_STATE_BROADCAST_INTERVAL;
        if (shouldBroadcast)
            m_SurvivalStateBroadcastTimer = 0.0f;

        struct SurvivalStateSnapshot
        {
            uint32_t PlayerId = 0;
            int32_t CurrentHP = 0;
            int32_t MaxHP = 0;
            int32_t Hunger = 100;
            int32_t Thirst = 100;
            int32_t Stamina = 100;
            int32_t Temperature = 20;
        };

        std::vector<SurvivalStateSnapshot> snapshots;
        {
            std::shared_lock playerLock(m_PlayersMutex);
            std::lock_guard survivalLock(m_SurvivalMutex);

            if (shouldBroadcast)
                snapshots.reserve(m_Players.size());

            for (const auto& [playerId, session] : m_Players)
            {
                auto& survival = m_SurvivalStates.try_emplace(playerId).first->second;

                survival.HungerAccumulator += deltaTime;
                while (survival.HungerAccumulator >= SurvivalHungerDrainInterval)
                {
                    survival.HungerAccumulator -= SurvivalHungerDrainInterval;
                    survival.Hunger = (std::max)(0, survival.Hunger - 1);
                }

                survival.ThirstAccumulator += deltaTime;
                while (survival.ThirstAccumulator >= SurvivalThirstDrainInterval)
                {
                    survival.ThirstAccumulator -= SurvivalThirstDrainInterval;
                    survival.Thirst = (std::max)(0, survival.Thirst - 1);
                }

                survival.Stamina = (std::min)(100, survival.Stamina + 1);

                if (shouldBroadcast)
                {
                    snapshots.push_back(SurvivalStateSnapshot{
                        playerId,
                        session->GetStats().CurrentHP,
                        session->GetStats().MaxHP,
                        survival.Hunger,
                        survival.Thirst,
                        survival.Stamina,
                        survival.Temperature
                    });
                }
            }
        }

        for (const auto& snapshot : snapshots)
        {
            Network::PacketBuffer pkt(Protocol::Opcode::SMSG_SURVIVAL_STATE_UPDATE);
            Protocol::SMsgSurvivalStateUpdate update;
            update.PlayerId = snapshot.PlayerId;
            update.CurrentHP = snapshot.CurrentHP;
            update.MaxHP = snapshot.MaxHP;
            update.Hunger = snapshot.Hunger;
            update.Thirst = snapshot.Thirst;
            update.Stamina = snapshot.Stamina;
            update.Temperature = snapshot.Temperature;
            pkt.WriteStruct(update);
            SendToPlayer(snapshot.PlayerId, pkt);
        }
    }

    void WorldManager::SendWorldObjectSpawnToConnection(uint32_t connectionId, const WorldObject& object)
    {
        if (!m_SendPacket)
            return;

        Protocol::SMsgWorldObjectSpawn spawn;
        spawn.WorldObjectId = object.ObjectId;
        spawn.TemplateId = object.TemplateId;
        spawn.ObjectType = static_cast<uint8_t>(object.Type);
        spawn.State = static_cast<uint8_t>(object.State);
        spawn.PosX = object.Transform.PosX;
        spawn.PosY = object.Transform.PosY;
        spawn.PosZ = object.Transform.PosZ;
        spawn.RotY = object.Transform.RotY;
        spawn.CurrentHealth = object.CurrentHealth;
        spawn.MaxHealth = object.MaxHealth;

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_WORLD_OBJECT_SPAWN);
        pkt.WriteStruct(spawn);
        m_SendPacket(connectionId, pkt);
    }

    void WorldManager::BroadcastWorldObjectSpawn(const WorldObject& object, uint32_t mapId, uint32_t channelId)
    {
        if (!m_SendPacket)
            return;

        Protocol::SMsgWorldObjectSpawn spawn;
        spawn.WorldObjectId = object.ObjectId;
        spawn.TemplateId = object.TemplateId;
        spawn.ObjectType = static_cast<uint8_t>(object.Type);
        spawn.State = static_cast<uint8_t>(object.State);
        spawn.PosX = object.Transform.PosX;
        spawn.PosY = object.Transform.PosY;
        spawn.PosZ = object.Transform.PosZ;
        spawn.RotY = object.Transform.RotY;
        spawn.CurrentHealth = object.CurrentHealth;
        spawn.MaxHealth = object.MaxHealth;

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_WORLD_OBJECT_SPAWN);
        pkt.WriteStruct(spawn);
        BroadcastToNearby(mapId, object.Transform.PosX, object.Transform.PosZ,
                          NEARBY_RANGE, pkt, 0, channelId);
    }

    void WorldManager::BroadcastWorldObjectDespawn(const WorldObject& object, uint8_t reason,
                                                   uint32_t mapId, uint32_t channelId)
    {
        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_WORLD_OBJECT_DESPAWN);
        Protocol::SMsgWorldObjectDespawn despawn;
        despawn.WorldObjectId = object.ObjectId;
        despawn.Reason = reason;
        pkt.WriteStruct(despawn);
        BroadcastToNearby(mapId, object.Transform.PosX, object.Transform.PosZ,
                          NEARBY_RANGE, pkt, 0, channelId);
    }

    void WorldManager::BroadcastWorldObjectUpdate(const WorldObject& object, uint32_t mapId, uint32_t channelId)
    {
        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_WORLD_OBJECT_UPDATE);
        Protocol::SMsgWorldObjectUpdate update;
        update.WorldObjectId = object.ObjectId;
        update.State = static_cast<uint8_t>(object.State);
        update.CurrentHealth = object.CurrentHealth;
        update.PosX = object.Transform.PosX;
        update.PosY = object.Transform.PosY;
        update.PosZ = object.Transform.PosZ;
        update.RotY = object.Transform.RotY;
        pkt.WriteStruct(update);
        BroadcastToNearby(mapId, object.Transform.PosX, object.Transform.PosZ,
                          NEARBY_RANGE, pkt, 0, channelId);
    }

    void WorldManager::SendSurvivalInventoryUpdate(uint32_t playerId,
                                                   uint32_t slotIndex,
                                                   uint32_t itemTemplateId,
                                                   uint32_t quantity)
    {
        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_INVENTORY_UPDATE);
        Protocol::SMsgInventoryUpdate update;
        update.SlotIndex = slotIndex;
        update.ItemId = itemTemplateId;
        update.Quantity = static_cast<uint16_t>((std::min<uint32_t>)(quantity, 65535u));
        pkt.WriteStruct(update);
        SendToPlayer(playerId, pkt);
    }

    void WorldManager::SendMonsterSpawnsToPlayer(const PlayerSession& session)
    {
        std::vector<ServerMonsterSpawn> snapshot;
        {
            std::shared_lock lock(m_MonsterSpawnsMutex);
            snapshot.reserve(m_MonsterSpawnsById.size());
            for (const auto& [spawnId, spawn] : m_MonsterSpawnsById)
            {
                auto runtimeIt = m_MonsterRuntimeBySpawnId.find(spawnId);
                if (runtimeIt != m_MonsterRuntimeBySpawnId.end() && !runtimeIt->second.Alive)
                    continue;

                if (spawn.MapName.empty() || spawn.MapName == session.GetState().MapName)
                {
                    auto liveSpawn = spawn;
                    liveSpawn.CurrentHP = (runtimeIt != m_MonsterRuntimeBySpawnId.end())
                        ? runtimeIt->second.CurrentHP
                        : spawn.MaxHP;
                    snapshot.push_back(std::move(liveSpawn));
                }
            }
        }

        for (const auto& spawn : snapshot)
            SendMonsterSpawnToConnection(session.GetConnectionId(), spawn);

        if (!snapshot.empty())
        {
            LOG_INFO("Monsters", "Sent " + std::to_string(snapshot.size()) +
                " DB monsters to player " + std::to_string(session.GetPlayerId()));
        }
    }

    void WorldManager::SendMonsterSpawnToConnection(uint32_t connectionId, const ServerMonsterSpawn& spawn)
    {
        if (!m_SendPacket)
            return;

        Network::PacketBuffer pkt(Protocol::Opcode::SMSG_MONSTER_SPAWN);
        pkt.WriteUInt32(spawn.EntityId);
        WriteUInt64Parts(pkt, spawn.SpawnId);
        WriteUInt64Parts(pkt, spawn.MonsterTypeId);
        pkt.WriteFloat(spawn.PosX);
        pkt.WriteFloat(spawn.PosY);
        pkt.WriteFloat(spawn.PosZ);
        pkt.WriteFloat(spawn.RotationY);
        pkt.WriteFloat(spawn.Scale);
        pkt.WriteFloat(spawn.ModelRotationX);
        pkt.WriteFloat(spawn.ModelRotationY);
        pkt.WriteFloat(spawn.ModelRotationZ);
        pkt.WriteUInt32(spawn.CurrentHP);
        pkt.WriteUInt32(spawn.MaxHP);
        pkt.WriteInt32(spawn.AttackDamage);
        pkt.WriteInt32(spawn.Defense);
        pkt.WriteInt32(spawn.ExpReward);
        pkt.WriteFloat(spawn.RespawnSeconds);
        pkt.WriteString(spawn.MonsterCode);
        pkt.WriteString(spawn.DisplayName);
        pkt.WriteString(spawn.ModelDir);
        pkt.WriteString(spawn.ModelFile);
        pkt.WriteString(spawn.TexturePath);
        pkt.WriteString(spawn.IdleAnim);
        pkt.WriteString(spawn.RunAnim);
        pkt.WriteString(spawn.Attack1Anim);
        pkt.WriteString(spawn.Attack2Anim);
        pkt.WriteString(spawn.DeathAnim);
        pkt.WriteString(spawn.MapName);

        m_SendPacket(connectionId, pkt);
    }

    void WorldManager::BroadcastMonsterSpawn(const ServerMonsterSpawn& spawn)
    {
        std::vector<uint32_t> connections;
        {
            std::shared_lock lock(m_PlayersMutex);
            for (const auto& [_, session] : m_Players)
            {
                if (session && (spawn.MapName.empty() || spawn.MapName == session->GetState().MapName))
                    connections.push_back(session->GetConnectionId());
            }
        }

        for (uint32_t connectionId : connections)
            SendMonsterSpawnToConnection(connectionId, spawn);
    }

    void WorldManager::BroadcastMonsterDespawn(uint32_t entityId, const std::string& mapName)
    {
        if (!m_SendPacket)
            return;

        std::vector<uint32_t> connections;
        {
            std::shared_lock lock(m_PlayersMutex);
            for (const auto& [_, session] : m_Players)
            {
                if (session && (mapName.empty() || mapName == session->GetState().MapName))
                    connections.push_back(session->GetConnectionId());
            }
        }

        for (uint32_t connectionId : connections)
        {
            Network::PacketBuffer pkt(Protocol::Opcode::SMSG_MONSTER_DESPAWN);
            Protocol::SMsgMonsterDespawn despawn;
            despawn.EntityId = entityId;
            pkt.WriteStruct(despawn);
            m_SendPacket(connectionId, pkt);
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
            if (m_RuntimeConfig.UseChannelIsolation && session->GetChannelId() != channelId)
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


    void WorldManager::BroadcastRawToNearby(uint32_t mapId, float x, float z, float radius,
                                             const std::vector<uint8_t>& packet,
                                             uint32_t channelId)
    {
        std::shared_lock lock(m_PlayersMutex);
        const float r2 = radius * radius;

        for (auto& [pid, session] : m_Players)
        {
            if (!session || session->GetMapId() != mapId)
                continue;

            if (m_RuntimeConfig.UseChannelIsolation && session->GetChannelId() != channelId)
                continue;

            const float dx = session->GetPosition().X - x;
            const float dz = session->GetPosition().Z - z;
            if (dx * dx + dz * dz <= r2 && m_SendRawPacket)
                m_SendRawPacket(session->GetConnectionId(), packet);
        }
    }
    void WorldManager::SendToPlayer(uint32_t playerId, Network::PacketBuffer& packet)
    {
        auto* player = GetPlayer(playerId);
        if (player && m_SendPacket)
            m_SendPacket(player->GetConnectionId(), packet);
    }

    bool WorldManager::LoadCoopPlayerState(PlayerSession& session,
                                           SurvivalRuntimeState& outSurvival)
    {
        if (!IsFileBackedCoopPlayer(m_RuntimeConfig, session.GetPlayerId()))
            return false;

        CoopPlayerStateRecord record;
        if (!TryLoadCoopPlayerStateRecord(m_RuntimeConfig, session.GetPlayerId(), record))
            return false;

        auto& state = session.GetState();
        state.PosX = record.PosX;
        state.PosY = record.PosY;
        state.PosZ = record.PosZ;
        if (state.Combat.TotalHP > 0)
            state.CurrentHP = (std::clamp)(record.CurrentHP, 1, state.Combat.TotalHP);
        if (state.Combat.TotalMP > 0)
            state.CurrentMP = (std::clamp)(record.CurrentMP, 0, state.Combat.TotalMP);
        session.SyncStatsFromState();

        outSurvival.Hunger = (std::clamp)(record.Hunger, 0, 100);
        outSurvival.Thirst = (std::clamp)(record.Thirst, 0, 100);
        outSurvival.Stamina = (std::clamp)(record.Stamina, 0, 100);
        outSurvival.Temperature = record.Temperature;
        outSurvival.HungerAccumulator = 0.0f;
        outSurvival.ThirstAccumulator = 0.0f;

        LOG_INFO("World", "Loaded file-backed co-op player state for " +
            std::to_string(session.GetPlayerId()));
        return true;
    }

    void WorldManager::SaveCoopPlayerState(uint32_t playerId)
    {
        if (!IsFileBackedCoopPlayer(m_RuntimeConfig, playerId))
            return;

        auto* player = GetPlayer(playerId);
        if (!player)
            return;

        SurvivalRuntimeState survival;
        {
            std::lock_guard survivalLock(m_SurvivalMutex);
            auto it = m_SurvivalStates.find(playerId);
            if (it != m_SurvivalStates.end())
                survival = it->second;
        }

        SaveCoopPlayerStateRecord(
            m_RuntimeConfig,
            BuildCoopPlayerStateRecord(
                *player,
                survival.Hunger,
                survival.Thirst,
                survival.Stamina,
                survival.Temperature));
    }

    void WorldManager::SavePlayerPosition(uint32_t playerId)
    {
        if (IsFileBackedCoopPlayer(m_RuntimeConfig, playerId))
        {
            SaveCoopPlayerState(playerId);
            return;
        }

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
        if (IsFileBackedCoopPlayer(m_RuntimeConfig, playerId))
        {
            SaveCoopPlayerState(playerId);
            return;
        }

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
        int32_t skillPts = state.Stats.SkillPoints;
        int32_t baseHp = GetClassBaseStats(state.Class).BaseHP;
        int32_t baseMp = GetClassBaseStats(state.Class).BaseMP;

        m_DBQueue->Enqueue([pid, str, dex, intStat, hpPts, mpPts, spPts, skillPts, baseHp, baseMp](Database::DatabasePool& pool)
        {
            pool.Execute(
                "INSERT INTO char_stats (character_id, str, dex, int_stat, hp_points, mp_points, stat_points, skill_points, base_hp, base_mp) "
                "VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10) "
                "ON CONFLICT (character_id) DO UPDATE SET "
                "str=$2, dex=$3, int_stat=$4, hp_points=$5, mp_points=$6, stat_points=$7, skill_points=$8, base_hp=$9, base_mp=$10",
                { std::to_string(pid), std::to_string(str), std::to_string(dex),
                  std::to_string(intStat), std::to_string(hpPts), std::to_string(mpPts),
                  std::to_string(spPts), std::to_string(skillPts), std::to_string(baseHp), std::to_string(baseMp) });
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

    bool WorldManager::LoadSkillCatalogForClass(ClassType classType, std::vector<ActiveSkill>& outSkills)
    {
        const int32_t classId = static_cast<int32_t>(classType);
        {
            std::shared_lock lock(m_SkillCatalogMutex);
            auto it = m_SkillCatalogByClass.find(classId);
            if (it != m_SkillCatalogByClass.end())
            {
                outSkills = it->second;
                return true;
            }
        }

        if (!m_DBPool)
            return false;

        auto skillResult = m_DBPool->Execute(
            "SELECT s.id, COALESCE(s.code, ''), s.name, COALESCE(s.class_type, 0), "
            "COALESCE(s.skill_tree_type, 0), s.base_damage, s.damage_percent, s.cooldown, COALESCE(s.required_level, 1), "
            "COALESCE(s.cast_range, 1.5), COALESCE(s.skill_points_required, 0), COALESCE(s.animation_path, ''), COALESCE(s.icon_path, ''), "
            "COALESCE(s.effect_type, 0), COALESCE(s.effect_chance, 0.0), COALESCE(s.effect_base_damage, 0), "
            "COALESCE(s.effect_damage_percent, 0.0), COALESCE(s.effect_duration, 0.0), COALESCE(s.effect_tick_interval, 1.0) "
            "FROM skills s "
            "WHERE COALESCE(s.enabled, TRUE)=TRUE AND COALESCE(s.class_type, 0)=$1 "
            "ORDER BY COALESCE(s.skill_tree_type, 0), COALESCE(s.skill_points_required, 0), COALESCE(s.required_level, 1), s.id",
            { std::to_string(classId) });

        if (!skillResult.Success)
        {
            LOG_WARN("Skills", "Could not load skill catalog for class " +
                std::to_string(classId) + ": " + skillResult.Error);
            return false;
        }

        std::vector<ActiveSkill> catalog;
        catalog.reserve(skillResult.Rows.size());
        for (auto& row : skillResult.Rows)
        {
            ActiveSkill sk;
            sk.SkillId       = std::stoll(row[0]);
            sk.Code          = row[1];
            sk.Name          = row[2];
            sk.ClassType     = std::stoi(row[3]);
            sk.SkillTreeType = std::stoi(row[4]);
            sk.BaseDamage    = std::stoi(row[5]);
            sk.DamagePercent = std::stof(row[6]);
            sk.Cooldown      = std::stof(row[7]);
            sk.RequiredLevel = std::stoi(row[8]);
            sk.CastRange     = std::stof(row[9]);
            sk.SkillPointsRequired = std::stoi(row[10]);
            sk.AnimationPath = row[11];
            sk.IconPath      = row[12];
            int effectType = std::stoi(row[13]);
            if (effectType < 0 || effectType > 3) effectType = 0;
            sk.EffectType = static_cast<StatusEffectType>(effectType);
            sk.EffectChance = std::stof(row[14]);
            sk.EffectBaseDamage = std::stoi(row[15]);
            sk.EffectDamagePercent = std::stof(row[16]);
            sk.EffectDuration = std::stof(row[17]);
            sk.EffectTickInterval = std::stof(row[18]);
            sk.AllocatedPoints = 0;
            sk.HotbarPage = -1;
            sk.HotbarSlot = -1;
            sk.RemainingCD = 0.0f;
            catalog.push_back(std::move(sk));
        }

        {
            std::unique_lock lock(m_SkillCatalogMutex);
            auto [it, inserted] = m_SkillCatalogByClass.emplace(classId, catalog);
            if (!inserted)
                it->second = catalog;
            outSkills = it->second;
        }

        LOG_INFO("Skills", "Loaded skill catalog class=" + std::to_string(classId) +
            " count=" + std::to_string(outSkills.size()));
        return true;
    }

    void WorldManager::LoadPlayerStateFromDB(PlayerSession& session)
    {
        if (!m_DBPool) return;

        uint32_t pid = session.GetPlayerId();
        auto& state = session.GetState();

        // Load character base info
        auto charResult = m_DBPool->Execute(
            "SELECT level, experience, hp, max_hp, mp, max_mp, attack, defense, "
            "pos_x, pos_y, pos_z, map_name, COALESCE(class_type,0), account_id "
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
            if (row.size() > 13)
                session.SetAccountId(static_cast<uint32_t>(std::stoul(row[13])));
        }

        // Load stat allocation
        auto statResult = m_DBPool->Execute(
            "SELECT stat_points, COALESCE(skill_points, 0), hp_points, mp_points, str, dex, int_stat, base_hp, base_mp "
            "FROM char_stats WHERE character_id=$1",
            { std::to_string(pid) });

        if (statResult.Success && statResult.RowCount > 0)
        {
            auto& row = statResult.Rows[0];
            state.Stats.StatPoints = std::stoi(row[0]);
            state.Stats.SkillPoints = std::stoi(row[1]);
            state.Stats.HPPoints   = std::stoi(row[2]);
            state.Stats.MPPoints   = std::stoi(row[3]);
            state.Stats.STR        = std::stoi(row[4]);
            state.Stats.DEX        = std::stoi(row[5]);
            state.Stats.INT        = std::stoi(row[6]);
        }

        // Load equipped items
        state.Equipment.clear();
        auto itemResult = m_DBPool->Execute(
            "SELECT ci.item_id, i.weapon_damage, i.defense, "
            "COALESCE(i.equip_slot, ci.slot_type), i.name, COALESCE(i.visual_model_path, '') "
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
                item.Name         = row.size() > 4 ? row[4] : "";
                item.VisualModelPath = row.size() > 5 ? row[5] : "";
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
        LoadSkillCatalogForClass(state.Class, state.Skills);

        auto allocatedSkillResult = m_DBPool->Execute(
            "SELECT skill_id, COALESCE(allocated_points, 0) "
            "FROM character_skills "
            "WHERE character_id=$1",
            { std::to_string(pid) });

        if (allocatedSkillResult.Success)
        {
            for (auto& row : allocatedSkillResult.Rows)
            {
                const int64_t skillId = std::stoll(row[0]);
                auto skillIt = std::find_if(state.Skills.begin(), state.Skills.end(),
                    [skillId](const ActiveSkill& skill) { return skill.SkillId == skillId; });
                if (skillIt != state.Skills.end())
                    skillIt->AllocatedPoints = std::stoi(row[1]);
            }
        }

        auto treePointResult = m_DBPool->Execute(
            "SELECT COALESCE(skill_tree_type, 0), COALESCE(allocated_points, 0) "
            "FROM character_skill_tree_points "
            "WHERE character_id=$1",
            { std::to_string(pid) });

        if (treePointResult.Success)
        {
            for (auto& row : treePointResult.Rows)
            {
                const int32_t skillTreeType = std::stoi(row[0]);
                const int32_t allocatedPoints = std::stoi(row[1]);
                if (skillTreeType >= 0 && skillTreeType < SkillTreeCount && allocatedPoints > 0)
                    SetSkillTreeAllocatedPoints(state, skillTreeType, allocatedPoints);
            }
        }

        for (int32_t tree = 0; tree < SkillTreeCount; ++tree)
        {
            const int32_t treePoints = GetSkillTreeAllocatedPoints(state, tree);
            if (treePoints > 0)
                SetSkillTreeAllocatedPoints(state, tree, treePoints);
        }

        auto slotResult = m_DBPool->Execute(
            "SELECT skill_id, COALESCE(page_index, -1), COALESCE(slot_index, -1) "
            "FROM character_skill_slots "
            "WHERE character_id=$1",
            { std::to_string(pid) });

        if (slotResult.Success)
        {
            for (auto& row : slotResult.Rows)
            {
                const int64_t skillId = std::stoll(row[0]);
                const int32_t page = std::stoi(row[1]);
                const int32_t slot = std::stoi(row[2]);
                if (page < 0 || slot < 0)
                    continue;

                auto skillIt = std::find_if(state.Skills.begin(), state.Skills.end(),
                    [skillId](const ActiveSkill& skill) { return skill.SkillId == skillId; });
                if (skillIt != state.Skills.end())
                {
                    skillIt->HotbarPage = (std::clamp)(page, 0, 7);
                    skillIt->HotbarSlot = (std::clamp)(slot, 0, 9);
                }
            }
        }

        EnsureSkillPointsForLevel(session);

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

    void WorldManager::EnsureSkillPointsForLevel(PlayerSession& session)
    {
        auto& state = session.GetState();
        const int32_t earnedSkillPoints = (std::max)(0, static_cast<int32_t>(state.Level) - 1) * 2;
        int32_t allocatedSkillPoints = 0;
        for (int32_t tree = 0; tree < SkillTreeCount; ++tree)
            allocatedSkillPoints += (std::max)(0, GetSkillTreeAllocatedPoints(state, tree));

        const int32_t accountedSkillPoints = state.Stats.SkillPoints + allocatedSkillPoints;
        if (accountedSkillPoints >= earnedSkillPoints)
            return;

        const int32_t grant = earnedSkillPoints - accountedSkillPoints;
        state.Stats.SkillPoints += grant;
        state.NeedsSave = true;

        if (m_DBPool)
        {
            auto result = m_DBPool->Execute(
                "INSERT INTO char_stats (character_id, skill_points) VALUES ($1, $2) "
                "ON CONFLICT (character_id) DO UPDATE SET skill_points = EXCLUDED.skill_points",
                { std::to_string(session.GetPlayerId()), std::to_string(state.Stats.SkillPoints) });
            if (!result.Success)
            {
                LOG_WARN("Skills", "Could not sync earned skill points for player " +
                    std::to_string(session.GetPlayerId()) + ": " + result.Error);
            }
        }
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
        pkt.WriteInt32(state.Stats.SkillPoints);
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
            pkt.WriteString(eq.Name);
            pkt.WriteString(eq.VisualModelPath);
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
            pkt.WriteString(sk.Code);
            pkt.WriteString(sk.Name);
            pkt.WriteInt32(sk.ClassType);
            pkt.WriteInt32(sk.SkillTreeType);
            pkt.WriteInt32(sk.BaseDamage);
            pkt.WriteFloat(sk.DamagePercent);
            pkt.WriteFloat(sk.Cooldown);
            pkt.WriteFloat(sk.CastRange);
            pkt.WriteInt32(sk.RequiredLevel);
            pkt.WriteInt32(sk.SkillPointsRequired);
            pkt.WriteInt32(sk.AllocatedPoints);
            pkt.WriteString(sk.AnimationPath);
            pkt.WriteString(sk.IconPath);
            pkt.WriteInt32(static_cast<int32_t>(sk.EffectType));
            pkt.WriteFloat(sk.EffectChance);
            pkt.WriteInt32(sk.EffectBaseDamage);
            pkt.WriteFloat(sk.EffectDamagePercent);
            pkt.WriteFloat(sk.EffectDuration);
            pkt.WriteFloat(sk.EffectTickInterval);
            pkt.WriteInt32(sk.HotbarPage);
            pkt.WriteInt32(sk.HotbarSlot);
        }

        pkt.Finalize();

        if (m_SendPacket)
            m_SendPacket(session.GetConnectionId(), pkt);

        LOG_INFO("World", "Sent SMSG_INITIAL_DATA to player " +
            std::to_string(session.GetPlayerId()) + " (" +
            std::to_string(pkt.Size()) + " bytes)");
    }
}
