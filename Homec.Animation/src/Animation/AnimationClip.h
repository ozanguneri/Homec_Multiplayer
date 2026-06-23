#pragma once

#include "Keyframe.h"
#include "Skeleton.h"

#include <string>
#include <vector>

namespace Homec::Animation
{
    struct BoneTrack
    {
        int boneIndex = -1;
        std::vector<VectorKey> positionKeys;
        std::vector<QuatKey> rotationKeys;
        std::vector<VectorKey> scaleKeys;
    };

    struct AnimationClip
    {
        std::string name = "NewClip";
        float durationSeconds = 1.0f;
        float ticksPerSecond = 30.0f;
        std::vector<BoneTrack> tracks;

        BoneTrack* FindTrack(int boneIndex);
        const BoneTrack* FindTrack(int boneIndex) const;
    };

    struct AnimationProject
    {
        std::string sourceFbxPath;
        bool sourceConvertedToLeftHanded = false;
        Matrix4 globalInverseTransform = Matrix4::Identity();
        std::vector<ModelMesh> meshes;
        std::vector<MaterialInfo> materials;
        Skeleton skeleton;
        std::vector<AnimationClip> clips;
        std::vector<std::string> missingTextures;
    };
}
