#include "Bone.h"

namespace Homec::Animation
{
    Matrix4 Matrix4::Identity()
    {
        Matrix4 result;
        result.m = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        return result;
    }
}
