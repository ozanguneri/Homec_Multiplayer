#ifndef _WIN32

#include "Homec/GameServer/Platform/NetworkPlatform.h"

#include <thread>

namespace Homec::GameServer::Platform
{
    bool InitNetwork()
    {
        // Ignore SIGPIPE — broken-pipe writes must return EPIPE, not kill the process
        signal(SIGPIPE, SIG_IGN);
        return true;
    }

    void ShutdownNetwork()
    {
        // No global cleanup required on Linux
    }

    SocketHandle CreateTcpSocket()
    {
        return socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    }

    bool SetNonBlocking(SocketHandle sock)
    {
        int flags = fcntl(sock, F_GETFL, 0);
        if (flags == -1) return false;
        return fcntl(sock, F_SETFL, flags | O_NONBLOCK) == 0;
    }

    bool SetReuseAddr(SocketHandle sock)
    {
        int optVal = 1;
        return setsockopt(sock, SOL_SOCKET, SO_REUSEADDR,
                          &optVal, sizeof(optVal)) == 0;
    }

    bool SetTcpNoDelay(SocketHandle sock)
    {
        int optVal = 1;
        return setsockopt(sock, IPPROTO_TCP, TCP_NODELAY,
                          &optVal, sizeof(optVal)) == 0;
    }

    bool BindSocket(SocketHandle sock, const std::string& address, uint16_t port)
    {
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        inet_pton(AF_INET, address.c_str(), &addr.sin_addr);
        return bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0;
    }

    bool ListenSocket(SocketHandle sock, int backlog)
    {
        return listen(sock, backlog) == 0;
    }

    SocketHandle AcceptConnection(SocketHandle listenSock, sockaddr_in& clientAddr)
    {
        socklen_t addrLen = sizeof(clientAddr);
        return accept(listenSock, reinterpret_cast<sockaddr*>(&clientAddr), &addrLen);
    }

    void ShutdownSocket(SocketHandle sock)
    {
        if (sock != InvalidSocket)
            shutdown(sock, SHUT_RDWR);
    }

    void CloseSocket(SocketHandle& sock)
    {
        if (sock != InvalidSocket)
        {
            close(sock);
            sock = InvalidSocket;
        }
    }

    int GetLastNetworkError()
    {
        return errno;
    }

    bool IsWouldBlock(int error)
    {
        return error == EAGAIN || error == EWOULDBLOCK;
    }

    uint32_t GetCpuCount()
    {
        unsigned n = std::thread::hardware_concurrency();
        return (n > 0) ? static_cast<uint32_t>(n) : 2;
    }
}

#endif // !_WIN32
