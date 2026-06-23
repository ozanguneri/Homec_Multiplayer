#pragma once

#include <cstdint>

namespace Homec::GameServer
{
    static constexpr uint32_t CoopSurvivalMaxPlayers = 4;
    static constexpr uint32_t CoopSurvivalGuestPlayerIdMask = 0xC0000000u;
    static constexpr uint32_t CoopSurvivalGuestPlayerIdNamespace = 0x40000000u;

    inline bool IsCoopSurvivalGuestPlayerId(uint32_t playerId)
    {
        return (playerId & CoopSurvivalGuestPlayerIdMask) == CoopSurvivalGuestPlayerIdNamespace;
    }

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
