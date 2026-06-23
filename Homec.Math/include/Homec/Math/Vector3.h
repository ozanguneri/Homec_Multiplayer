#pragma once
#include <cmath>
#include "MathCommon.h"

namespace Homec::Math
{
    struct Vector3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;

        // --- Constructors ---
        Vector3() = default;
        Vector3(float X, float Y, float Z) : x(X), y(Y), z(Z) {}

        // --- Basic arithmetic ---
        Vector3 operator+(const Vector3& rhs) const { return { x + rhs.x, y + rhs.y, z + rhs.z }; }
        Vector3 operator-(const Vector3& rhs) const { return { x - rhs.x, y - rhs.y, z - rhs.z }; }
        Vector3 operator*(float s) const { return { x * s, y * s, z * s }; }
        Vector3 operator/(float s) const { return { x / s, y / s, z / s }; }

        Vector3& operator+=(const Vector3& rhs) { x += rhs.x; y += rhs.y; z += rhs.z; return *this; }
        Vector3& operator-=(const Vector3& rhs) { x -= rhs.x; y -= rhs.y; z -= rhs.z; return *this; }
        Vector3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }

        // --- Utility ---
        float Length() const { return std::sqrt(x * x + y * y + z * z); }
        float LengthSquared() const { return x * x + y * y + z * z; }

        Vector3 Normalized() const
        {
            float len = Length();
            return (len > Epsilon) ? (*this) / len : Vector3{};
        }

        void Normalize()
        {
            float len = Length();
            if (len > Epsilon)
            {
                x /= len; y /= len; z /= len;
            }
        }

        // --- Static operations ---
        static float Dot(const Vector3& a, const Vector3& b)
        {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        }

        static Vector3 Cross(const Vector3& a, const Vector3& b)
        {
            return { a.y * b.z - a.z * b.y,
                     a.z * b.x - a.x * b.z,
                     a.x * b.y - a.y * b.x };
        }

        static float Distance(const Vector3& a, const Vector3& b)
        {
            return (a - b).Length();
        }

        static Vector3 Lerp(const Vector3& a, const Vector3& b, float t)
        {
            return a + (b - a) * Clamp(t, 0.0f, 1.0f);
        }
    };
}
