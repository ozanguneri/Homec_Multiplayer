#pragma once

#include "Bone.h"

namespace Homec::Animation
{
    struct VectorKey
    {
        float time = 0.0f;
        Vec3 value;
    };

    struct QuatKey
    {
        float time = 0.0f;
        Quat value;
    };

    struct Keyframe
    {
        float time = 0.0f;
        Vec3 position;
        Quat rotation;
        Vec3 scale{ 1.0f, 1.0f, 1.0f };
    };
}
