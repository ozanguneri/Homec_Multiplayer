#ifdef _WIN32

#include "Homec/GameServer/Platform/NetworkPlatform.h"

namespace Homec::GameServer::Platform
{
    bool InitNetwork()
    {
        WSADATA wsaData;
        return WSAStartup(MAKEWORD(2, 2), &wsaData) == 0;
    }

    void ShutdownNetwork()
    {
        WSACleanup();
    }

    SocketHandle CreateTcpSocket()
    {
        return WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP,
                          nullptr, 0, WSA_FLAG_OVERLAPPED);
    }

    bool SetNonBlocking(SocketHandle sock)
    {
        u_long mode = 1;
        return ioctlsocket(sock, FIONBIO, &mode) == 0;
    }

    bool SetReuseAddr(SocketHandle sock)
    {
        int optVal = 1;
        return setsockopt(sock, SOL_SOCKET, SO_REUSEADDR,
                          reinterpret_cast<const char*>(&optVal), sizeof(optVal)) == 0;
    }

    bool SetTcpNoDelay(SocketHandle sock)
    {
        int optVal = 1;
        return setsockopt(sock, IPPROTO_TCP, TCP_NODELAY,
                          reinterpret_cast<const char*>(&optVal), sizeof(optVal)) == 0;
    }

    bool BindSocket(SocketHandle sock, const std::string& address, uint16_t port)
    {
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        inet_pton(AF_INET, address.c_str(), &addr.sin_addr);
        return bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != SOCKET_ERROR;
    }

    bool ListenSocket(SocketHandle sock, int backlog)
    {
        return listen(sock, backlog) != SOCKET_ERROR;
    }

    SocketHandle AcceptConnection(SocketHandle listenSock, sockaddr_in& clientAddr)
    {
        int addrLen = sizeof(clientAddr);
        return accept(listenSock, reinterpret_cast<sockaddr*>(&clientAddr), &addrLen);
    }

    void ShutdownSocket(SocketHandle sock)
    {
        if (sock != InvalidSocket)
            shutdown(sock, SD_BOTH);
    }

    void CloseSocket(SocketHandle& sock)
    {
        if (sock != InvalidSocket)
        {
            closesocket(sock);
            sock = InvalidSocket;
        }
    }

    int GetLastNetworkError()
    {
        return WSAGetLastError();
    }

    bool IsWouldBlock(int error)
    {
        return error == WSAEWOULDBLOCK;
    }

    uint32_t GetCpuCount()
    {
        SYSTEM_INFO sysInfo;
        GetSystemInfo(&sysInfo);
        return static_cast<uint32_t>(sysInfo.dwNumberOfProcessors);
    }
}

#endif // _WIN32
