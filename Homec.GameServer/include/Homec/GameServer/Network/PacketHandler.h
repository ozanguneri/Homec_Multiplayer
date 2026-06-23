#pragma once
#include "Homec/GameServer/Network/PacketBuffer.h"
#include "Homec/GameServer/Protocol/Opcodes.h"

#include <functional>
#include <unordered_map>
#include <memory>

namespace Homec::GameServer::Network
{
    class Connection;

    using PacketHandlerFunc = std::function<void(std::shared_ptr<Connection>, PacketBuffer&)>;

    // Opcode-based packet dispatcher.
    // Register handlers for specific opcodes; incoming packets are dispatched here.
    class PacketHandler
    {
    public:
        PacketHandler() = default;

        void Register(Protocol::Opcode opcode, PacketHandlerFunc handler);
        void Dispatch(std::shared_ptr<Connection> conn, PacketBuffer& packet);

    private:
        std::unordered_map<uint16_t, PacketHandlerFunc> m_Handlers;
    };
}
