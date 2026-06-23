#pragma once

#include "../Animation/AnimationClip.h"

#include "imgui.h"

#include <functional>

namespace Homec::Animation::Rendering
{
    class AnimationViewport
    {
    public:
        void Draw(
            AnimationProject& project,
            int& selectedBone,
            int selectedKeyFrame,
            float fps,
            int activeClip,
            bool showMesh,
            bool showGrid,
            bool showSkeleton,
            bool showBoneNames,
            const std::function<void()>& beginEdit);
        void ResetCamera();

    private:
        ImVec2 Project(Vec3 point, const ImVec2& origin, const ImVec2& size) const;
        void UpdateSceneFrame(const AnimationProject& project);
        void UpdateSelectedKey(AnimationProject& project, int selectedBone, int selectedKeyFrame, float fps, int activeClip);
        float m_yaw = 0.7f;
        float m_pitch = 0.45f;
        float m_distance = 8.0f;
        Vec3 m_sceneCenter{};
        float m_sceneRadius = 5.0f;
        ImVec2 m_pan{ 0.0f, 0.0f };
        bool m_draggingBone = false;
    };
}
