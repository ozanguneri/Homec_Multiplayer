#include "Homec/Engine/NetworkClient.h"

#include <WinSock2.h>
#include <WS2tcpip.h>
#include <algorithm>
#include <cstring>
#include <chrono>
#include <thread>

#pragma comment(lib, "Ws2_32.lib")

namespace Homec::Engine
{
    NetworkClient::NetworkClient()
    {
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) == 0)
            m_WsaInitialized = true;

        m_RecvAccum.reserve(8192);
    }

    NetworkClient::~NetworkClient()
    {
        Disconnect();
        if (m_WsaInitialized)
            WSACleanup();
    }

    bool NetworkClient::Connect(const std::string& host, uint16_t port)
    {
        if (m_Connected) Disconnect();

        SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET)
        {
            if (m_OnConnect) m_OnConnect(false);
            return false;
        }

        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);

        if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1)
        {
            // Try hostname resolution
            addrinfo hints = {}, *result = nullptr;
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_STREAM;
            if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &result) != 0 || !result)
            {
                closesocket(sock);
                if (m_OnConnect) m_OnConnect(false);
                return false;
            }
            addr = *reinterpret_cast<sockaddr_in*>(result->ai_addr);
            freeaddrinfo(result);
        }

        if (connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR)
        {
            closesocket(sock);
            if (m_OnConnect) m_OnConnect(false);
            return false;
        }

        // Disable Nagle for low latency
        int noDelay = 1;
        setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&noDelay), sizeof(noDelay));

        m_Socket = static_cast<uintptr_t>(sock);
        m_Connected = true;
        m_RecvAccum.clear();

        m_RecvThread = std::thread(&NetworkClient::RecvThread, this);

        if (m_OnConnect) m_OnConnect(true);
        return true;
    }

    void NetworkClient::Disconnect()
    {
        const bool wasConnected = m_Connected.exchange(false);

        SOCKET sock = static_cast<SOCKET>(m_Socket);
        if (sock != INVALID_SOCKET)
        {
            shutdown(sock, SD_BOTH);
            closesocket(sock);
            m_Socket = static_cast<uintptr_t>(INVALID_SOCKET);
        }

        if (m_RecvThread.joinable())
        {
            if (m_RecvThread.get_id() == std::this_thread::get_id())
                m_RecvThread.detach();
            else
                m_RecvThread.join();
        }

        if (wasConnected && m_OnDisconnect) m_OnDisconnect();
    }

    void NetworkClient::Send(uint16_t opcode, const void* payload, uint16_t payloadSize)
    {
        if (!m_Connected) return;

        uint16_t totalLen = PACKET_HEADER_SIZE + payloadSize;
        std::vector<uint8_t> buffer(totalLen);

        std::memcpy(buffer.data(), &totalLen, sizeof(uint16_t));
        std::memcpy(buffer.data() + 2, &opcode, sizeof(uint16_t));
        if (payload && payloadSize > 0)
            std::memcpy(buffer.data() + PACKET_HEADER_SIZE, payload, payloadSize);

        SOCKET sock = static_cast<SOCKET>(m_Socket);
        int sent = 0;
        while (sent < static_cast<int>(totalLen))
        {
            int result = send(sock, reinterpret_cast<const char*>(buffer.data() + sent),
                              static_cast<int>(totalLen - sent), 0);
            if (result == SOCKET_ERROR)
            {
                Disconnect();
                return;
            }
            sent += result;
        }
    }

    void NetworkClient::SendAuthToken(const std::string& jwtToken)
    {
        // Build payload: [uint16 strLen][char[] str]
        uint16_t strLen = static_cast<uint16_t>(jwtToken.size());
        std::vector<uint8_t> payload(sizeof(uint16_t) + strLen);
        std::memcpy(payload.data(), &strLen, sizeof(uint16_t));
        std::memcpy(payload.data() + sizeof(uint16_t), jwtToken.data(), strLen);

        Send(0x0001, payload.data(), static_cast<uint16_t>(payload.size())); // CMSG_AUTH_TOKEN
    }

    void NetworkClient::SendMove(float x, float y, float z, float dirX, float dirZ, float speed)
    {
        struct MovePayload
        {
            float PosX, PosY, PosZ;
            float DirX, DirZ;
            float Speed;
            uint32_t Timestamp;
        };

        auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();

        MovePayload move;
        move.PosX = x; move.PosY = y; move.PosZ = z;
        move.DirX = dirX; move.DirZ = dirZ;
        move.Speed = speed;
        move.Timestamp = static_cast<uint32_t>(now);

        Send(0x0010, &move, sizeof(move)); // CMSG_MOVE
    }

    void NetworkClient::SendPing()
    {
        auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        uint32_t clientTime = static_cast<uint32_t>(now);

        Send(0x0002, &clientTime, sizeof(clientTime)); // CMSG_PING
    }

    void NetworkClient::SendAttack(uint32_t targetEntityId, uint32_t skillId)
    {
        struct AttackPayload { uint32_t TargetEntityId; uint32_t SkillId; };
        AttackPayload payload;
        payload.TargetEntityId = targetEntityId;
        payload.SkillId = skillId;
        Send(0x0020, &payload, sizeof(payload)); // CMSG_ATTACK
    }

    void NetworkClient::SendChatMessage(uint8_t channel, const std::string& message)
    {
        if (message.empty())
            return;

        const size_t cappedSize = (std::min)(message.size(), static_cast<size_t>(240));
        const uint16_t strLen = static_cast<uint16_t>(cappedSize);
        const uint16_t payloadLen = static_cast<uint16_t>(sizeof(uint8_t) + sizeof(uint32_t) + sizeof(uint16_t) + strLen);
        const uint16_t magic = 0x4843;
        const uint8_t version = 1;
        const uint8_t packetType = 0x10;
        const uint32_t targetId = 0;

        std::vector<uint8_t> packet;
        packet.reserve(6 + payloadLen);
        packet.push_back(static_cast<uint8_t>(magic & 0xFF));
        packet.push_back(static_cast<uint8_t>((magic >> 8) & 0xFF));
        packet.push_back(version);
        packet.push_back(packetType);
        packet.push_back(static_cast<uint8_t>(payloadLen & 0xFF));
        packet.push_back(static_cast<uint8_t>((payloadLen >> 8) & 0xFF));
        packet.push_back(channel);
        packet.push_back(static_cast<uint8_t>(targetId & 0xFF));
        packet.push_back(static_cast<uint8_t>((targetId >> 8) & 0xFF));
        packet.push_back(static_cast<uint8_t>((targetId >> 16) & 0xFF));
        packet.push_back(static_cast<uint8_t>((targetId >> 24) & 0xFF));
        packet.push_back(static_cast<uint8_t>(strLen & 0xFF));
        packet.push_back(static_cast<uint8_t>((strLen >> 8) & 0xFF));
        packet.insert(packet.end(), message.begin(), message.begin() + cappedSize);

        if (!m_Connected) return;
        SOCKET sock = static_cast<SOCKET>(m_Socket);
        int sent = 0;
        const int totalLen = static_cast<int>(packet.size());
        while (sent < totalLen)
        {
            int result = send(sock, reinterpret_cast<const char*>(packet.data() + sent), totalLen - sent, 0);
            if (result == SOCKET_ERROR)
            {
                Disconnect();
                return;
            }
            sent += result;
        }
    }

    void NetworkClient::SendPrivateMessage(uint32_t targetPlayerId, const std::string& message)
    {
        if (targetPlayerId == 0 || message.empty())
            return;

        const size_t cappedSize = (std::min)(message.size(), static_cast<size_t>(200));
        const uint16_t strLen = static_cast<uint16_t>(cappedSize);
        const uint16_t payloadLen = static_cast<uint16_t>(sizeof(uint8_t) + sizeof(uint32_t) + sizeof(uint16_t) + strLen);
        const uint16_t magic = 0x4843;
        const uint8_t version = 1;
        const uint8_t packetType = 0x10;
        const uint8_t channel = 3; // Existing private-message channel in the binary chat protocol.

        std::vector<uint8_t> packet;
        packet.reserve(6 + payloadLen);
        packet.push_back(static_cast<uint8_t>(magic & 0xFF));
        packet.push_back(static_cast<uint8_t>((magic >> 8) & 0xFF));
        packet.push_back(version);
        packet.push_back(packetType);
        packet.push_back(static_cast<uint8_t>(payloadLen & 0xFF));
        packet.push_back(static_cast<uint8_t>((payloadLen >> 8) & 0xFF));
        packet.push_back(channel);
        packet.push_back(static_cast<uint8_t>(targetPlayerId & 0xFF));
        packet.push_back(static_cast<uint8_t>((targetPlayerId >> 8) & 0xFF));
        packet.push_back(static_cast<uint8_t>((targetPlayerId >> 16) & 0xFF));
        packet.push_back(static_cast<uint8_t>((targetPlayerId >> 24) & 0xFF));
        packet.push_back(static_cast<uint8_t>(strLen & 0xFF));
        packet.push_back(static_cast<uint8_t>((strLen >> 8) & 0xFF));
        packet.insert(packet.end(), message.begin(), message.begin() + cappedSize);

        if (!m_Connected) return;
        SOCKET sock = static_cast<SOCKET>(m_Socket);
        int sent = 0;
        const int totalLen = static_cast<int>(packet.size());
        while (sent < totalLen)
        {
            int result = send(sock, reinterpret_cast<const char*>(packet.data() + sent), totalLen - sent, 0);
            if (result == SOCKET_ERROR)
            {
                Disconnect();
                return;
            }
            sent += result;
        }
    }

    void NetworkClient::SendAllocateStat(uint8_t statType, uint8_t points)
    {
        struct AllocPayload { uint8_t StatType; uint8_t Points; };
        AllocPayload payload;
        payload.StatType = statType;
        payload.Points = points;
        Send(0x0050, &payload, sizeof(payload)); // CMSG_ALLOCATE_STAT
    }

    void NetworkClient::SendAllocateSkillPoint(uint32_t skillId)
    {
        Send(0x0051, &skillId, sizeof(skillId)); // CMSG_ALLOCATE_SKILL_POINT
    }

    void NetworkClient::SendAssignSkillSlot(uint32_t skillId, uint8_t pageIndex, uint8_t slotIndex)
    {
        uint8_t payload[6];
        std::memcpy(payload, &skillId, sizeof(uint32_t));
        payload[4] = pageIndex;
        payload[5] = slotIndex;
        Send(0x0052, payload, sizeof(payload)); // CMSG_ASSIGN_SKILL_SLOT
    }

    void NetworkClient::SendOpenLootBox(uint32_t lootBoxEntityId)
    {
        struct Payload { uint32_t LootBoxEntityId; };
        Payload payload{ lootBoxEntityId };
        Send(0x0060, &payload, sizeof(payload)); // CMSG_OPEN_LOOT_BOX
    }

    void NetworkClient::SendClaimLootBoxSlot(uint32_t lootBoxEntityId, uint8_t slotIndex)
    {
        uint8_t payload[5];
        std::memcpy(payload, &lootBoxEntityId, sizeof(uint32_t));
        payload[4] = slotIndex;
        Send(0x0061, payload, sizeof(payload)); // CMSG_CLAIM_LOOT_SLOT
    }

    void NetworkClient::SendClaimAllLootBox(uint32_t lootBoxEntityId)
    {
        struct Payload { uint32_t LootBoxEntityId; };
        Payload payload{ lootBoxEntityId };
        Send(0x0062, &payload, sizeof(payload)); // CMSG_CLAIM_LOOT_ALL
    }

    void NetworkClient::SendInteract(uint32_t targetObjectId, uint8_t interactionType)
    {
        uint8_t payload[5];
        std::memcpy(payload, &targetObjectId, sizeof(uint32_t));
        payload[4] = interactionType;
        Send(0x0070, payload, sizeof(payload)); // CMSG_INTERACT
    }

    void NetworkClient::SendHarvest(uint32_t targetObjectId, uint32_t toolItemId)
    {
        struct Payload { uint32_t TargetObjectId; uint32_t ToolItemId; };
        Payload payload;
        payload.TargetObjectId = targetObjectId;
        payload.ToolItemId = toolItemId;
        Send(0x0071, &payload, sizeof(payload)); // CMSG_HARVEST
    }

    void NetworkClient::SendCraft(uint32_t recipeId, uint16_t quantity)
    {
        uint8_t payload[6];
        std::memcpy(payload, &recipeId, sizeof(uint32_t));
        std::memcpy(payload + sizeof(uint32_t), &quantity, sizeof(uint16_t));
        Send(0x0072, payload, sizeof(payload)); // CMSG_CRAFT
    }

    void NetworkClient::SendBuildPlace(uint32_t buildableTemplateId, float x, float y, float z, float rotY)
    {
        struct Payload
        {
            uint32_t BuildableTemplateId;
            float PosX;
            float PosY;
            float PosZ;
            float RotY;
        };

        Payload payload;
        payload.BuildableTemplateId = buildableTemplateId;
        payload.PosX = x;
        payload.PosY = y;
        payload.PosZ = z;
        payload.RotY = rotY;
        Send(0x0073, &payload, sizeof(payload)); // CMSG_BUILD_PLACE
    }

    void NetworkClient::SendBuildRemove(uint32_t worldObjectId)
    {
        struct Payload { uint32_t WorldObjectId; };
        Payload payload{ worldObjectId };
        Send(0x0074, &payload, sizeof(payload)); // CMSG_BUILD_REMOVE
    }

    void NetworkClient::SendContainerDeposit(uint32_t worldObjectId,
                                             uint32_t itemTemplateId,
                                             uint16_t quantity)
    {
        uint8_t payload[10];
        std::memcpy(payload, &worldObjectId, sizeof(uint32_t));
        std::memcpy(payload + sizeof(uint32_t), &itemTemplateId, sizeof(uint32_t));
        std::memcpy(payload + sizeof(uint32_t) * 2, &quantity, sizeof(uint16_t));
        Send(0x0075, payload, sizeof(payload)); // CMSG_CONTAINER_DEPOSIT
    }

    void NetworkClient::SendContainerWithdraw(uint32_t worldObjectId,
                                              uint32_t itemTemplateId,
                                              uint16_t quantity)
    {
        uint8_t payload[10];
        std::memcpy(payload, &worldObjectId, sizeof(uint32_t));
        std::memcpy(payload + sizeof(uint32_t), &itemTemplateId, sizeof(uint32_t));
        std::memcpy(payload + sizeof(uint32_t) * 2, &quantity, sizeof(uint16_t));
        Send(0x0076, payload, sizeof(payload)); // CMSG_CONTAINER_WITHDRAW
    }

    void NetworkClient::PollPackets()
    {
        std::queue<ServerPacket> packets;
        {
            std::lock_guard lock(m_PacketQueueMutex);
            packets.swap(m_PacketQueue);
        }

        while (!packets.empty())
        {
            if (m_OnPacket) m_OnPacket(packets.front());
            packets.pop();
        }
    }

    void NetworkClient::RecvThread()
    {
        SOCKET sock = static_cast<SOCKET>(m_Socket);
        uint8_t buffer[4096];

        while (m_Connected)
        {
            int received = recv(sock, reinterpret_cast<char*>(buffer), sizeof(buffer), 0);
            if (received <= 0)
            {
                m_Connected = false;
                break;
            }

            m_RecvAccum.insert(m_RecvAccum.end(), buffer, buffer + received);

            // Parse complete packets
            while (m_RecvAccum.size() >= PACKET_HEADER_SIZE)
            {
                uint16_t packetLen;
                std::memcpy(&packetLen, m_RecvAccum.data(), sizeof(uint16_t));

                if (packetLen == 0x4843)
                {
                    if (m_RecvAccum.size() < 6)
                        break;

                    const uint8_t version = m_RecvAccum[2];
                    const uint8_t packetType = m_RecvAccum[3];
                    uint16_t payloadLen = 0;
                    std::memcpy(&payloadLen, m_RecvAccum.data() + 4, sizeof(uint16_t));
                    if (version != 1 || packetType != 0x10 || payloadLen > 512)
                    {
                        m_Connected = false;
                        break;
                    }

                    const size_t totalLen = 6 + payloadLen;
                    if (m_RecvAccum.size() < totalLen)
                        break;

                    ServerPacket pkt;
                    pkt.Opcode = 0x0130; // SMSG_CHAT_MESSAGE
                    pkt.Payload.assign(m_RecvAccum.begin() + 6, m_RecvAccum.begin() + totalLen);
                    m_RecvAccum.erase(m_RecvAccum.begin(), m_RecvAccum.begin() + totalLen);

                    {
                        std::lock_guard lock(m_PacketQueueMutex);
                        m_PacketQueue.push(std::move(pkt));
                    }
                    continue;
                }

                if (packetLen < PACKET_HEADER_SIZE || packetLen > 8192)
                {
                    m_Connected = false;
                    break;
                }

                if (m_RecvAccum.size() < packetLen)
                    break;

                ServerPacket pkt;
                std::memcpy(&pkt.Opcode, m_RecvAccum.data() + 2, sizeof(uint16_t));

                if (packetLen > PACKET_HEADER_SIZE)
                {
                    pkt.Payload.assign(
                        m_RecvAccum.begin() + PACKET_HEADER_SIZE,
                        m_RecvAccum.begin() + packetLen);
                }

                m_RecvAccum.erase(m_RecvAccum.begin(), m_RecvAccum.begin() + packetLen);

                {
                    std::lock_guard lock(m_PacketQueueMutex);
                    m_PacketQueue.push(std::move(pkt));
                }
            }
        }

        // Trigger disconnect callback from main thread via poll
        ServerPacket disconnectMarker;
        disconnectMarker.Opcode = 0xFFFF; // Internal disconnect marker
        {
            std::lock_guard lock(m_PacketQueueMutex);
            m_PacketQueue.push(std::move(disconnectMarker));
        }
    }
}
