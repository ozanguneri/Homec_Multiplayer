#pragma once
#include "Homec/GameServer/Game/PlayerSession.h"
#include <cstdint>
#include <cmath>

namespace Homec::GameServer::Game
{
    struct MoveValidationResult
    {
        bool  Valid = false;
        float CorrectedX = 0.0f;
        float CorrectedY = 0.0f;
        float CorrectedZ = 0.0f;
        bool  SpeedHackDetected = false;
        bool  TeleportDetected = false;
    };

    // Server-authoritative movement validator.
    // Checks for speed hacks, teleportation, and invalid positions.
    class MovementValidator
    {
    public:
        MovementValidator() = default;

        void SetMaxSpeed(float speed) { m_MaxSpeed = speed; }
        void SetTeleportThreshold(float threshold) { m_TeleportThreshold = threshold; }
        void SetSpeedTolerance(float tolerance) { m_SpeedTolerance = tolerance; }

        MoveValidationResult Validate(const PlayerSession& session,
                                       float newX, float newY, float newZ,
                                       uint32_t clientTimestamp);

        // Check if a position is within world bounds
        static bool IsInWorldBounds(float x, float y, float z);

    private:
        float Distance3D(float x1, float y1, float z1,
                         float x2, float y2, float z2) const
        {
            float dx = x2 - x1;
            float dy = y2 - y1;
            float dz = z2 - z1;
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        }

        float m_MaxSpeed = 30.0f;               // Max allowed units/sec
        float m_TeleportThreshold = 100.0f;      // Instant-move detection
        float m_SpeedTolerance = 1.5f;            // 50% tolerance for lag + gravity

        static constexpr float WORLD_MIN_X = -10000.0f;
        static constexpr float WORLD_MAX_X =  10000.0f;
        static constexpr float WORLD_MIN_Z = -10000.0f;
        static constexpr float WORLD_MAX_Z =  10000.0f;
        static constexpr float WORLD_MIN_Y = -500.0f;
        static constexpr float WORLD_MAX_Y =  2000.0f;
    };
}
