#include "MathConvert.h"

#include <DirectXMath.h>

namespace Homec::Animation::Math
{
    namespace
    {
        DirectX::XMMATRIX ToXm(const Matrix4& m)
        {
            return DirectX::XMMATRIX(
                m.m[0], m.m[1], m.m[2], m.m[3],
                m.m[4], m.m[5], m.m[6], m.m[7],
                m.m[8], m.m[9], m.m[10], m.m[11],
                m.m[12], m.m[13], m.m[14], m.m[15]);
        }

        Matrix4 FromXm(DirectX::FXMMATRIX matrix)
        {
            DirectX::XMFLOAT4X4 value;
            DirectX::XMStoreFloat4x4(&value, matrix);
            Matrix4 result;
            result.m = {
                value._11, value._12, value._13, value._14,
                value._21, value._22, value._23, value._24,
                value._31, value._32, value._33, value._34,
                value._41, value._42, value._43, value._44
            };
            return result;
        }
    }

    Matrix4 Multiply(const Matrix4& a, const Matrix4& b)
    {
        return FromXm(DirectX::XMMatrixMultiply(ToXm(a), ToXm(b)));
    }

    Matrix4 Inverse(const Matrix4& matrix)
    {
        return FromXm(DirectX::XMMatrixInverse(nullptr, ToXm(matrix)));
    }

    Matrix4 Compose(Vec3 position, Quat rotation, Vec3 scale)
    {
        const auto s = DirectX::XMMatrixScaling(scale.x, scale.y, scale.z);
        const auto r = DirectX::XMMatrixRotationQuaternion(DirectX::XMVectorSet(rotation.x, rotation.y, rotation.z, rotation.w));
        const auto t = DirectX::XMMatrixTranslation(position.x, position.y, position.z);
        return FromXm(s * r * t);
    }

    DecomposedTransform Decompose(const Matrix4& matrix)
    {
        DirectX::XMVECTOR scale;
        DirectX::XMVECTOR rotation;
        DirectX::XMVECTOR translation;
        DirectX::XMMatrixDecompose(&scale, &rotation, &translation, ToXm(matrix));

        DirectX::XMFLOAT3 s;
        DirectX::XMFLOAT4 r;
        DirectX::XMFLOAT3 t;
        DirectX::XMStoreFloat3(&s, scale);
        DirectX::XMStoreFloat4(&r, rotation);
        DirectX::XMStoreFloat3(&t, translation);
        return { { t.x, t.y, t.z }, { r.x, r.y, r.z, r.w }, { s.x, s.y, s.z } };
    }

    Vec3 TransformPoint(const Matrix4& matrix, Vec3 point)
    {
        const auto p = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(point.x, point.y, point.z, 1.0f), ToXm(matrix));
        DirectX::XMFLOAT3 out;
        DirectX::XMStoreFloat3(&out, p);
        return { out.x, out.y, out.z };
    }
}
