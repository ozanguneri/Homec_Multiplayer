#include "AnimationViewport.h"
#include "../Animation/AnimationSampler.h"
#include "../Utils/MathConvert.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Homec::Animation::Rendering
{
    namespace
    {
        float Length(Vec3 value)
        {
            return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
        }

        Vec3 ClampLength(Vec3 value, float maxLength)
        {
            const float length = Length(value);
            if (length <= maxLength || length <= 0.00001f)
            {
                return value;
            }
            const float scale = maxLength / length;
            return { value.x * scale, value.y * scale, value.z * scale };
        }

        int FindNearestSkinParent(const AnimationProject& project, int boneIndex)
        {
            int parent = project.skeleton.bones[boneIndex].parentIndex;
            while (parent >= 0 && parent < static_cast<int>(project.skeleton.bones.size()))
            {
                if (project.skeleton.bones[parent].isSkinBone)
                {
                    return parent;
                }
                parent = project.skeleton.bones[parent].parentIndex;
            }
            return -1;
        }

        Vec3 SkinVertex(const AnimationProject& project, const ModelMesh& mesh, const SkinnedVertex& vertex)
        {
            if (!mesh.hasSkinning)
            {
                return vertex.position;
            }

            Vec3 skinnedPosition{};
            float totalWeight = 0.0f;
            for (int i = 0; i < 4; ++i)
            {
                const int boneId = vertex.boneIds[i];
                const float weight = vertex.boneWeights[i];
                if (boneId < 0 || boneId >= static_cast<int>(project.skeleton.bones.size()) || weight <= 0.0f)
                {
                    continue;
                }

                const Bone& bone = project.skeleton.bones[boneId];
                const Matrix4 finalMatrix = Math::Multiply(
                    Math::Multiply(bone.inverseBindPose, bone.globalTransform),
                    project.globalInverseTransform);
                const Vec3 transformed = Math::TransformPoint(finalMatrix, vertex.position);
                skinnedPosition.x += transformed.x * weight;
                skinnedPosition.y += transformed.y * weight;
                skinnedPosition.z += transformed.z * weight;
                totalWeight += weight;
            }

            if (totalWeight <= 0.0f)
            {
                return vertex.position;
            }
            return totalWeight >= 0.9999f
                ? skinnedPosition
                : Vec3{
                    skinnedPosition.x / totalWeight,
                    skinnedPosition.y / totalWeight,
                    skinnedPosition.z / totalWeight
                };
        }
    }

    void AnimationViewport::ResetCamera()
    {
        m_yaw = 0.7f;
        m_pitch = 0.45f;
        m_distance = 8.0f;
        m_pan = { 0.0f, 0.0f };
    }

    ImVec2 AnimationViewport::Project(Vec3 point, const ImVec2& origin, const ImVec2& size) const
    {
        point.x = (point.x - m_sceneCenter.x) / m_sceneRadius * 3.0f;
        point.y = (point.y - m_sceneCenter.y) / m_sceneRadius * 3.0f;
        point.z = (point.z - m_sceneCenter.z) / m_sceneRadius * 3.0f;

        const float cy = std::cos(m_yaw);
        const float sy = std::sin(m_yaw);
        const float cp = std::cos(m_pitch);
        const float sp = std::sin(m_pitch);

        const float x = point.x * cy - point.z * sy;
        const float z = point.x * sy + point.z * cy;
        const float y = point.y * cp - z * sp;
        const float depth = std::max(0.2f, point.y * sp + z * cp + m_distance);
        const float scale = (std::min)(size.x, size.y) * 0.7f / depth;
        return { origin.x + size.x * 0.5f + x * scale + m_pan.x, origin.y + size.y * 0.55f - y * scale + m_pan.y };
    }

    void AnimationViewport::UpdateSceneFrame(const AnimationProject& project)
    {
        Vec3 minValue{
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max()
        };
        Vec3 maxValue{
            std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest()
        };
        bool hasPoint = false;

        auto include = [&](Vec3 p)
        {
            minValue.x = (std::min)(minValue.x, p.x);
            minValue.y = (std::min)(minValue.y, p.y);
            minValue.z = (std::min)(minValue.z, p.z);
            maxValue.x = (std::max)(maxValue.x, p.x);
            maxValue.y = (std::max)(maxValue.y, p.y);
            maxValue.z = (std::max)(maxValue.z, p.z);
            hasPoint = true;
        };

        for (const auto& mesh : project.meshes)
        {
            for (const auto& vertex : mesh.vertices)
            {
                include(SkinVertex(project, mesh, vertex));
            }
        }
        for (const auto& bone : project.skeleton.bones)
        {
            if (bone.isSkinBone)
            {
                include(bone.debugBindPosition);
            }
        }

        if (!hasPoint)
        {
            m_sceneCenter = {};
            m_sceneRadius = 5.0f;
            return;
        }

        m_sceneCenter = {
            (minValue.x + maxValue.x) * 0.5f,
            (minValue.y + maxValue.y) * 0.5f,
            (minValue.z + maxValue.z) * 0.5f
        };
        const float dx = maxValue.x - minValue.x;
        const float dy = maxValue.y - minValue.y;
        const float dz = maxValue.z - minValue.z;
        m_sceneRadius = (std::max)(0.001f, (std::max)(dx, (std::max)(dy, dz)) * 0.5f);
    }

    void AnimationViewport::UpdateSelectedKey(AnimationProject& project, int selectedBone, int selectedKeyFrame, float fps, int activeClip)
    {
        if (activeClip < 0 || activeClip >= static_cast<int>(project.clips.size()) || selectedBone < 0 || selectedKeyFrame < 0)
        {
            return;
        }

        AnimationClip& clip = project.clips[activeClip];
        BoneTrack* track = clip.FindTrack(selectedBone);
        if (!track)
        {
            clip.tracks.push_back({});
            track = &clip.tracks.back();
            track->boneIndex = selectedBone;
        }

        const float time = static_cast<float>(selectedKeyFrame - 1) / (std::max)(1.0f, fps);
        const Keyframe key = AnimationSampler::ReadCurrentLocalTransform(project.skeleton.bones[selectedBone], time);
        auto upsertVec = [time](std::vector<VectorKey>& keys, Vec3 value)
        {
            for (auto& item : keys)
            {
                if (std::abs(item.time - time) < 0.0001f)
                {
                    item.value = value;
                    return;
                }
            }
            keys.push_back({ time, value });
        };
        auto upsertQuat = [time](std::vector<QuatKey>& keys, Quat value)
        {
            for (auto& item : keys)
            {
                if (std::abs(item.time - time) < 0.0001f)
                {
                    item.value = value;
                    return;
                }
            }
            keys.push_back({ time, value });
        };
        upsertVec(track->positionKeys, key.position);
        upsertQuat(track->rotationKeys, key.rotation);
        upsertVec(track->scaleKeys, key.scale);
    }

    void AnimationViewport::Draw(
        AnimationProject& project,
        int& selectedBone,
        int selectedKeyFrame,
        float fps,
        int activeClip,
        bool showMesh,
        bool showGrid,
        bool showSkeleton,
        bool showBoneNames,
        const std::function<void()>& beginEdit)
    {
        ImGui::BeginChild("AnimationViewportCanvas", ImVec2(0, 0), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 size = ImGui::GetContentRegionAvail();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        UpdateSceneFrame(project);
        draw->AddRectFilled(origin, { origin.x + size.x, origin.y + size.y }, IM_COL32(246, 247, 249, 255));

        const bool hovered = ImGui::IsWindowHovered();
        const ImGuiIO& io = ImGui::GetIO();
        if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Right))
        {
            m_yaw += io.MouseDelta.x * 0.01f;
            m_pitch = (std::max)(-1.35f, (std::min)(1.35f, m_pitch + io.MouseDelta.y * 0.01f));
        }
        if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
        {
            m_pan.x += io.MouseDelta.x;
            m_pan.y += io.MouseDelta.y;
        }
        if (hovered && io.MouseWheel != 0.0f)
        {
            m_distance = (std::max)(1.0f, m_distance - io.MouseWheel * 0.7f);
        }
        if (hovered && ImGui::IsKeyPressed(ImGuiKey_F))
        {
            ResetCamera();
        }

        if (showGrid)
        {
            for (int i = -10; i <= 10; ++i)
            {
                const ImU32 color = i == 0 ? IM_COL32(150, 156, 166, 255) : IM_COL32(218, 222, 228, 255);
                const float line = static_cast<float>(i) * m_sceneRadius * 0.25f;
                const float extent = m_sceneRadius * 2.5f;
                draw->AddLine(Project({ line, 0.0f, -extent }, origin, size), Project({ line, 0.0f, extent }, origin, size), color);
                draw->AddLine(Project({ -extent, 0.0f, line }, origin, size), Project({ extent, 0.0f, line }, origin, size), color);
            }
        }

        if (showMesh)
        {
            for (const auto& mesh : project.meshes)
            {
                for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
                {
                    const Vec3 a = SkinVertex(project, mesh, mesh.vertices[mesh.indices[i]]);
                    const Vec3 b = SkinVertex(project, mesh, mesh.vertices[mesh.indices[i + 1]]);
                    const Vec3 c = SkinVertex(project, mesh, mesh.vertices[mesh.indices[i + 2]]);
                    const ImVec2 pa = Project(a, origin, size);
                    const ImVec2 pb = Project(b, origin, size);
                    const ImVec2 pc = Project(c, origin, size);
                    draw->AddTriangleFilled(pa, pb, pc, IM_COL32(62, 90, 125, 120));
                }
            }
        }

        if (showSkeleton)
        {
            int nearestBone = -1;
            float nearestDistSq = 14.0f * 14.0f;
            for (int i = 0; i < static_cast<int>(project.skeleton.bones.size()); ++i)
            {
                const Bone& bone = project.skeleton.bones[i];
                if (!bone.isSkinBone)
                {
                    continue;
                }
                const Vec3 p = bone.debugPosePosition;
                const ImVec2 screen = Project(p, origin, size);
                const bool selected = i == selectedBone;
                const float dx = io.MousePos.x - screen.x;
                const float dy = io.MousePos.y - screen.y;
                const float distSq = dx * dx + dy * dy;
                if (distSq < nearestDistSq)
                {
                    nearestDistSq = distSq;
                    nearestBone = i;
                }

                const int parentBone = FindNearestSkinParent(project, i);
                if (parentBone >= 0)
                {
                    const Vec3 parent = project.skeleton.bones[parentBone].debugPosePosition;
                    const ImVec2 parentScreen = Project(parent, origin, size);
                    const float dx = parentScreen.x - screen.x;
                    const float dy = parentScreen.y - screen.y;
                    if ((dx * dx + dy * dy) > 1.0f)
                    {
                        draw->AddLine(parentScreen, screen, selected ? IM_COL32(255, 120, 0, 255) : IM_COL32(0, 180, 80, 255), selected ? 3.0f : 2.0f);
                    }
                }
                draw->AddCircleFilled(screen, selected ? 5.0f : 3.5f, selected ? IM_COL32(255, 120, 0, 255) : IM_COL32(0, 210, 95, 255));
                if (showBoneNames)
                {
                    draw->AddText({ screen.x + 5.0f, screen.y - 5.0f }, IM_COL32(28, 32, 38, 255), bone.name.c_str());
                }
            }

            if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && nearestBone >= 0)
            {
                selectedBone = nearestBone;
                if (selectedKeyFrame >= 0)
                {
                    beginEdit();
                    m_draggingBone = true;
                }
            }
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                m_draggingBone = false;
            }
            if (m_draggingBone && selectedBone >= 0 && selectedBone < static_cast<int>(project.skeleton.bones.size()))
            {
                auto transform = Math::Decompose(project.skeleton.bones[selectedBone].localTransform);
                const Vec3 before = transform.position;
                const Vec3 posePosition = project.skeleton.bones[selectedBone].debugPosePosition;
                const float basis = (std::max)(0.001f, m_sceneRadius * 0.05f);
                const ImVec2 screen = Project(posePosition, origin, size);
                const ImVec2 xAxis = Project({ posePosition.x + basis, posePosition.y, posePosition.z }, origin, size);
                const ImVec2 yAxis = Project({ posePosition.x, posePosition.y + basis, posePosition.z }, origin, size);
                const ImVec2 sx{ xAxis.x - screen.x, xAxis.y - screen.y };
                const ImVec2 sy{ yAxis.x - screen.x, yAxis.y - screen.y };
                const float det = sx.x * sy.y - sy.x * sx.y;

                if (std::abs(det) > 0.0001f)
                {
                    const float a = (io.MouseDelta.x * sy.y - sy.x * io.MouseDelta.y) / det;
                    const float b = (sx.x * io.MouseDelta.y - io.MouseDelta.x * sx.y) / det;
                    transform.position.x += a * basis;
                    transform.position.y += b * basis;
                }
                else
                {
                    const float moveScale = m_sceneRadius / (std::max)(1.0f, (std::min)(size.x, size.y)) * 2.0f;
                    transform.position.x += io.MouseDelta.x * moveScale;
                    transform.position.y -= io.MouseDelta.y * moveScale;
                }

                const float maxStep = (std::max)(0.01f, m_sceneRadius * 0.02f);
                Vec3 step{
                    transform.position.x - before.x,
                    transform.position.y - before.y,
                    transform.position.z - before.z
                };
                step = ClampLength(step, maxStep);
                transform.position = {
                    before.x + step.x,
                    before.y + step.y,
                    before.z + step.z
                };

                const auto bindTransform = Math::Decompose(project.skeleton.bones[selectedBone].bindPose);
                const int parent = project.skeleton.bones[selectedBone].parentIndex;
                float parentBoneLength = m_sceneRadius * 0.20f;
                if (parent >= 0 && parent < static_cast<int>(project.skeleton.bones.size()))
                {
                    Vec3 bindOffset{
                        project.skeleton.bones[selectedBone].debugBindPosition.x - project.skeleton.bones[parent].debugBindPosition.x,
                        project.skeleton.bones[selectedBone].debugBindPosition.y - project.skeleton.bones[parent].debugBindPosition.y,
                        project.skeleton.bones[selectedBone].debugBindPosition.z - project.skeleton.bones[parent].debugBindPosition.z
                    };
                    parentBoneLength = (std::max)(parentBoneLength, Length(bindOffset));
                }

                const float maxOffsetFromBind = (std::max)(0.05f, parentBoneLength * 0.75f);
                Vec3 offsetFromBind{
                    transform.position.x - bindTransform.position.x,
                    transform.position.y - bindTransform.position.y,
                    transform.position.z - bindTransform.position.z
                };
                offsetFromBind = ClampLength(offsetFromBind, maxOffsetFromBind);
                transform.position = {
                    bindTransform.position.x + offsetFromBind.x,
                    bindTransform.position.y + offsetFromBind.y,
                    bindTransform.position.z + offsetFromBind.z
                };

                project.skeleton.bones[selectedBone].localTransform = Math::Compose(transform.position, transform.rotation, transform.scale);
                project.skeleton.UpdateGlobalTransforms();
                UpdateSelectedKey(project, selectedBone, selectedKeyFrame, fps, activeClip);
            }
        }
        else
        {
            draw->AddText({ origin.x + 12.0f, origin.y + 12.0f }, IM_COL32(80, 80, 80, 255), "Skeleton hidden: View > Show Skeleton");
        }

        ImGui::Dummy(size);
        ImGui::EndChild();
    }
}
