#include "AnimationSampler.h"
#include "../Utils/MathConvert.h"

#include <algorithm>
#include <cmath>

namespace Homec::Animation
{
    namespace
    {
        Vec3 Lerp(Vec3 a, Vec3 b, float t)
        {
            return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
        }

        Quat Normalize(Quat q)
        {
            const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
            if (len <= 0.00001f)
            {
                return {};
            }
            return { q.x / len, q.y / len, q.z / len, q.w / len };
        }

        Quat Slerp(Quat a, Quat b, float t)
        {
            float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
            if (dot < 0.0f)
            {
                b = { -b.x, -b.y, -b.z, -b.w };
                dot = -dot;
            }
            if (dot > 0.9995f)
            {
                return Normalize({ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t });
            }

            const float theta0 = std::acos(std::clamp(dot, -1.0f, 1.0f));
            const float theta = theta0 * t;
            const float sinTheta = std::sin(theta);
            const float sinTheta0 = std::sin(theta0);
            const float s0 = std::cos(theta) - dot * sinTheta / sinTheta0;
            const float s1 = sinTheta / sinTheta0;
            return { a.x * s0 + b.x * s1, a.y * s0 + b.y * s1, a.z * s0 + b.z * s1, a.w * s0 + b.w * s1 };
        }

        template <typename TKey, typename TValue, typename TInterp>
        TValue SampleKeys(const std::vector<TKey>& keys, float time, TValue fallback, TInterp interp)
        {
            if (keys.empty())
            {
                return fallback;
            }
            if (time <= keys.front().time)
            {
                return keys.front().value;
            }
            if (time >= keys.back().time)
            {
                return keys.back().value;
            }
            for (size_t i = 0; i + 1 < keys.size(); ++i)
            {
                if (time >= keys[i].time && time <= keys[i + 1].time)
                {
                    const float span = keys[i + 1].time - keys[i].time;
                    const float t = span > 0.0f ? (time - keys[i].time) / span : 0.0f;
                    return interp(keys[i].value, keys[i + 1].value, t);
                }
            }
            return fallback;
        }
    }

    namespace
    {
        Pose SamplePose(const Skeleton& skeleton, const AnimationClip& clip, float timeSeconds, bool wrapTime)
        {
            Pose pose;
            pose.bones.resize(skeleton.bones.size());

            float sampleTime = 0.0f;
            if (clip.durationSeconds > 0.0f)
            {
                sampleTime = wrapTime
                    ? std::fmod(std::max(0.0f, timeSeconds), clip.durationSeconds)
                    : std::clamp(timeSeconds, 0.0f, clip.durationSeconds);
            }

            for (size_t i = 0; i < skeleton.bones.size(); ++i)
            {
                const auto bindTransform = Math::Decompose(skeleton.bones[i].bindPose);
                pose.bones[i] = { bindTransform.position, bindTransform.rotation, bindTransform.scale };
                if (const BoneTrack* track = clip.FindTrack(static_cast<int>(i)))
                {
                    pose.bones[i].position = SampleKeys(track->positionKeys, sampleTime, pose.bones[i].position, Lerp);
                    pose.bones[i].rotation = SampleKeys(track->rotationKeys, sampleTime, pose.bones[i].rotation, Slerp);
                    pose.bones[i].scale = SampleKeys(track->scaleKeys, sampleTime, pose.bones[i].scale, Lerp);
                }
            }
            return pose;
        }
    }

    Pose AnimationSampler::Sample(const Skeleton& skeleton, const AnimationClip& clip, float timeSeconds)
    {
        return SamplePose(skeleton, clip, timeSeconds, true);
    }

    Pose AnimationSampler::SampleClamped(const Skeleton& skeleton, const AnimationClip& clip, float timeSeconds)
    {
        return SamplePose(skeleton, clip, timeSeconds, false);
    }

    void AnimationSampler::ApplyPose(Skeleton& skeleton, const Pose& pose)
    {
        const size_t count = std::min(skeleton.bones.size(), pose.bones.size());
        for (size_t i = 0; i < count; ++i)
        {
            skeleton.bones[i].localTransform = Math::Compose(pose.bones[i].position, pose.bones[i].rotation, pose.bones[i].scale);
        }
        skeleton.UpdateGlobalTransforms();
    }

    Keyframe AnimationSampler::ReadCurrentLocalTransform(const Bone& bone, float timeSeconds)
    {
        const auto d = Math::Decompose(bone.localTransform);
        return { timeSeconds, d.position, d.rotation, d.scale };
    }
}
