#include "CreatureAnimationPresets.h"

#include "../Utils/MathConvert.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace Homec::Animation
{
    namespace
    {
        struct BaseBoneTransform
        {
            Vec3 position;
            Quat rotation;
            Vec3 scale;
            bool animate = false;
        };

        struct FramePose
        {
            int frame = 1;
            std::vector<Vec3> positions;
        };

        float Length(Vec3 value)
        {
            return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
        }

        Vec3 Add(Vec3 a, Vec3 b)
        {
            return { a.x + b.x, a.y + b.y, a.z + b.z };
        }

        Vec3 Subtract(Vec3 a, Vec3 b)
        {
            return { a.x - b.x, a.y - b.y, a.z - b.z };
        }

        Vec3 Scale(Vec3 value, float scalar)
        {
            return { value.x * scalar, value.y * scalar, value.z * scalar };
        }

        Vec3 ClampLength(Vec3 value, float maxLength)
        {
            const float length = Length(value);
            if (length <= maxLength || length <= 0.00001f)
            {
                return value;
            }

            const float scale = maxLength / length;
            return Scale(value, scale);
        }

        Vec3 NormalizeOrFallback(Vec3 value, Vec3 fallback)
        {
            const float length = Length(value);
            if (length <= 0.00001f)
            {
                return fallback;
            }
            return Scale(value, 1.0f / length);
        }

        std::vector<BaseBoneTransform> CaptureBasePose(const Skeleton& skeleton)
        {
            std::vector<BaseBoneTransform> basePose(skeleton.bones.size());
            for (size_t i = 0; i < skeleton.bones.size(); ++i)
            {
                const auto transform = Math::Decompose(skeleton.bones[i].localTransform);
                basePose[i] = { transform.position, transform.rotation, transform.scale, skeleton.bones[i].isArmatureNode };
            }
            return basePose;
        }

        float ComputeReferenceBoneLength(const Skeleton& skeleton)
        {
            float total = 0.0f;
            int count = 0;
            for (int i = 0; i < static_cast<int>(skeleton.bones.size()); ++i)
            {
                const Bone& bone = skeleton.bones[i];
                if (bone.parentIndex < 0 || bone.parentIndex >= static_cast<int>(skeleton.bones.size()))
                {
                    continue;
                }

                const Vec3 delta = Subtract(bone.debugBindPosition, skeleton.bones[bone.parentIndex].debugBindPosition);
                const float length = Length(delta);
                if (length > 0.0001f)
                {
                    total += length;
                    ++count;
                }
            }

            if (count == 0)
            {
                return 0.1f;
            }

            return (std::max)(0.05f, total / static_cast<float>(count));
        }

        float ComputeParentBoneLength(const Skeleton& skeleton, int boneIndex, float fallbackLength)
        {
            if (boneIndex < 0 || boneIndex >= static_cast<int>(skeleton.bones.size()))
            {
                return fallbackLength;
            }

            const int parent = skeleton.bones[boneIndex].parentIndex;
            if (parent < 0 || parent >= static_cast<int>(skeleton.bones.size()))
            {
                return fallbackLength;
            }

            const Vec3 delta = Subtract(skeleton.bones[boneIndex].debugBindPosition, skeleton.bones[parent].debugBindPosition);
            const float length = Length(delta);
            return length > 0.0001f ? length : fallbackLength;
        }

        Vec3 ComputeForwardAxis(const Skeleton& skeleton, const BoneRoleMap& roleMap)
        {
            const int bodyIndex = roleMap.Has(BoneRole::Body)
                ? roleMap.Find(BoneRole::Body)
                : roleMap.Has(BoneRole::Spine) ? roleMap.Find(BoneRole::Spine) : roleMap.Find(BoneRole::Root);
            const int headIndex = roleMap.Find(BoneRole::Head);
            const int tailIndex = roleMap.Find(BoneRole::Tail);

            if (bodyIndex >= 0 && headIndex >= 0)
            {
                Vec3 forward = Subtract(skeleton.bones[headIndex].debugBindPosition, skeleton.bones[bodyIndex].debugBindPosition);
                forward.y = 0.0f;
                return NormalizeOrFallback(forward, { 0.0f, 0.0f, 1.0f });
            }

            if (bodyIndex >= 0 && tailIndex >= 0)
            {
                Vec3 forward = Subtract(skeleton.bones[bodyIndex].debugBindPosition, skeleton.bones[tailIndex].debugBindPosition);
                forward.y = 0.0f;
                return NormalizeOrFallback(forward, { 0.0f, 0.0f, 1.0f });
            }

            return { 0.0f, 0.0f, 1.0f };
        }

        FramePose MakeFramePose(int frame, const std::vector<BaseBoneTransform>& basePose)
        {
            FramePose pose;
            pose.frame = frame;
            pose.positions.resize(basePose.size());
            for (size_t i = 0; i < basePose.size(); ++i)
            {
                pose.positions[i] = basePose[i].position;
            }
            return pose;
        }

        void AddAnimatedBoneName(const Skeleton& skeleton, int boneIndex, std::vector<std::string>& animatedBoneNames)
        {
            if (boneIndex < 0 || boneIndex >= static_cast<int>(skeleton.bones.size()))
            {
                return;
            }

            const std::string& boneName = skeleton.bones[boneIndex].name;
            if (std::find(animatedBoneNames.begin(), animatedBoneNames.end(), boneName) == animatedBoneNames.end())
            {
                animatedBoneNames.push_back(boneName);
            }
        }

        void ApplyOffsetToBone(
            const Skeleton& skeleton,
            const std::vector<BaseBoneTransform>& basePose,
            FramePose& framePose,
            int boneIndex,
            Vec3 offset,
            float referenceBoneLength,
            std::vector<std::string>& animatedBoneNames)
        {
            if (boneIndex < 0 || boneIndex >= static_cast<int>(skeleton.bones.size()) || boneIndex >= static_cast<int>(framePose.positions.size()))
            {
                return;
            }

            const float parentBoneLength = ComputeParentBoneLength(skeleton, boneIndex, referenceBoneLength);
            const float maxGeneratedOffset = (std::max)(0.02f, parentBoneLength * 0.6f);
            Vec3 clampedOffset = ClampLength(offset, maxGeneratedOffset);
            Vec3 finalPosition = Add(basePose[boneIndex].position, clampedOffset);

            const auto bindTransform = Math::Decompose(skeleton.bones[boneIndex].bindPose);
            const float maxOffsetFromBind = (std::max)(0.05f, parentBoneLength * 0.75f);
            const Vec3 baseOffsetFromBind = Subtract(basePose[boneIndex].position, bindTransform.position);
            if (Length(baseOffsetFromBind) <= maxOffsetFromBind + 0.0001f)
            {
                Vec3 offsetFromBind = Subtract(finalPosition, bindTransform.position);
                offsetFromBind = ClampLength(offsetFromBind, maxOffsetFromBind);
                finalPosition = Add(bindTransform.position, offsetFromBind);
            }

            framePose.positions[boneIndex] = finalPosition;
            AddAnimatedBoneName(skeleton, boneIndex, animatedBoneNames);
        }

        void ApplyOffsetToRole(
            const Skeleton& skeleton,
            const std::vector<BaseBoneTransform>& basePose,
            const BoneRoleMap& roleMap,
            FramePose& framePose,
            BoneRole role,
            Vec3 offset,
            float referenceBoneLength,
            std::vector<std::string>& animatedBoneNames)
        {
            ApplyOffsetToBone(skeleton, basePose, framePose, roleMap.Find(role), offset, referenceBoneLength, animatedBoneNames);
        }

        void AddWarningIfMissingRole(const BoneRoleMap& roleMap, BoneRole role, std::vector<std::string>& warnings)
        {
            if (!roleMap.Has(role))
            {
                warnings.push_back(std::string("Could not detect required bone role: ") + ToString(role) + ".");
            }
        }

        AnimationClip BuildClip(
            const Skeleton& skeleton,
            const std::vector<BaseBoneTransform>& basePose,
            const std::vector<FramePose>& framePoses,
            const std::string& clipName,
            int endFrame,
            float fps)
        {
            AnimationClip clip;
            clip.name = clipName;
            clip.ticksPerSecond = fps;
            clip.durationSeconds = static_cast<float>((std::max)(1, endFrame - 1)) / (std::max)(1.0f, fps);

            for (int boneIndex = 0; boneIndex < static_cast<int>(skeleton.bones.size()); ++boneIndex)
            {
                if (!basePose[boneIndex].animate)
                {
                    continue;
                }

                BoneTrack track;
                track.boneIndex = boneIndex;
                for (const FramePose& framePose : framePoses)
                {
                    const float time = static_cast<float>(framePose.frame - 1) / (std::max)(1.0f, fps);
                    track.positionKeys.push_back({ time, framePose.positions[boneIndex] });
                    track.rotationKeys.push_back({ time, basePose[boneIndex].rotation });
                    track.scaleKeys.push_back({ time, basePose[boneIndex].scale });
                }
                clip.tracks.push_back(std::move(track));
            }

            return clip;
        }

        GeneratedAnimationResult BuildUnsupportedResult(const AnimationCommand& command)
        {
            GeneratedAnimationResult result;
            result.summary = "No preset generator is implemented for creature="
                + std::string(ToString(command.creature))
                + ", action=" + ToString(command.action) + ".";
            return result;
        }
    }

    GeneratedAnimationResult GeneratePresetClip(const Skeleton& skeleton, const AnimationCommand& command, const std::string& clipName)
    {
        if (command.action == ActionType::Attack && command.creature == CreatureType::Frog)
        {
            return GenerateFrogAttackPreset(skeleton, clipName);
        }

        if (command.action == ActionType::Idle)
        {
            return GenerateIdlePreset(skeleton, clipName);
        }

        if (command.action == ActionType::Walk)
        {
            return GenerateWalkingPreset(skeleton, clipName);
        }

        return BuildUnsupportedResult(command);
    }

    GeneratedAnimationResult GenerateFrogAttackPreset(const Skeleton& skeleton, const std::string& clipName)
    {
        GeneratedAnimationResult result;
        result.startFrame = 1;
        result.endFrame = 40;
        result.fps = 30.0f;
        result.detectedRoles = DetectBoneRoles(skeleton);

        if (skeleton.bones.empty())
        {
            result.summary = "Cannot generate frog attack without a loaded skeleton.";
            result.warnings.push_back("Load a rigged creature before generating the frog attack preset.");
            return result;
        }

        AddWarningIfMissingRole(result.detectedRoles, BoneRole::Root, result.warnings);
        AddWarningIfMissingRole(result.detectedRoles, BoneRole::Head, result.warnings);

        const std::vector<BaseBoneTransform> basePose = CaptureBasePose(skeleton);
        const float referenceBoneLength = ComputeReferenceBoneLength(skeleton);
        const Vec3 forward = ComputeForwardAxis(skeleton, result.detectedRoles);
        const Vec3 upward{ 0.0f, 1.0f, 0.0f };

        FramePose frame1 = MakeFramePose(1, basePose);
        FramePose frame8 = MakeFramePose(8, basePose);
        FramePose frame15 = MakeFramePose(15, basePose);
        FramePose frame22 = MakeFramePose(22, basePose);
        FramePose frame32 = MakeFramePose(32, basePose);
        FramePose frame40 = MakeFramePose(40, basePose);

        const float crouchTravel = referenceBoneLength * 0.18f;
        const float bodyTravel = referenceBoneLength * 0.44f;
        const float fullBodyLunge = referenceBoneLength * 0.16f;

        ApplyOffsetToRole(skeleton, basePose, result.detectedRoles, frame8, BoneRole::Root,
            Add(Scale(forward, -bodyTravel * 0.22f), Scale(upward, -crouchTravel)), referenceBoneLength, result.animatedBoneNames);

        ApplyOffsetToRole(skeleton, basePose, result.detectedRoles, frame15, BoneRole::Root,
            Add(Scale(forward, bodyTravel * 1.04f + fullBodyLunge), Scale(upward, crouchTravel * 0.95f)), referenceBoneLength, result.animatedBoneNames);

        ApplyOffsetToRole(skeleton, basePose, result.detectedRoles, frame22, BoneRole::Root,
            Add(Scale(forward, bodyTravel * 0.74f + fullBodyLunge * 0.45f), Scale(upward, crouchTravel * 0.28f)), referenceBoneLength, result.animatedBoneNames);

        ApplyOffsetToRole(skeleton, basePose, result.detectedRoles, frame32, BoneRole::Root,
            Scale(forward, bodyTravel * 0.30f + fullBodyLunge * 0.20f), referenceBoneLength, result.animatedBoneNames);

        const std::vector<FramePose> framePoses{ frame1, frame8, frame15, frame22, frame32, frame40 };
        result.clip = BuildClip(skeleton, basePose, framePoses, clipName, result.endFrame, result.fps);
        result.succeeded = !result.animatedBoneNames.empty();
        result.summary = result.succeeded
            ? "Generated frog attack preset clip."
            : "Frog attack preset could not find enough usable bones to generate motion.";
        if (!result.succeeded)
        {
            result.warnings.push_back("No animated bones were produced by the frog attack preset.");
        }

        return result;
    }

    GeneratedAnimationResult GenerateIdlePreset(const Skeleton& skeleton, const std::string& clipName)
    {
        GeneratedAnimationResult result;
        result.startFrame = 1;
        result.endFrame = 60;
        result.fps = 30.0f;
        result.detectedRoles = DetectBoneRoles(skeleton);

        if (skeleton.bones.empty())
        {
            result.summary = "Cannot generate idle preset without a loaded skeleton.";
            result.warnings.push_back("Load a rigged creature before generating the idle preset.");
            return result;
        }

        const std::vector<BaseBoneTransform> basePose = CaptureBasePose(skeleton);
        const float referenceBoneLength = ComputeReferenceBoneLength(skeleton);
        const Vec3 upward{ 0.0f, 1.0f, 0.0f };

        FramePose frame1 = MakeFramePose(1, basePose);
        FramePose frame30 = MakeFramePose(30, basePose);
        FramePose frame60 = MakeFramePose(60, basePose);

        const float breathLift = referenceBoneLength * 0.08f;
        ApplyOffsetToRole(skeleton, basePose, result.detectedRoles, frame30, BoneRole::Root, Scale(upward, breathLift * 0.45f), referenceBoneLength, result.animatedBoneNames);

        const std::vector<FramePose> framePoses{ frame1, frame30, frame60 };
        result.clip = BuildClip(skeleton, basePose, framePoses, clipName, result.endFrame, result.fps);
        result.succeeded = !result.animatedBoneNames.empty();
        result.summary = result.succeeded
            ? "Generated idle breathing preset clip."
            : "Idle preset could not find enough usable bones to generate motion.";
        if (!result.succeeded)
        {
            result.warnings.push_back("No animated bones were produced by the idle preset.");
        }

        return result;
    }

    GeneratedAnimationResult GenerateWalkingPreset(const Skeleton& skeleton, const std::string& clipName)
    {
        GeneratedAnimationResult result;
        result.startFrame = 1;
        result.endFrame = 48;
        result.fps = 30.0f;
        result.detectedRoles = DetectBoneRoles(skeleton);

        if (skeleton.bones.empty())
        {
            result.summary = "Cannot generate walking preset without a loaded skeleton.";
            result.warnings.push_back("Load a rigged creature before generating the walking preset.");
            return result;
        }

        AddWarningIfMissingRole(result.detectedRoles, BoneRole::Root, result.warnings);

        const std::vector<BaseBoneTransform> basePose = CaptureBasePose(skeleton);
        const float referenceBoneLength = ComputeReferenceBoneLength(skeleton);
        const Vec3 forward = ComputeForwardAxis(skeleton, result.detectedRoles);
        const Vec3 upward{ 0.0f, 1.0f, 0.0f };

        FramePose frame1 = MakeFramePose(1, basePose);
        FramePose frame8 = MakeFramePose(8, basePose);
        FramePose frame16 = MakeFramePose(16, basePose);
        FramePose frame24 = MakeFramePose(24, basePose);
        FramePose frame34 = MakeFramePose(34, basePose);
        FramePose frame48 = MakeFramePose(48, basePose);

        const float crouchTravel = referenceBoneLength * 0.15f;
        const float hopTravel = referenceBoneLength * 0.34f;
        const float bodyTravel = referenceBoneLength * 0.24f;

        ApplyOffsetToRole(skeleton, basePose, result.detectedRoles, frame8, BoneRole::Root,
            Add(Scale(forward, -bodyTravel * 0.18f), Scale(upward, -crouchTravel)), referenceBoneLength, result.animatedBoneNames);

        ApplyOffsetToRole(skeleton, basePose, result.detectedRoles, frame16, BoneRole::Root,
            Add(Scale(forward, hopTravel * 0.92f), Scale(upward, crouchTravel * 0.92f)), referenceBoneLength, result.animatedBoneNames);

        ApplyOffsetToRole(skeleton, basePose, result.detectedRoles, frame24, BoneRole::Root,
            Add(Scale(forward, hopTravel * 0.74f), Scale(upward, crouchTravel * 0.42f)), referenceBoneLength, result.animatedBoneNames);

        ApplyOffsetToRole(skeleton, basePose, result.detectedRoles, frame34, BoneRole::Root,
            Add(Scale(forward, hopTravel * 0.26f), Scale(upward, -crouchTravel * 0.24f)), referenceBoneLength, result.animatedBoneNames);

        const std::vector<FramePose> framePoses{ frame1, frame8, frame16, frame24, frame34, frame48 };
        result.clip = BuildClip(skeleton, basePose, framePoses, clipName, result.endFrame, result.fps);
        result.succeeded = !result.animatedBoneNames.empty();
        result.summary = result.succeeded
            ? "Generated frog-style hopping walking preset clip."
            : "Walking preset could not find enough usable bones to generate motion.";
        if (!result.succeeded)
        {
            result.warnings.push_back("No animated bones were produced by the walking preset.");
        }

        return result;
    }
}
