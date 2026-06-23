#include "Homec/GameServer/Network/Connection.h"
#include "Homec/GameServer/Network/NetworkServer.h"
#include "Homec/GameServer/Protocol/Opcodes.h"
#include "Homec/GameServer/Log/Logger.h"

#include <chrono>

namespace Homec::GameServer::Network
{
    Connection::Connection(Platform::SocketHandle socket, uint32_t connectionId, NetworkServer* server)
        : m_Socket(socket)
        , m_ConnectionId(connectionId)
        , m_Server(server)
    {
        m_RecvAccum.reserve(Protocol::MAX_PACKET_SIZE * 2);
    }

    Connection::~Connection()
    {
        Disconnect();
    }

    void Connection::Start()
    {
        m_Connected = true;
#ifdef _WIN32
        PostReceive();
#endif
        // On Linux, the epoll event loop drives reads via OnReadable()
    }

    void Connection::Disconnect()
    {
        if (!m_Connected.exchange(false))
            return;

        Platform::ShutdownSocket(m_Socket);
        Platform::CloseSocket(m_Socket);

        m_Server->RemoveConnection(m_ConnectionId);
    }

    std::string Connection::GetRemoteAddress() const
    {
        sockaddr_in addr = {};
#ifdef _WIN32
        int addrLen = sizeof(addr);
#else
        socklen_t addrLen = sizeof(addr);
#endif
        if (getpeername(m_Socket, reinterpret_cast<sockaddr*>(&addr), &addrLen) == 0)
        {
            char buf[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &addr.sin_addr, buf, sizeof(buf));
            return std::string(buf) + ":" + std::to_string(ntohs(addr.sin_port));
        }
        return "unknown";
    }

    bool Connection::CheckRateLimit()
    {
        auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();

        if (static_cast<uint64_t>(now) > m_RateLimitResetTime)
        {
            m_PacketsThisSecond = 0;
            m_RateLimitResetTime = static_cast<uint64_t>(now) + 1;
        }

        m_PacketsThisSecond++;
        return m_PacketsThisSecond <= MAX_PACKETS_PER_SECOND;
    }

    void Connection::ResetRateLimit()
    {
        m_PacketsThisSecond = 0;
    }

    // ── Platform-independent packet processing ───────────────────────────────

    void Connection::ProcessRecvBuffer()
    {
        while (m_RecvAccum.size() >= Protocol::PACKET_HEADER_SIZE)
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
                    LOG_WARN("Connection", "Invalid chat packet from conn " +
                        std::to_string(m_ConnectionId));
                    Disconnect();
                    return;
                }

                const size_t totalLen = 6 + payloadLen;
                if (m_RecvAccum.size() < totalLen)
                    break;

                if (!m_Authenticated)
                {
                    LOG_WARN("Connection", "Unauthenticated chat packet from conn " +
                        std::to_string(m_ConnectionId));
                    Disconnect();
                    return;
                }

                std::vector<uint8_t> chatPacket(m_RecvAccum.begin(), m_RecvAccum.begin() + totalLen);
                m_RecvAccum.erase(m_RecvAccum.begin(), m_RecvAccum.begin() + totalLen);
                m_Server->OnChatPacketReceived(shared_from_this(), chatPacket);
                continue;
            }

            if (packetLen < Protocol::PACKET_HEADER_SIZE ||
                packetLen > Protocol::MAX_PACKET_SIZE)
            {
                LOG_WARN("Connection", "Invalid packet length " +
                    std::to_string(packetLen) + " from conn " +
                    std::to_string(m_ConnectionId));
                Disconnect();
                return;
            }

            if (m_RecvAccum.size() < packetLen)
                break;  // Wait for more data

            // Rate limit check
            if (!CheckRateLimit())
            {
                LOG_WARN("Connection", "Rate limit exceeded for conn " +
                    std::to_string(m_ConnectionId));
                Disconnect();
                return;
            }

            // Extract complete packet
            PacketBuffer packet(m_RecvAccum.data(), packetLen);
            m_RecvAccum.erase(m_RecvAccum.begin(),
                              m_RecvAccum.begin() + packetLen);

            // Authentication check: only allow CMSG_AUTH_TOKEN before auth
            if (!m_Authenticated &&
                packet.GetOpcode() != Protocol::Opcode::CMSG_AUTH_TOKEN)
            {
                LOG_WARN("Connection", "Unauthenticated packet from conn " +
                    std::to_string(m_ConnectionId));
                Disconnect();
                return;
            }

            m_Server->OnPacketReceived(shared_from_this(), packet);
        }
    }

    void Connection::Send(PacketBuffer& packet)
    {
        if (!m_Connected) return;

        packet.Finalize();

        std::vector<uint8_t> data(packet.Data(), packet.Data() + packet.Size());

        {
            std::lock_guard lock(m_SendMutex);
            m_SendQueue.push(std::move(data));
        }

        FlushSendQueue();
    }

    void Connection::SendRaw(const std::vector<uint8_t>& packet)
    {
        if (!m_Connected || packet.empty()) return;

        {
            std::lock_guard lock(m_SendMutex);
            m_SendQueue.push(packet);
        }

        FlushSendQueue();
    }

    void Connection::SendThenDisconnect(PacketBuffer& packet)
    {
        m_DisconnectAfterSend = true;
        Send(packet);
    }

    // ═════════════════════════════════════════════════════════════════════════
    // ██  Windows — IOCP async I/O                                          ██
    // ═════════════════════════════════════════════════════════════════════════
#ifdef _WIN32

    void Connection::PostReceive()
    {
        if (!m_Connected) return;

        ZeroMemory(&m_RecvContext.Overlapped, sizeof(OVERLAPPED));
        m_RecvContext.Operation = IOOperation::Read;
        m_RecvContext.WsaBuf.buf = reinterpret_cast<char*>(m_RecvBuf);
        m_RecvContext.WsaBuf.len = sizeof(m_RecvBuf);

        DWORD flags = 0;
        int result = WSARecv(m_Socket, &m_RecvContext.WsaBuf, 1,
                             nullptr, &flags, &m_RecvContext.Overlapped, nullptr);

        if (result == SOCKET_ERROR)
        {
            int err = WSAGetLastError();
            if (err != WSA_IO_PENDING)
            {
                LOG_WARN("Connection", "WSARecv failed for conn " +
                    std::to_string(m_ConnectionId) + ", error: " + std::to_string(err));
                Disconnect();
            }
        }
    }

    void Connection::OnReceiveComplete(DWORD bytesTransferred)
    {
        if (bytesTransferred == 0)
        {
            Disconnect();
            return;
        }

        m_RecvAccum.insert(m_RecvAccum.end(),
                           m_RecvBuf, m_RecvBuf + bytesTransferred);

        ProcessRecvBuffer();
        PostReceive();
    }

    void Connection::OnSendComplete(DWORD bytesTransferred)
    {
        m_Sending = false;

        bool hasMore;
        {
            std::lock_guard lock(m_SendMutex);
            hasMore = !m_SendQueue.empty();
        }

        if (hasMore)
        {
            FlushSendQueue();
        }
        else if (m_DisconnectAfterSend.load())
        {
            Disconnect();
        }
    }

    void Connection::FlushSendQueue()
    {
        if (m_Sending.exchange(true))
            return;  // Already sending

        std::lock_guard lock(m_SendMutex);
        if (m_SendQueue.empty())
        {
            m_Sending = false;
            return;
        }

        m_CurrentSendBuf = std::move(m_SendQueue.front());
        m_SendQueue.pop();

        ZeroMemory(&m_SendContext.Overlapped, sizeof(OVERLAPPED));
        m_SendContext.Operation = IOOperation::Write;
        m_SendContext.WsaBuf.buf = reinterpret_cast<char*>(m_CurrentSendBuf.data());
        m_SendContext.WsaBuf.len = static_cast<ULONG>(m_CurrentSendBuf.size());

        int result = WSASend(m_Socket, &m_SendContext.WsaBuf, 1,
                             nullptr, 0, &m_SendContext.Overlapped, nullptr);

        if (result == SOCKET_ERROR)
        {
            int err = WSAGetLastError();
            if (err != WSA_IO_PENDING)
            {
                LOG_WARN("Connection", "WSASend failed for conn " +
                    std::to_string(m_ConnectionId) + ", error: " + std::to_string(err));
                m_Sending = false;
                Disconnect();
            }
        }
    }

    // ═════════════════════════════════════════════════════════════════════════
    // ██  Linux — non-blocking I/O driven by epoll                          ██
    // ═════════════════════════════════════════════════════════════════════════
#else

    void Connection::OnReadable()
    {
        if (!m_Connected) return;

        // Edge-triggered: drain all available data in a loop
        while (true)
        {
            ssize_t n = recv(m_Socket, m_RecvBuf, sizeof(m_RecvBuf), 0);
            if (n > 0)
            {
                m_RecvAccum.insert(m_RecvAccum.end(),
                                   m_RecvBuf, m_RecvBuf + n);
            }
            else if (n == 0)
            {
                // Peer orderly shutdown
                Disconnect();
                return;
            }
            else
            {
                if (Platform::IsWouldBlock(errno))
                    break;  // All available data consumed
                LOG_WARN("Connection", "recv failed for conn " +
                    std::to_string(m_ConnectionId) + ", error: " + std::to_string(errno));
                Disconnect();
                return;
            }
        }

        ProcessRecvBuffer();
    }

    void Connection::OnWritable()
    {
        if (!m_Connected) return;

        while (true)
        {
            // Load next buffer from queue if current is exhausted
            if (m_CurrentSendBuf.empty() || m_SendOffset >= m_CurrentSendBuf.size())
            {
                std::lock_guard lock(m_SendMutex);
                if (m_SendQueue.empty())
                {
                    m_CurrentSendBuf.clear();
                    m_SendOffset = 0;
                    m_Sending = false;
                    // Nothing left — remove EPOLLOUT interest
                    m_Server->UpdateEpollWrite(m_Socket, m_ConnectionId, false);

                    if (m_DisconnectAfterSend.load())
                        Disconnect();
                    return;
                }
                m_CurrentSendBuf = std::move(m_SendQueue.front());
                m_SendQueue.pop();
                m_SendOffset = 0;
            }

            // Non-blocking send loop for current buffer
            while (m_SendOffset < m_CurrentSendBuf.size())
            {
                ssize_t n = send(m_Socket,
                                 m_CurrentSendBuf.data() + m_SendOffset,
                                 m_CurrentSendBuf.size() - m_SendOffset,
                                 MSG_NOSIGNAL);
                if (n > 0)
                {
                    m_SendOffset += static_cast<size_t>(n);
                }
                else // n == -1
                {
                    if (Platform::IsWouldBlock(errno))
                        return;  // Partial write — wait for next EPOLLOUT
                    LOG_WARN("Connection", "send failed for conn " +
                        std::to_string(m_ConnectionId) + ", error: " + std::to_string(errno));
                    Disconnect();
                    return;
                }
            }

            // Current buffer fully sent — loop to get next from queue
            m_CurrentSendBuf.clear();
            m_SendOffset = 0;
        }
    }

    void Connection::FlushSendQueue()
    {
        if (m_Sending.exchange(true))
            return;  // EPOLLOUT already registered

        // Enable EPOLLOUT — the event loop will call OnWritable()
        m_Server->UpdateEpollWrite(m_Socket, m_ConnectionId, true);
    }

#endif // !_WIN32
}
