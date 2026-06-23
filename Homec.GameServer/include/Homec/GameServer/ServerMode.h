#pragma once

#include <cstdint>

namespace Homec::GameServer
{
    enum class ServerMode : uint8_t
    {
        Mmo = 0,
        CoopSurvival = 1
    };

    inline const char* ToString(ServerMode mode)
    {
        switch (mode)
        {
        case ServerMode::CoopSurvival:
            return "CoopSurvival";
        case ServerMode::Mmo:
        default:
            return "Mmo";
        }
    }
}
