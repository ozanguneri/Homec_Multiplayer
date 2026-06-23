#pragma once
#pragma once
#include <cmath>
#include "Vector3.h"
#include "MathCommon.h"

namespace Homec::Math
{
    struct Matrix4
    {
        float m[4][4]{};

        static Matrix4 Identity()
        {
            Matrix4 r;
            r.m[0][0] = r.m[1][1] = r.m[2][2] = r.m[3][3] = 1.0f;
            return r;
        }

        static Matrix4 Translation(const Vector3& v)
        {
            Matrix4 r = Identity();
            r.m[3][0] = v.x;
            r.m[3][1] = v.y;
            r.m[3][2] = v.z;
            return r;
        }

        static Matrix4 Scale(const Vector3& s)
        {
            Matrix4 r = Identity();
            r.m[0][0] = s.x;
            r.m[1][1] = s.y;
            r.m[2][2] = s.z;
            return r;
        }

        static Matrix4 RotationX(float radians)
        {
            Matrix4 r = Identity();
            float c = std::cos(radians), s = std::sin(radians);
            r.m[1][1] = c; r.m[1][2] = s;
            r.m[2][1] = -s; r.m[2][2] = c;
            return r;
        }

        static Matrix4 RotationY(float radians)
        {
            Matrix4 r = Identity();
            float c = std::cos(radians), s = std::sin(radians);
            r.m[0][0] = c; r.m[0][2] = -s;
            r.m[2][0] = s; r.m[2][2] = c;
            return r;
        }

        static Matrix4 RotationZ(float radians)
        {
            Matrix4 r = Identity();
            float c = std::cos(radians), s = std::sin(radians);
            r.m[0][0] = c; r.m[0][1] = s;
            r.m[1][0] = -s; r.m[1][1] = c;
            return r;
        }

        Matrix4 operator*(const Matrix4& b) const
        {
            Matrix4 r{};
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    for (int k = 0; k < 4; ++k)
                        r.m[i][j] += m[i][k] * b.m[k][j];
            return r;
        }

        Vector3 operator*(const Vector3& v) const
        {
            Vector3 r;
            r.x = v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0] + m[3][0];
            r.y = v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1] + m[3][1];
            r.z = v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] + m[3][2];
            return r;
        }
    };
}
