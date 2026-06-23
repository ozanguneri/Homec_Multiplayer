#include "Homec/GameServer/GameServer.h"
#include "Chat/ChatProtocol.h"
#include "Homec/GameServer/Protocol/Packets.h"

#include <chrono>
#include <iostream>
#include <thread>

namespace Homec::GameServer
{
    GameServer::GameServer() = default;
    GameServer::~GameServer() { Stop(); }

    bool GameServer::Initialize(const ServerConfig& config)
    {
        m_Config = config;

        // 1. Logger
        if (!Log::Logger::Instance().Initialize(config.LogFilePath, config.LogLevel))
            return false;

        LOG_INFO("Server", "=== Homec Game Server Starting ===");

        // 2. Database (retry loop — DB container may start after us in Docker)
        {
            const int maxRetries = 10;
            bool dbOk = false;
            for (int attempt = 1; attempt <= maxRetries; ++attempt)
            {
                m_DBPool = std::make_unique<Database::DatabasePool>();
                if (m_DBPool->Initialize(config.Database))
                {
                    dbOk = true;
                    break;
                }
                LOG_WARN("Server", "DB not ready, retrying... (" +
                    std::to_string(attempt) + "/" + std::to_string(maxRetries) + ")");
                std::cout << "[DB] Not ready, retrying in 2s... ("
                          << attempt << "/" << maxRetries << ")\n";
                std::this_thread::sleep_for(std::chrono::seconds(2));
            }
            if (!dbOk)
            {
                LOG_ERROR("Server", "Database initialization failed after " +
                    std::to_string(maxRetries) + " retries");
                return false;
            }
        }

        // 3. Async DB Queue
        m_DBQueue = std::make_unique<Database::AsyncDBQueue>();
        if (!m_DBQueue->Start(m_DBPool.get(), 2))
        {
            LOG_ERROR("Server", "AsyncDBQueue start failed");
            return false;
        }

        // 3b. Auto-detect channel ID from DB if not specified via --channel-id
        if (m_Config.ChannelId == 0)
        {
            auto result = m_DBPool->Execute(
                "SELECT id, name FROM channels WHERE port = $1 LIMIT 1",
                { std::to_string(m_Config.Network.Port) });

            if (result.Success && result.RowCount > 0)
            {
                m_Config.ChannelId = static_cast<uint32_t>(std::stoi(result.Rows[0][0]));
                std::string chName = result.Rows[0][1];
                LOG_INFO("Server", "Auto-detected channel: id=" +
                    std::to_string(m_Config.ChannelId) + " name=" + chName);
                std::cout << "[CONFIG] Auto-detected channel from DB: id="
                          << m_Config.ChannelId << " name=" << chName << std::endl;
            }
            else
            {
                LOG_WARN("Server", "No channel found in DB for port " +
                    std::to_string(m_Config.Network.Port) +
                    " — channelId remains 0. Use --channel-id to set manually.");
                std::cout << "[CONFIG] WARNING: No channel in DB for port "
                          << m_Config.Network.Port
                          << ". Use --channel-id <id> to set manually." << std::endl;
            }
        }
        else
        {
            std::cout << "[CONFIG] Channel ID set via command line: "
                      << m_Config.ChannelId << std::endl;
        }

        // 3c. If --advertise-ip was given, update this channel's ip_address in DB
        if (!m_Config.AdvertiseIp.empty() && m_Config.ChannelId != 0)
        {
            auto result = m_DBPool->Execute(
                "UPDATE channels SET ip_address = $1 WHERE id = $2",
                { m_Config.AdvertiseIp, std::to_string(m_Config.ChannelId) });

            if (result.Success)
            {
                LOG_INFO("Server", "Channel " + std::to_string(m_Config.ChannelId) +
                    " ip_address updated to " + m_Config.AdvertiseIp);
                std::cout << "[CONFIG] Channel ip_address set to: "
                          << m_Config.AdvertiseIp << std::endl;
            }
            else
            {
                LOG_WARN("Server", "Failed to update channel ip_address: " + result.Error);
                std::cout << "[CONFIG] WARNING: Could not update channel ip_address: "
                          << result.Error << std::endl;
            }
        }

        // 4. Redis Cache
        m_Redis = std::make_unique<Cache::RedisCache>();
        if (!m_Redis->Connect(config.Redis))
            LOG_WARN("Server", "Redis connection failed — continuing without cache");

        // 5. JWT Validator
        m_JWT = std::make_unique<Auth::JWTValidator>();
        m_JWT->SetSecretKey(config.JWTSecretKey);

        // 6. World Manager
        m_World = std::make_unique<Game::WorldManager>();
        m_World->SetDBPool(m_DBPool.get());
        m_World->SetDBQueue(m_DBQueue.get());
        m_World->SetRedis(m_Redis.get());

        // 7. Packet Handler
        m_PacketHandler = std::make_unique<Network::PacketHandler>();
        RegisterPacketHandlers();

        // 8. Network Server
        m_Network = std::make_unique<Network::NetworkServer>();
        m_Network->SetPacketHandler(m_PacketHandler.get());
        m_Network->SetOnConnect([this](auto conn) { OnClientConnect(conn); });
        m_Network->SetOnDisconnect([this](auto conn) { OnClientDisconnect(conn); });
        m_Network->SetOnChatPacket([this](auto conn, const std::vector<uint8_t>& pkt) { HandleBinaryChat(conn, pkt); });

        // Wire up world send function
        m_World->SetSendFunc([this](uint32_t connId, Network::PacketBuffer& pkt)
        {
            auto conn = m_Network->GetConnection(connId);
            if (conn)
                conn->Send(pkt);
        });
        m_World->SetSendRawFunc([this](uint32_t connId, const std::vector<uint8_t>& pkt)
        {
            auto conn = m_Network->GetConnection(connId);
            if (conn)
                conn->SendRaw(pkt);
        });

        if (!m_Network->Start(config.Network))
        {
            LOG_ERROR("Server", "Network server start failed");
            return false;
        }

        LOG_INFO("Server", "=== Homec Game Server Ready ===");
        LOG_INFO("Server", "Tick rate: " + std::to_string((int)config.TickRate) + " Hz");
        std::cout << "[SERVER] Ready! Port=" << m_Config.Network.Port
                  << " ChannelId=" << m_Config.ChannelId
                  << " TickRate=" << (int)m_Config.TickRate << "Hz" << std::endl;
        return true;
    }

    void GameServer::Run()
    {
        m_Running = true;

        const float tickInterval = 1.0f / m_Config.TickRate;
        auto lastTick = std::chrono::steady_clock::now();

        LOG_INFO("Server", "Entering main game loop");

        while (m_Running)
        {
            auto now = std::chrono::steady_clock::now();
            float deltaTime = std::chrono::duration<float>(now - lastTick).count();

            if (deltaTime >= tickInterval)
            {
                lastTick = now;
                m_World->Update(deltaTime);
            }
            else
            {
                // Sleep for remaining time (avoid busy-wait)
                auto sleepTime = std::chrono::duration<float>(tickInterval - deltaTime);
                std::this_thread::sleep_for(
                    std::chrono::duration_cast<std::chrono::milliseconds>(sleepTime));
            }
        }

        LOG_INFO("Server", "Main game loop ended");
    }

    void GameServer::Stop()
    {
        if (!m_Running.exchange(false))
            return;

        LOG_INFO("Server", "=== Homec Game Server Shutting Down ===");

        if (m_Network) m_Network->Stop();
        if (m_World) m_World->FlushFarmStates();
        if (m_DBQueue) m_DBQueue->Stop();
        if (m_Redis) m_Redis->Disconnect();
        if (m_DBPool) m_DBPool->Shutdown();

        Log::Logger::Instance().Shutdown();
    }

    void GameServer::RegisterPacketHandlers()
    {
        using namespace Protocol;

        m_PacketHandler->Register(Opcode::CMSG_AUTH_TOKEN,
            [this](auto conn, auto& pkt) { HandleAuthToken(conn, pkt); });

        m_PacketHandler->Register(Opcode::CMSG_PING,
            [this](auto conn, auto& pkt) { HandlePing(conn, pkt); });

        m_PacketHandler->Register(Opcode::CMSG_MOVE,
            [this](auto conn, auto& pkt) { HandleMove(conn, pkt); });

        m_PacketHandler->Register(Opcode::CMSG_ATTACK,
            [this](auto conn, auto& pkt) { HandleAttack(conn, pkt); });

        m_PacketHandler->Register(Opcode::CMSG_CHAT_MESSAGE,
            [this](auto conn, auto& pkt) { HandleChat(conn, pkt); });

        m_PacketHandler->Register(Opcode::CMSG_ALLOCATE_SKILL_POINT,
            [this](auto conn, auto& pkt) { HandleAllocateSkillPoint(conn, pkt); });

        m_PacketHandler->Register(Opcode::CMSG_ASSIGN_SKILL_SLOT,
            [this](auto conn, auto& pkt) { HandleAssignSkillSlot(conn, pkt); });

        m_PacketHandler->Register(Opcode::CMSG_OPEN_LOOT_BOX,
            [this](auto conn, auto& pkt) { HandleOpenLootBox(conn, pkt); });

        m_PacketHandler->Register(Opcode::CMSG_CLAIM_LOOT_SLOT,
            [this](auto conn, auto& pkt) { HandleClaimLootBoxSlot(conn, pkt); });

        m_PacketHandler->Register(Opcode::CMSG_CLAIM_LOOT_ALL,
            [this](auto conn, auto& pkt) { HandleClaimAllLootBox(conn, pkt); });
    }

    void GameServer::OnClientConnect(Network::Connection::Ptr conn)
    {
        LOG_INFO("Server", ">>> Client connected: " + conn->GetRemoteAddress() +
            " (connId=" + std::to_string(conn->GetConnectionId()) + ")");
        std::cout << "[+] Client connected: " << conn->GetRemoteAddress()
                  << " connId=" << conn->GetConnectionId() << std::endl;
    }

    void GameServer::OnClientDisconnect(Network::Connection::Ptr conn)
    {
        uint32_t playerId = conn->GetPlayerId();
        if (playerId > 0)
            m_World->RemovePlayer(playerId);

        size_t online = m_World->GetOnlineCount();
        LOG_INFO("Server", "<<< Client disconnected: connId=" +
            std::to_string(conn->GetConnectionId()) +
            " playerId=" + std::to_string(playerId) +
            " online=" + std::to_string(online));
        std::cout << "[-] Client disconnected: connId=" << conn->GetConnectionId()
                  << " playerId=" << playerId
                  << " | Online: " << online << std::endl;
    }

    // --- Packet Handlers ---

    void GameServer::HandleAuthToken(Network::Connection::Ptr conn,
                                       Network::PacketBuffer& packet)
    {
        std::string token = packet.ReadString();

        LOG_INFO("Server", "Auth token received from connId=" +
            std::to_string(conn->GetConnectionId()) +
            " tokenLen=" + std::to_string(token.size()));
        std::cout << "[AUTH] Token received from connId=" << conn->GetConnectionId()
                  << " len=" << token.size() << std::endl;

        auto claims = m_JWT->Validate(token);

        Network::PacketBuffer response(Protocol::Opcode::SMSG_AUTH_RESULT);

        if (!claims.Valid || claims.PlayerId == 0)
        {
            Protocol::SMsgAuthResult result;
            result.Success = 0;
            result.PlayerId = 0;
            response.WriteStruct(result);
            response.WriteString(claims.Valid ? "No character found" : "Authentication failed");
            conn->Send(response);

            LOG_WARN("Server", "Auth FAILED for connId=" +
                std::to_string(conn->GetConnectionId()) +
                " valid=" + std::to_string(claims.Valid) +
                " playerId=" + std::to_string(claims.PlayerId));
            std::cout << "[AUTH] FAILED connId=" << conn->GetConnectionId()
                      << " playerId=" << claims.PlayerId << std::endl;

            conn->Disconnect();
            return;
        }

        // If player is already online, force-logout the old session
        // and let the new connection take over.
        if (m_World->GetPlayer(claims.PlayerId) != nullptr)
        {
            uint32_t oldConnId = m_World->GetPlayer(claims.PlayerId)->GetConnectionId();
            auto oldConn = m_Network->GetConnection(oldConnId);
            if (oldConn)
            {
                Network::PacketBuffer forceLogout(Protocol::Opcode::SMSG_FORCE_LOGOUT);
                Protocol::SMsgForceLogout fl;
                fl.Reason = static_cast<uint8_t>(Protocol::DisconnectReason::LoginElsewhere);
                forceLogout.WriteStruct(fl);
                forceLogout.WriteString("Hesabiniz baska bir konumdan giris yapti.");
                oldConn->SendThenDisconnect(forceLogout);

                LOG_WARN("Server", "Force logout for playerId=" +
                    std::to_string(claims.PlayerId) +
                    " oldConnId=" + std::to_string(oldConnId) +
                    " newConnId=" + std::to_string(conn->GetConnectionId()));
            }
            // Remove player from world now so new session can enter cleanly
            m_World->RemovePlayer(claims.PlayerId);
        }

        // Authenticate connection
        conn->SetPlayerId(claims.PlayerId);
        conn->SetAuthenticated(true);

        Protocol::SMsgAuthResult result;
        result.Success = 1;
        result.PlayerId = claims.PlayerId;
        response.WriteStruct(result);
        conn->Send(response);

        // Add player to world
        m_World->AddPlayer(claims.PlayerId, conn->GetConnectionId(),
                           claims.Username, m_Config.ChannelId);

        size_t online = m_World->GetOnlineCount();
        LOG_INFO("Server", "Player authenticated: " + claims.Username +
            " (id=" + std::to_string(claims.PlayerId) +
            ") | Online: " + std::to_string(online));
        std::cout << "[AUTH] OK: " << claims.Username
                  << " playerId=" << claims.PlayerId
                  << " | Online: " << online << std::endl;
    }

    void GameServer::HandlePing(Network::Connection::Ptr conn,
                                  Network::PacketBuffer& packet)
    {
        auto ping = packet.ReadStruct<Protocol::CMsgPing>();

        Network::PacketBuffer pong(Protocol::Opcode::SMSG_PONG);
        Protocol::SMsgPong response;
        response.ClientTime = ping.ClientTime;
        response.ServerTime = static_cast<uint32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
        pong.WriteStruct(response);
        conn->Send(pong);
    }

    void GameServer::HandleMove(Network::Connection::Ptr conn,
                                  Network::PacketBuffer& packet)
    {
        auto move = packet.ReadStruct<Protocol::CMsgMove>();
        uint32_t playerId = conn->GetPlayerId();
        if (playerId == 0) return;

        m_World->HandleMove(playerId, move.PosX, move.PosY, move.PosZ,
                            move.DirX, move.DirZ, move.Speed, move.Timestamp);
    }

    void GameServer::HandleAttack(Network::Connection::Ptr conn,
                                    Network::PacketBuffer& packet)
    {
        auto atk = packet.ReadStruct<Protocol::CMsgAttack>();
        uint32_t playerId = conn->GetPlayerId();
        if (playerId == 0) return;

        m_World->HandleAttack(playerId, atk.TargetEntityId, atk.SkillId);
    }

    void GameServer::HandleChat(Network::Connection::Ptr conn,
                                  Network::PacketBuffer& packet)
    {
        uint8_t channel = packet.ReadUInt8();
        std::string message = packet.ReadString();
        uint32_t playerId = conn->GetPlayerId();
        if (playerId == 0) return;

        m_World->HandleChat(playerId, channel, message);
    }

    void GameServer::HandleAllocateSkillPoint(Network::Connection::Ptr conn,
                                              Network::PacketBuffer& packet)
    {
        uint32_t playerId = conn->GetPlayerId();
        if (playerId == 0) return;

        auto req = packet.ReadStruct<Protocol::CMsgAllocateSkillPoint>();
        m_World->HandleAllocateSkillPoint(playerId, req.SkillId);
    }

    void GameServer::HandleAssignSkillSlot(Network::Connection::Ptr conn,
                                           Network::PacketBuffer& packet)
    {
        uint32_t playerId = conn->GetPlayerId();
        if (playerId == 0) return;

        const uint32_t skillId = packet.ReadUInt32();
        const uint8_t pageIndex = packet.ReadUInt8();
        const uint8_t slotIndex = packet.ReadUInt8();
        m_World->HandleAssignSkillSlot(playerId, skillId, pageIndex, slotIndex);
    }

    void GameServer::HandleOpenLootBox(Network::Connection::Ptr conn,
                                       Network::PacketBuffer& packet)
    {
        uint32_t playerId = conn->GetPlayerId();
        if (playerId == 0) return;

        auto req = packet.ReadStruct<Protocol::CMsgOpenLootBox>();
        m_World->HandleOpenLootBox(playerId, req.LootBoxEntityId);
    }

    void GameServer::HandleClaimLootBoxSlot(Network::Connection::Ptr conn,
                                            Network::PacketBuffer& packet)
    {
        uint32_t playerId = conn->GetPlayerId();
        if (playerId == 0) return;

        auto req = packet.ReadStruct<Protocol::CMsgClaimLootBoxSlot>();
        m_World->HandleClaimLootBoxSlot(playerId, req.LootBoxEntityId, req.SlotIndex);
    }

    void GameServer::HandleClaimAllLootBox(Network::Connection::Ptr conn,
                                           Network::PacketBuffer& packet)
    {
        uint32_t playerId = conn->GetPlayerId();
        if (playerId == 0) return;

        auto req = packet.ReadStruct<Protocol::CMsgClaimAllLootBox>();
        m_World->HandleClaimAllLootBox(playerId, req.LootBoxEntityId);
    }

    void GameServer::HandleBinaryChat(Network::Connection::Ptr conn, const std::vector<uint8_t>& packet)
    {
        if (!conn || conn->GetPlayerId() == 0)
            return;

        Homec::Chat::ChatMessage message;
        std::string error;
        if (!Homec::Chat::TryDeserializeChatMessage(packet, false, message, &error))
        {
            LOG_WARN("Chat", error);
            return;
        }

        if (!m_ChatRateLimiter.CanSend(conn->GetPlayerId(), message.Channel))
        {
            LOG_WARN("Chat", "rate limit exceeded");
            return;
        }

        m_World->HandleBinaryChat(
            conn->GetPlayerId(),
            static_cast<uint8_t>(message.Channel),
            message.TargetId,
            message.Message);
    }
}
