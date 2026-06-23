#include "Homec/GameServer/Network/NetworkServer.h"
#include "Homec/GameServer/Protocol/Packets.h"
#include "Homec/GameServer/Log/Logger.h"

namespace Homec::GameServer::Network
{
    NetworkServer::NetworkServer() = default;

    NetworkServer::~NetworkServer()
    {
        Stop();
    }

    // ═════════════════════════════════════════════════════════════════════════
    // ██  Windows — IOCP                                                    ██
    // ═════════════════════════════════════════════════════════════════════════
#ifdef _WIN32

    bool NetworkServer::Start(const NetworkConfig& config)
    {
        m_Config = config;

        // Initialize Winsock
        if (!Platform::InitNetwork())
        {
            LOG_ERROR("Network", "WSAStartup failed");
            return false;
        }

        // Create IOCP
        m_IOCP = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0);
        if (!m_IOCP)
        {
            LOG_ERROR("Network", "CreateIoCompletionPort failed");
            Platform::ShutdownNetwork();
            return false;
        }

        // Create listen socket
        m_ListenSocket = Platform::CreateTcpSocket();
        if (m_ListenSocket == Platform::InvalidSocket)
        {
            LOG_ERROR("Network", "WSASocket failed");
            CloseHandle(m_IOCP);
            Platform::ShutdownNetwork();
            return false;
        }

        Platform::SetReuseAddr(m_ListenSocket);

        if (!Platform::BindSocket(m_ListenSocket, config.BindAddress, config.Port))
        {
            LOG_ERROR("Network", "bind failed on port " + std::to_string(config.Port));
            Platform::CloseSocket(m_ListenSocket);
            CloseHandle(m_IOCP);
            Platform::ShutdownNetwork();
            return false;
        }

        if (!Platform::ListenSocket(m_ListenSocket, SOMAXCONN))
        {
            LOG_ERROR("Network", "listen failed");
            Platform::CloseSocket(m_ListenSocket);
            CloseHandle(m_IOCP);
            Platform::ShutdownNetwork();
            return false;
        }

        m_Running = true;

        // Start worker threads
        uint32_t numWorkers = config.WorkerThreads;
        if (numWorkers == 0)
            numWorkers = Platform::GetCpuCount() * 2;

        for (uint32_t i = 0; i < numWorkers; i++)
            m_WorkerThreads.emplace_back(&NetworkServer::WorkerThread, this);

        // Start accept thread
        m_AcceptThread = std::thread(&NetworkServer::AcceptLoop, this);

        LOG_INFO("Network", "Server started on " + config.BindAddress +
            ":" + std::to_string(config.Port) +
            " with " + std::to_string(numWorkers) + " IOCP worker threads");

        return true;
    }

    void NetworkServer::Stop()
    {
        if (!m_Running.exchange(false))
            return;

        LOG_INFO("Network", "Server shutting down...");

        // Close listen socket to unblock accept
        Platform::CloseSocket(m_ListenSocket);

        // Post completion to wake up workers
        for (size_t i = 0; i < m_WorkerThreads.size(); i++)
            PostQueuedCompletionStatus(m_IOCP, 0, 0, nullptr);

        // Join threads
        if (m_AcceptThread.joinable())
            m_AcceptThread.join();

        for (auto& t : m_WorkerThreads)
        {
            if (t.joinable())
                t.join();
        }
        m_WorkerThreads.clear();

        // Disconnect all connections
        {
            std::lock_guard lock(m_ConnectionsMutex);
            for (auto& [id, conn] : m_Connections)
                conn->Disconnect();
            m_Connections.clear();
        }

        if (m_IOCP)
        {
            CloseHandle(m_IOCP);
            m_IOCP = nullptr;
        }

        Platform::ShutdownNetwork();
        LOG_INFO("Network", "Server stopped");
    }

    void NetworkServer::AcceptLoop()
    {
        while (m_Running)
        {
            sockaddr_in clientAddr = {};
            Platform::SocketHandle clientSocket = Platform::AcceptConnection(m_ListenSocket, clientAddr);

            if (clientSocket == Platform::InvalidSocket)
            {
                if (m_Running)
                    LOG_WARN("Network", "accept failed: " + std::to_string(Platform::GetLastNetworkError()));
                continue;
            }

            // Check max connections
            if (GetConnectionCount() >= m_Config.MaxConnections)
            {
                LOG_WARN("Network", "Max connections reached, rejecting client");
                Platform::CloseSocket(clientSocket);
                continue;
            }

            // Disable Nagle's algorithm for low latency
            Platform::SetTcpNoDelay(clientSocket);

            // Associate with IOCP
            uint32_t connId = m_NextConnId.fetch_add(1);
            auto conn = std::make_shared<Connection>(clientSocket, connId, this);

            CreateIoCompletionPort(reinterpret_cast<HANDLE>(clientSocket),
                                   m_IOCP, static_cast<ULONG_PTR>(connId), 0);

            {
                std::lock_guard lock(m_ConnectionsMutex);
                m_Connections[connId] = conn;
            }

            conn->Start();

            LOG_INFO("Network", "Client connected: connId=" + std::to_string(connId) +
                " from " + conn->GetRemoteAddress());

            if (m_OnConnect)
                m_OnConnect(conn);
        }
    }

    void NetworkServer::WorkerThread()
    {
        while (m_Running)
        {
            DWORD bytesTransferred = 0;
            ULONG_PTR completionKey = 0;
            OVERLAPPED* overlapped = nullptr;

            BOOL result = GetQueuedCompletionStatus(
                m_IOCP, &bytesTransferred, &completionKey, &overlapped, INFINITE);

            if (!overlapped)
            {
                if (!m_Running) break;
                continue;
            }

            auto* ioCtx = reinterpret_cast<IOContext*>(overlapped);
            uint32_t connId = static_cast<uint32_t>(completionKey);

            Connection::Ptr conn;
            {
                std::lock_guard lock(m_ConnectionsMutex);
                auto it = m_Connections.find(connId);
                if (it != m_Connections.end())
                    conn = it->second;
            }

            if (!conn) continue;

            if (!result || bytesTransferred == 0)
            {
                conn->Disconnect();
                continue;
            }

            switch (ioCtx->Operation)
            {
            case IOOperation::Read:
                conn->OnReceiveComplete(bytesTransferred);
                break;
            case IOOperation::Write:
                conn->OnSendComplete(bytesTransferred);
                break;
            }
        }
    }

    // ═════════════════════════════════════════════════════════════════════════
    // ██  Linux — edge-triggered epoll                                      ██
    // ═════════════════════════════════════════════════════════════════════════
#else

    bool NetworkServer::Start(const NetworkConfig& config)
    {
        m_Config = config;

        if (!Platform::InitNetwork())
        {
            LOG_ERROR("Network", "InitNetwork failed");
            return false;
        }

        // Create epoll instance
        m_EpollFd = epoll_create1(0);
        if (m_EpollFd == -1)
        {
            LOG_ERROR("Network", "epoll_create1 failed: " + std::to_string(errno));
            return false;
        }

        // Create eventfd for clean shutdown signaling
        m_EventFd = eventfd(0, EFD_NONBLOCK);
        if (m_EventFd == -1)
        {
            LOG_ERROR("Network", "eventfd failed: " + std::to_string(errno));
            close(m_EpollFd);
            m_EpollFd = -1;
            return false;
        }

        // Register eventfd with epoll (connId=0 reserved for wake-up)
        epoll_event evtEv = {};
        evtEv.events  = EPOLLIN;
        evtEv.data.u32 = 0;
        if (epoll_ctl(m_EpollFd, EPOLL_CTL_ADD, m_EventFd, &evtEv) == -1)
        {
            LOG_ERROR("Network", "epoll_ctl eventfd failed: " + std::to_string(errno));
            close(m_EventFd);
            close(m_EpollFd);
            m_EventFd = -1;
            m_EpollFd = -1;
            return false;
        }

        // Create listen socket
        m_ListenSocket = Platform::CreateTcpSocket();
        if (m_ListenSocket == Platform::InvalidSocket)
        {
            LOG_ERROR("Network", "CreateTcpSocket failed");
            close(m_EventFd);
            close(m_EpollFd);
            m_EventFd = -1;
            m_EpollFd = -1;
            return false;
        }

        Platform::SetReuseAddr(m_ListenSocket);

        if (!Platform::BindSocket(m_ListenSocket, config.BindAddress, config.Port))
        {
            LOG_ERROR("Network", "bind failed on port " + std::to_string(config.Port));
            Platform::CloseSocket(m_ListenSocket);
            close(m_EventFd);
            close(m_EpollFd);
            m_EventFd = -1;
            m_EpollFd = -1;
            return false;
        }

        if (!Platform::ListenSocket(m_ListenSocket, SOMAXCONN))
        {
            LOG_ERROR("Network", "listen failed");
            Platform::CloseSocket(m_ListenSocket);
            close(m_EventFd);
            close(m_EpollFd);
            m_EventFd = -1;
            m_EpollFd = -1;
            return false;
        }

        m_Running = true;

        // Start epoll event loop thread
        m_EventLoopThread = std::thread(&NetworkServer::EventLoop, this);

        // Start accept thread
        m_AcceptThread = std::thread(&NetworkServer::AcceptLoop, this);

        LOG_INFO("Network", "Server started on " + config.BindAddress +
            ":" + std::to_string(config.Port) +
            " with epoll (edge-triggered)");

        return true;
    }

    void NetworkServer::Stop()
    {
        if (!m_Running.exchange(false))
            return;

        LOG_INFO("Network", "Server shutting down...");

        // Wake up the epoll event loop via eventfd
        if (m_EventFd != -1)
        {
            uint64_t val = 1;
            (void)write(m_EventFd, &val, sizeof(val));
        }

        // Shutdown listen socket to unblock accept / poll
        Platform::ShutdownSocket(m_ListenSocket);
        Platform::CloseSocket(m_ListenSocket);

        // Join threads
        if (m_AcceptThread.joinable())
            m_AcceptThread.join();

        if (m_EventLoopThread.joinable())
            m_EventLoopThread.join();

        // Disconnect all connections
        {
            std::lock_guard lock(m_ConnectionsMutex);
            for (auto& [id, conn] : m_Connections)
                conn->Disconnect();
            m_Connections.clear();
        }

        if (m_EventFd != -1)
        {
            close(m_EventFd);
            m_EventFd = -1;
        }
        if (m_EpollFd != -1)
        {
            close(m_EpollFd);
            m_EpollFd = -1;
        }

        Platform::ShutdownNetwork();
        LOG_INFO("Network", "Server stopped");
    }

    void NetworkServer::AcceptLoop()
    {
        // Use poll() with a timeout so the loop exits cleanly on shutdown.
        // The listen socket stays blocking; poll gates whether we call accept.
        while (m_Running)
        {
            struct pollfd pfd = {};
            pfd.fd     = m_ListenSocket;
            pfd.events = POLLIN;

            int ret = poll(&pfd, 1, 200);  // 200 ms timeout
            if (ret <= 0) continue;         // timeout or error — re-check m_Running

            sockaddr_in clientAddr = {};
            Platform::SocketHandle clientSocket = Platform::AcceptConnection(m_ListenSocket, clientAddr);

            if (clientSocket == Platform::InvalidSocket)
            {
                if (m_Running)
                {
                    int err = Platform::GetLastNetworkError();
                    if (!Platform::IsWouldBlock(err))
                        LOG_WARN("Network", "accept failed: " + std::to_string(err));
                }
                continue;
            }

            // Check max connections
            if (GetConnectionCount() >= m_Config.MaxConnections)
            {
                LOG_WARN("Network", "Max connections reached, rejecting client");
                Platform::CloseSocket(clientSocket);
                continue;
            }

            // Configure the client socket
            Platform::SetTcpNoDelay(clientSocket);
            Platform::SetNonBlocking(clientSocket);

            uint32_t connId = m_NextConnId.fetch_add(1);
            auto conn = std::make_shared<Connection>(clientSocket, connId, this);

            // Register with epoll — edge-triggered, initially interested in reads only
            epoll_event ev = {};
            ev.events  = EPOLLIN | EPOLLET;
            ev.data.u32 = connId;
            if (epoll_ctl(m_EpollFd, EPOLL_CTL_ADD, clientSocket, &ev) == -1)
            {
                LOG_ERROR("Network", "epoll_ctl ADD failed for conn " +
                    std::to_string(connId) + ": " + std::to_string(errno));
                Platform::CloseSocket(clientSocket);
                continue;
            }

            {
                std::lock_guard lock(m_ConnectionsMutex);
                m_Connections[connId] = conn;
            }

            conn->Start();

            LOG_INFO("Network", "Client connected: connId=" + std::to_string(connId) +
                " from " + conn->GetRemoteAddress());

            if (m_OnConnect)
                m_OnConnect(conn);
        }
    }

    void NetworkServer::EventLoop()
    {
        static constexpr int MAX_EVENTS = 256;
        epoll_event events[MAX_EVENTS];

        while (m_Running)
        {
            int n = epoll_wait(m_EpollFd, events, MAX_EVENTS, 100);

            for (int i = 0; i < n; i++)
            {
                uint32_t connId = events[i].data.u32;

                // connId 0 is the eventfd (shutdown wake-up)
                if (connId == 0)
                {
                    uint64_t val;
                    (void)read(m_EventFd, &val, sizeof(val));
                    continue;
                }

                Connection::Ptr conn;
                {
                    std::lock_guard lock(m_ConnectionsMutex);
                    auto it = m_Connections.find(connId);
                    if (it != m_Connections.end())
                        conn = it->second;
                }

                if (!conn) continue;

                // Error / hang-up
                if (events[i].events & (EPOLLERR | EPOLLHUP))
                {
                    conn->Disconnect();
                    continue;
                }

                // Readable
                if (events[i].events & EPOLLIN)
                    conn->OnReadable();

                // Writable (send queue drain)
                if (conn->IsConnected() && (events[i].events & EPOLLOUT))
                    conn->OnWritable();
            }
        }
    }

    void NetworkServer::UpdateEpollWrite(Platform::SocketHandle sock, uint32_t connId, bool enable)
    {
        epoll_event ev = {};
        ev.data.u32 = connId;
        ev.events   = EPOLLIN | EPOLLET;
        if (enable)
            ev.events |= EPOLLOUT;
        epoll_ctl(m_EpollFd, EPOLL_CTL_MOD, sock, &ev);
    }

#endif // !_WIN32

    // ═════════════════════════════════════════════════════════════════════════
    // ██  Platform-independent methods                                      ██
    // ═════════════════════════════════════════════════════════════════════════

    void NetworkServer::OnPacketReceived(Connection::Ptr conn, PacketBuffer& packet)
    {
        if (m_PacketHandler)
            m_PacketHandler->Dispatch(conn, packet);
    }

    void NetworkServer::OnChatPacketReceived(Connection::Ptr conn, const std::vector<uint8_t>& packet)
    {
        if (m_OnChatPacket)
            m_OnChatPacket(conn, packet);
    }

    void NetworkServer::RemoveConnection(uint32_t connId)
    {
        Connection::Ptr conn;
        {
            std::lock_guard lock(m_ConnectionsMutex);
            auto it = m_Connections.find(connId);
            if (it != m_Connections.end())
            {
                conn = it->second;
                m_Connections.erase(it);
            }
        }

        if (conn && m_OnDisconnect)
            m_OnDisconnect(conn);
    }

    void NetworkServer::BroadcastAll(PacketBuffer& packet)
    {
        std::lock_guard lock(m_ConnectionsMutex);
        for (auto& [id, conn] : m_Connections)
        {
            if (conn->IsAuthenticated() && conn->IsConnected())
                conn->Send(packet);
        }
    }

    void NetworkServer::BroadcastExcept(PacketBuffer& packet, uint32_t excludeConnId)
    {
        std::lock_guard lock(m_ConnectionsMutex);
        for (auto& [id, conn] : m_Connections)
        {
            if (id != excludeConnId && conn->IsAuthenticated() && conn->IsConnected())
                conn->Send(packet);
        }
    }

    void NetworkServer::SendDisconnectNotifyAll(uint8_t reason, const std::string& message)
    {
        std::lock_guard lock(m_ConnectionsMutex);
        for (auto& [id, conn] : m_Connections)
        {
            if (!conn->IsConnected()) continue;
            PacketBuffer notify(Protocol::Opcode::SMSG_DISCONNECT_NOTIFY);
            Protocol::SMsgDisconnectNotify dn;
            dn.Reason = reason;
            notify.WriteStruct(dn);
            notify.WriteString(message);
            conn->SendThenDisconnect(notify);
        }
    }

    Connection::Ptr NetworkServer::GetConnection(uint32_t connId)
    {
        std::lock_guard lock(m_ConnectionsMutex);
        auto it = m_Connections.find(connId);
        return (it != m_Connections.end()) ? it->second : nullptr;
    }

    size_t NetworkServer::GetConnectionCount() const
    {
        std::lock_guard lock(m_ConnectionsMutex);
        return m_Connections.size();
    }
}
