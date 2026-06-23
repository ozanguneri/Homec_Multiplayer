#pragma once

#include "../Animation/Bone.h"

namespace Homec::Animation::Math
{
    struct DecomposedTransform
    {
        Vec3 position;
        Quat rotation;
        Vec3 scale{ 1.0f, 1.0f, 1.0f };
    };

    Matrix4 Multiply(const Matrix4& a, const Matrix4& b);
    Matrix4 Inverse(const Matrix4& matrix);
    Matrix4 Compose(Vec3 position, Quat rotation, Vec3 scale);
    DecomposedTransform Decompose(const Matrix4& matrix);
    Vec3 TransformPoint(const Matrix4& matrix, Vec3 point);
}
