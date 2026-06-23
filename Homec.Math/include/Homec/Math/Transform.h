#pragma once
#pragma once
#include "Vector3.h"
#include "Matrix4.h"

namespace Homec::Math
{
    struct Transform
    {
        Vector3 position{ 0, 0, 0 };
        Vector3 rotation{ 0, 0, 0 }; // Euler angles in radians
        Vector3 scale{ 1, 1, 1 };

        Matrix4 ToMatrix() const
        {
            Matrix4 S = Matrix4::Scale(scale);
            Matrix4 RX = Matrix4::RotationX(rotation.x);
            Matrix4 RY = Matrix4::RotationY(rotation.y);
            Matrix4 RZ = Matrix4::RotationZ(rotation.z);
            Matrix4 T = Matrix4::Translation(position);

            return S * RZ * RY * RX * T;
        }
    };
}
