#include "Homec/Engine/NetworkClient.h"

#include <WinSock2.h>
#include <WS2tcpip.h>
#include <cstring>
#include <chrono>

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
        if (!m_Connected.exchange(false))
            return;

        SOCKET sock = static_cast<SOCKET>(m_Socket);
        if (sock != INVALID_SOCKET)
        {
            shutdown(sock, SD_BOTH);
            closesocket(sock);
            m_Socket = static_cast<uintptr_t>(INVALID_SOCKET);
        }

        if (m_RecvThread.joinable())
            m_RecvThread.join();

        if (m_OnDisconnect) m_OnDisconnect();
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

    void NetworkClient::SendAllocateStat(uint8_t statType, uint8_t points)
    {
        struct AllocPayload { uint8_t StatType; uint8_t Points; };
        AllocPayload payload;
        payload.StatType = statType;
        payload.Points = points;
        Send(0x0050, &payload, sizeof(payload)); // CMSG_ALLOCATE_STAT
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
