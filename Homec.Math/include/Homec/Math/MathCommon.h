#pragma once
#pragma once
#include <algorithm>
#include <cmath>

namespace Homec::Math
{
    // --- Matematiksel sabitler ---
    inline constexpr float PI = 3.14159265358979323846f;
    inline constexpr float TwoPI = 6.28318530717958647692f;
    inline constexpr float HalfPI = 1.57079632679489661923f;
    inline constexpr float Epsilon = 1e-6f;

    // --- Yardýmcý fonksiyonlar ---
    inline float ToRadians(float degrees) { return degrees * (PI / 180.0f); }
    inline float ToDegrees(float radians) { return radians * (180.0f / PI); }

    inline float Clamp(float v, float minV, float maxV)
    {
        return std::clamp(v, minV, maxV);
    }

    inline float Lerp(float a, float b, float t)
    {
        return a + (b - a) * Clamp(t, 0.0f, 1.0f);
    }

    inline bool NearlyEqual(float a, float b, float eps = Epsilon)
    {
        return std::fabs(a - b) <= eps;
    }
}
