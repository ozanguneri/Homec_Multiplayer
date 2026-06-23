#pragma once
#include "Homec/GameServer/Platform/NetworkPlatform.h"
#include "Homec/GameServer/Network/Connection.h"
#include "Homec/GameServer/Network/PacketHandler.h"
#include "Homec/GameServer/Protocol/Packets.h"

#include <cstdint>
#include <thread>
#include <vector>
#include <unordered_map>
#include <mutex>
#include <atomic>
#include <functional>
#include <memory>

namespace Homec::GameServer::Network
{
    using OnConnectCallback    = std::function<void(Connection::Ptr)>;
    using OnDisconnectCallback = std::function<void(Connection::Ptr)>;
    using OnChatPacketCallback = std::function<void(Connection::Ptr, const std::vector<uint8_t>&)>;

    struct NetworkConfig
    {
        std::string BindAddress = "0.0.0.0";
        uint16_t    Port = 7777;
        uint32_t    MaxConnections = 5000;
        uint32_t    WorkerThreads = 0; // 0 = auto (CPU count * 2)
    };

    // Cross-platform TCP server.
    // Windows: IOCP with worker threads.
    // Linux:   edge-triggered epoll event loop.
    class NetworkServer
    {
    public:
        NetworkServer();
        ~NetworkServer();

        NetworkServer(const NetworkServer&) = delete;
        NetworkServer& operator=(const NetworkServer&) = delete;

        bool Start(const NetworkConfig& config);
        void Stop();
        bool IsRunning() const { return m_Running.load(); }

        void SetPacketHandler(PacketHandler* handler) { m_PacketHandler = handler; }
        void SetOnConnect(OnConnectCallback cb)       { m_OnConnect = std::move(cb); }
        void SetOnDisconnect(OnDisconnectCallback cb) { m_OnDisconnect = std::move(cb); }
        void SetOnChatPacket(OnChatPacketCallback cb) { m_OnChatPacket = std::move(cb); }

        void BroadcastAll(PacketBuffer& packet);
        void BroadcastExcept(PacketBuffer& packet, uint32_t excludeConnId);
        // Sends SMSG_DISCONNECT_NOTIFY to every connected client then disconnects them.
        void SendDisconnectNotifyAll(uint8_t reason, const std::string& message);

        Connection::Ptr GetConnection(uint32_t connId);
        size_t GetConnectionCount() const;

        // Called by Connection internally
        void OnPacketReceived(Connection::Ptr conn, PacketBuffer& packet);
        void OnChatPacketReceived(Connection::Ptr conn, const std::vector<uint8_t>& packet);
        void RemoveConnection(uint32_t connId);

#ifndef _WIN32
        // Toggle EPOLLOUT interest for a connection's socket.
        void UpdateEpollWrite(Platform::SocketHandle sock, uint32_t connId, bool enable);
#endif

    private:
        void AcceptLoop();
#ifdef _WIN32
        void WorkerThread();
#else
        void EventLoop();
#endif

        Platform::SocketHandle m_ListenSocket = Platform::InvalidSocket;

#ifdef _WIN32
        HANDLE m_IOCP = nullptr;
        std::vector<std::thread> m_WorkerThreads;
#else
        int m_EpollFd  = -1;
        int m_EventFd  = -1;   // eventfd used to wake epoll on shutdown
        std::thread m_EventLoopThread;
#endif

        std::atomic<bool> m_Running{false};
        std::thread m_AcceptThread;

        std::atomic<uint32_t> m_NextConnId{1};
        mutable std::mutex m_ConnectionsMutex;
        std::unordered_map<uint32_t, Connection::Ptr> m_Connections;

        NetworkConfig m_Config;
        PacketHandler* m_PacketHandler = nullptr;
        OnConnectCallback m_OnConnect;
        OnDisconnectCallback m_OnDisconnect;
        OnChatPacketCallback m_OnChatPacket;
    };
}
