#pragma once

// ── Platform detection & system headers ──────────────────────────────────────
#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <WinSock2.h>
  #include <WS2tcpip.h>
  #include <Windows.h>
  #pragma comment(lib, "Ws2_32.lib")
#else
  #include <sys/socket.h>
  #include <sys/types.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <arpa/inet.h>
  #include <unistd.h>
  #include <fcntl.h>
  #include <sys/epoll.h>
  #include <sys/eventfd.h>
  #include <poll.h>
  #include <cerrno>
  #include <csignal>
  #include <cstring>
#endif

#include <cstdint>
#include <string>

namespace Homec::GameServer::Platform
{
    // ── Unified socket handle ────────────────────────────────────────────────
#ifdef _WIN32
    using SocketHandle = SOCKET;
    static constexpr SocketHandle InvalidSocket = INVALID_SOCKET;
#else
    using SocketHandle = int;
    static constexpr SocketHandle InvalidSocket = -1;
#endif

    // ── Network lifecycle ────────────────────────────────────────────────────
    bool InitNetwork();
    void ShutdownNetwork();

    // ── Socket creation & configuration ──────────────────────────────────────
    SocketHandle CreateTcpSocket();
    bool SetNonBlocking(SocketHandle sock);
    bool SetReuseAddr(SocketHandle sock);
    bool SetTcpNoDelay(SocketHandle sock);

    // ── Socket operations ────────────────────────────────────────────────────
    bool BindSocket(SocketHandle sock, const std::string& address, uint16_t port);
    bool ListenSocket(SocketHandle sock, int backlog);
    SocketHandle AcceptConnection(SocketHandle listenSock, sockaddr_in& clientAddr);
    void ShutdownSocket(SocketHandle sock);
    void CloseSocket(SocketHandle& sock);

    // ── Error handling ───────────────────────────────────────────────────────
    int  GetLastNetworkError();
    bool IsWouldBlock(int error);

    // ── System info ──────────────────────────────────────────────────────────
    uint32_t GetCpuCount();
}
