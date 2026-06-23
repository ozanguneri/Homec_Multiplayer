#include "Homec/GameServer/Game/MovementValidator.h"
#include "Homec/GameServer/Log/Logger.h"

#include <chrono>

namespace Homec::GameServer::Game
{
    MoveValidationResult MovementValidator::Validate(const PlayerSession& session,
                                                       float newX, float newY, float newZ,
                                                       uint32_t clientTimestamp)
    {
        MoveValidationResult result;
        result.CorrectedX = newX;
        result.CorrectedY = newY;
        result.CorrectedZ = newZ;

        // Check world bounds
        if (!IsInWorldBounds(newX, newY, newZ))
        {
            result.Valid = false;
            // Snap to last known good position
            float lx, ly, lz;
            session.GetLastMovePosition(lx, ly, lz);
            result.CorrectedX = lx;
            result.CorrectedY = ly;
            result.CorrectedZ = lz;
            return result;
        }

        float lx, ly, lz;
        session.GetLastMovePosition(lx, ly, lz);

        float dist = Distance3D(lx, ly, lz, newX, newY, newZ);

        // Teleport detection
        if (dist > m_TeleportThreshold)
        {
            result.Valid = false;
            result.TeleportDetected = true;
            result.CorrectedX = lx;
            result.CorrectedY = ly;
            result.CorrectedZ = lz;

            LOG_WARN("Movement", "Teleport detected for player " +
                std::to_string(session.GetPlayerId()) +
                " distance=" + std::to_string(dist));
            return result;
        }

        // Speed hack detection
        uint64_t lastTime = session.GetLastMoveTime();
        if (lastTime > 0 && clientTimestamp > lastTime)
        {
            float dtSeconds = (clientTimestamp - lastTime) / 1000.0f;
            if (dtSeconds > 0.001f)
            {
                float actualSpeed = dist / dtSeconds;
                float maxAllowed = session.GetStats().MoveSpeed * m_SpeedTolerance;

                if (actualSpeed > maxAllowed)
                {
                    result.Valid = false;
                    result.SpeedHackDetected = true;

                    // Correct position: allow movement at max speed in that direction
                    float ratio = (maxAllowed * dtSeconds) / dist;
                    result.CorrectedX = lx + (newX - lx) * ratio;
                    result.CorrectedY = ly + (newY - ly) * ratio;
                    result.CorrectedZ = lz + (newZ - lz) * ratio;

                    LOG_WARN("Movement", "Speed hack detected for player " +
                        std::to_string(session.GetPlayerId()) +
                        " speed=" + std::to_string(actualSpeed) +
                        " max=" + std::to_string(maxAllowed));
                    return result;
                }
            }
        }

        result.Valid = true;
        return result;
    }

    bool MovementValidator::IsInWorldBounds(float x, float y, float z)
    {
        return x >= WORLD_MIN_X && x <= WORLD_MAX_X &&
               y >= WORLD_MIN_Y && y <= WORLD_MAX_Y &&
               z >= WORLD_MIN_Z && z <= WORLD_MAX_Z;
    }
}
