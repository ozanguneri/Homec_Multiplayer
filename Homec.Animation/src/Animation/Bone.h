#pragma once

#include <array>
#include <string>
#include <vector>

namespace Homec::Animation
{
    struct Vec2
    {
        float x = 0.0f;
        float y = 0.0f;
    };

    struct Vec3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    struct Quat
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float w = 1.0f;
    };

    struct Matrix4
    {
        std::array<float, 16> m{};

        static Matrix4 Identity();
    };

    struct MaterialInfo
    {
        std::string name;
        std::string diffuseTexture;
        bool missingDiffuseTexture = false;
    };

    struct SkinnedVertex
    {
        Vec3 position;
        Vec3 normal;
        Vec2 texCoord;
        std::array<int, 4> boneIds{ -1, -1, -1, -1 };
        std::array<float, 4> boneWeights{ 0.0f, 0.0f, 0.0f, 0.0f };
    };

    struct ModelMesh
    {
        std::string name;
        std::vector<SkinnedVertex> vertices;
        std::vector<unsigned int> indices;
        int materialIndex = -1;
        bool hasSkinning = false;
    };

    struct Bone
    {
        std::string name;
        int parentIndex = -1;
        std::vector<int> children;
        bool isSkinBone = false;
        bool isArmatureNode = false;
        Vec3 debugBindPosition;
        Vec3 debugPosePosition;
        Matrix4 bindPose = Matrix4::Identity();
        Matrix4 inverseBindPose = Matrix4::Identity();
        Matrix4 localTransform = Matrix4::Identity();
        Matrix4 globalTransform = Matrix4::Identity();
    };
}
