#include "Homec/GameServer/Network/PacketHandler.h"
#include "Homec/GameServer/Network/Connection.h"
#include "Homec/GameServer/Log/Logger.h"

namespace Homec::GameServer::Network
{
    void PacketHandler::Register(Protocol::Opcode opcode, PacketHandlerFunc handler)
    {
        m_Handlers[static_cast<uint16_t>(opcode)] = std::move(handler);
    }

    void PacketHandler::Dispatch(std::shared_ptr<Connection> conn, PacketBuffer& packet)
    {
        uint16_t opcodeVal = static_cast<uint16_t>(packet.GetOpcode());
        auto it = m_Handlers.find(opcodeVal);

        if (it != m_Handlers.end())
        {
            try
            {
                it->second(conn, packet);
            }
            catch (const std::exception& e)
            {
                LOG_ERROR("PacketHandler",
                    "Exception handling opcode 0x" +
                    std::to_string(opcodeVal) + ": " + e.what());
            }
        }
        else
        {
            LOG_WARN("PacketHandler",
                "Unhandled opcode: 0x" + std::to_string(opcodeVal) +
                " from connection " + std::to_string(conn->GetConnectionId()));
        }
    }
}
