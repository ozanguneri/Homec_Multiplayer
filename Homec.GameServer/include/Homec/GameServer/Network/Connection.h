#pragma once
#include "Homec/GameServer/Platform/NetworkPlatform.h"
#include "Homec/GameServer/Network/PacketBuffer.h"
#include "Homec/GameServer/Protocol/Opcodes.h"

#include <cstdint>
#include <vector>
#include <mutex>
#include <atomic>
#include <string>
#include <memory>
#include <queue>

namespace Homec::GameServer::Network
{
    class NetworkServer;

#ifdef _WIN32
    enum class IOOperation : uint8_t
    {
        Read,
        Write
    };

    struct IOContext
    {
        OVERLAPPED Overlapped = {};
        IOOperation Operation = IOOperation::Read;
        WSABUF WsaBuf = {};
    };
#endif

    class Connection : public std::enable_shared_from_this<Connection>
    {
    public:
        using Ptr = std::shared_ptr<Connection>;

        Connection(Platform::SocketHandle socket, uint32_t connectionId, NetworkServer* server);
        ~Connection();

        Connection(const Connection&) = delete;
        Connection& operator=(const Connection&) = delete;

        void Start();
        void Disconnect();
        void Send(PacketBuffer& packet);
        void SendRaw(const std::vector<uint8_t>& packet);
        // Sends the packet and disconnects as soon as the send queue drains.
        void SendThenDisconnect(PacketBuffer& packet);

        uint32_t GetConnectionId() const { return m_ConnectionId; }
        uint32_t GetPlayerId() const { return m_PlayerId; }
        void SetPlayerId(uint32_t id) { m_PlayerId = id; }
        bool IsAuthenticated() const { return m_Authenticated; }
        void SetAuthenticated(bool val) { m_Authenticated = val; }
        bool IsConnected() const { return m_Connected.load(); }

        std::string GetRemoteAddress() const;

        // Rate limiting
        bool CheckRateLimit();
        void ResetRateLimit();

    private:
#ifdef _WIN32
        void PostReceive();
        void OnReceiveComplete(DWORD bytesTransferred);
        void OnSendComplete(DWORD bytesTransferred);
#else
        // Called by NetworkServer's epoll event loop
        void OnReadable();
        void OnWritable();
#endif
        void FlushSendQueue();
        void ProcessRecvBuffer();

        friend class NetworkServer;

        Platform::SocketHandle m_Socket;
        uint32_t     m_ConnectionId;
        uint32_t     m_PlayerId = 0;
        bool         m_Authenticated = false;
        std::atomic<bool> m_Connected{false};
        std::atomic<bool> m_DisconnectAfterSend{false};

        NetworkServer* m_Server;

        // Recv
#ifdef _WIN32
        IOContext     m_RecvContext;
#endif
        uint8_t      m_RecvBuf[8192] = {};
        std::vector<uint8_t> m_RecvAccum;

        // Send
        std::mutex   m_SendMutex;
        std::queue<std::vector<uint8_t>> m_SendQueue;
#ifdef _WIN32
        IOContext     m_SendContext;
#endif
        std::atomic<bool> m_Sending{false};
        std::vector<uint8_t> m_CurrentSendBuf;
#ifndef _WIN32
        size_t       m_SendOffset = 0;
#endif

        // Rate limit
        uint32_t     m_PacketsThisSecond = 0;
        uint64_t     m_RateLimitResetTime = 0;
        static constexpr uint32_t MAX_PACKETS_PER_SECOND = 60;
    };
}
