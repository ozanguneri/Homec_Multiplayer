#pragma once
#include "Homec/Math/Vector3.h"

namespace Homec::Physics
{
    using namespace Homec::Math;

    // --- Temel sabitler ---
    inline constexpr float GRAVITY = -9.81f;
    inline constexpr float AIR_DAMPING = 0.98f;
    inline constexpr float GROUND_FRICTION = 0.85f;
    inline constexpr float EPSILON = 1e-5f;
    inline constexpr float AIR_DRAG = 0.98f;

    // --- Physics update sabitleri ---
    inline constexpr float FIXED_TIME_STEP = 1.0f / 60.0f; // 60 FPS fizik çözümü

    // --- Yardýmcý tipler ---
    enum class BodyType
    {
        Static,
        Dynamic,
        Kinematic
    };

    // --- Basit fiziksel kuvvet ---
    struct Force
    {
        Vector3 direction{ 0, 0, 0 };
        float magnitude = 0.0f;
    };
}
