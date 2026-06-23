#include "TimelinePanel.h"
#include "Animation/AnimationSampler.h"
#include "Utils/MathConvert.h"
#include "imgui.h"

#include <algorithm>
#include <cmath>

namespace Homec::Animation::Editor
{
    namespace
    {
        int CurrentFrame(const EditorState& state)
        {
            return static_cast<int>(state.currentTime * state.fps + 0.5f) + 1;
        }

        void SetCurrentFrame(EditorState& state, int frame, AnimationClip* clip)
        {
            frame = (std::max)(state.timelineStartFrame, (std::min)(state.timelineEndFrame, frame));
            state.currentTime = static_cast<float>(frame - 1) / (std::max)(1.0f, state.fps);
            state.selectedKeyFrame = frame;
            if (clip)
            {
                AnimationSampler::ApplyPose(state.project.skeleton, AnimationSampler::Sample(state.project.skeleton, *clip, state.currentTime));
            }
        }

        void GenerateMarkers(EditorState& state)
        {
            state.markedFrames.clear();
            for (int frame = state.timelineStartFrame; frame <= state.timelineEndFrame; ++frame)
            {
                state.markedFrames.push_back(frame);
            }
        }

        void AddPoseKey(AnimationClip& clip, int boneIndex, float time, const Bone& bone)
        {
            BoneTrack* track = clip.FindTrack(boneIndex);
            if (!track)
            {
                clip.tracks.push_back({});
                track = &clip.tracks.back();
                track->boneIndex = boneIndex;
            }

            const auto transform = Math::Decompose(bone.localTransform);
            auto upsertVec = [time](std::vector<VectorKey>& keys, Vec3 value)
            {
                for (auto& key : keys)
                {
                    if (std::abs(key.time - time) < 0.0001f)
                    {
                        key.value = value;
                        return;
                    }
                }
                keys.push_back({ time, value });
            };
            auto upsertQuat = [time](std::vector<QuatKey>& keys, Quat value)
            {
                for (auto& key : keys)
                {
                    if (std::abs(key.time - time) < 0.0001f)
                    {
                        key.value = value;
                        return;
                    }
                }
                keys.push_back({ time, value });
            };
            upsertVec(track->positionKeys, transform.position);
            upsertQuat(track->rotationKeys, transform.rotation);
            upsertVec(track->scaleKeys, transform.scale);
            auto byTime = [](const auto& a, const auto& b) { return a.time < b.time; };
            std::sort(track->positionKeys.begin(), track->positionKeys.end(), byTime);
            std::sort(track->rotationKeys.begin(), track->rotationKeys.end(), byTime);
            std::sort(track->scaleKeys.begin(), track->scaleKeys.end(), byTime);
        }

        bool ClipHasKeyAtFrame(const AnimationClip* clip, int frame, float fps)
        {
            if (!clip)
            {
                return false;
            }

            const float time = static_cast<float>(frame - 1) / (std::max)(1.0f, fps);
            for (const BoneTrack& track : clip->tracks)
            {
                auto hasTime = [time](const auto& keys)
                {
                    return std::any_of(keys.begin(), keys.end(), [time](const auto& key)
                    {
                        return std::abs(key.time - time) < 0.0001f;
                    });
                };
                if (hasTime(track.positionKeys) || hasTime(track.rotationKeys) || hasTime(track.scaleKeys))
                {
                    return true;
                }
            }
            return false;
        }

        void MakePreviewAnimation(EditorState& state, AnimationClip* clip)
        {
            if (!clip || state.selectedBone < 0 || state.selectedBone >= static_cast<int>(state.project.skeleton.bones.size()))
            {
                state.logger.Warning("Preview animation needs an active clip and selected bone.");
                return;
            }
            if (state.markedFrames.empty())
            {
                GenerateMarkers(state);
            }

            BoneTrack* existing = clip->FindTrack(state.selectedBone);
            if (existing)
            {
                existing->positionKeys.clear();
                existing->rotationKeys.clear();
                existing->scaleKeys.clear();
            }

            const Bone& bone = state.project.skeleton.bones[state.selectedBone];
            const auto base = Math::Decompose(bone.localTransform);
            const float amplitude = 0.20f;
            for (size_t i = 0; i < state.markedFrames.size(); ++i)
            {
                const int frame = state.markedFrames[i];
                const float time = static_cast<float>(frame - 1) / (std::max)(1.0f, state.fps);
                const float phase = static_cast<float>(i % 4) / 3.0f;
                Vec3 pos = base.position;
                pos.y += std::sin(phase * 6.2831853f) * amplitude;

                BoneTrack* track = clip->FindTrack(state.selectedBone);
                if (!track)
                {
                    clip->tracks.push_back({});
                    track = &clip->tracks.back();
                    track->boneIndex = state.selectedBone;
                }
                track->positionKeys.push_back({ time, pos });
                track->rotationKeys.push_back({ time, base.rotation });
                track->scaleKeys.push_back({ time, base.scale });
            }

            state.currentTime = static_cast<float>(state.timelineStartFrame - 1) / state.fps;
            state.playing = true;
            state.logger.Info("Preview animation keys created on marked frames for " + bone.name);
        }
    }

    void DrawTimelinePanel(EditorState& state, const std::function<void()>& addKey, const std::function<void()>& deleteKey)
    {
        if (!state.project.clips.empty())
        {
            const char* preview = state.activeClip >= 0 ? state.project.clips[state.activeClip].name.c_str() : "None";
            if (ImGui::BeginCombo("Clip", preview))
            {
                for (int i = 0; i < static_cast<int>(state.project.clips.size()); ++i)
                {
                    if (ImGui::Selectable(state.project.clips[i].name.c_str(), state.activeClip == i))
                    {
                        state.activeClip = i;
                        state.currentTime = 0.0f;
                    }
                }
                ImGui::EndCombo();
            }
        }

        AnimationClip* clip = state.activeClip >= 0 && state.activeClip < static_cast<int>(state.project.clips.size()) ? &state.project.clips[state.activeClip] : nullptr;
        float duration = clip ? clip->durationSeconds : 1.0f;
        ImGui::DragFloat("FPS", &state.fps, 1.0f, 1.0f, 240.0f);
        ImGui::SameLine();
        if (ImGui::Button("New Clip") && !state.project.skeleton.bones.empty())
        {
            state.project.clips.push_back({});
            state.project.clips.back().name = "NewClip";
            state.activeClip = static_cast<int>(state.project.clips.size()) - 1;
            clip = &state.project.clips.back();
        }

        ImGui::SetNextItemWidth(90.0f);
        ImGui::InputInt("Start:", &state.timelineStartFrame);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0f);
        ImGui::InputInt("Stop:", &state.timelineEndFrame);
        ImGui::SameLine();
        if (ImGui::Button("Build Frames"))
        {
            state.timelineStartFrame = (std::max)(1, state.timelineStartFrame);
            state.timelineEndFrame = (std::max)(state.timelineStartFrame, state.timelineEndFrame);
            GenerateMarkers(state);
        }
        if (state.markedFrames.empty()
            || state.markedFrames.front() != state.timelineStartFrame
            || state.markedFrames.back() != state.timelineEndFrame
            || static_cast<int>(state.markedFrames.size()) != state.timelineEndFrame - state.timelineStartFrame + 1)
        {
            state.timelineStartFrame = (std::max)(1, state.timelineStartFrame);
            state.timelineEndFrame = (std::max)(state.timelineStartFrame, state.timelineEndFrame);
            GenerateMarkers(state);
        }

        if (clip)
        {
            clip->ticksPerSecond = state.fps;
            clip->durationSeconds = static_cast<float>((std::max)(1, state.timelineEndFrame - 1)) / (std::max)(1.0f, state.fps);
            ImGui::Text("Duration: %.2fs", clip->durationSeconds);
            duration = clip->durationSeconds;
        }
        int frame = CurrentFrame(state);
        ImGui::Text("Current Frame: %d", frame);

        if (ImGui::Button("Animation Preview")) { MakePreviewAnimation(state, clip); }
        ImGui::SameLine();
        ImGui::Checkbox("Mesh", &state.showMesh);
        ImGui::SameLine();
        if (ImGui::Button(state.playing ? "Pause" : "Play")) { state.playing = !state.playing; }
        ImGui::SameLine();
        if (ImGui::Button("Stop")) { state.playing = false; SetCurrentFrame(state, state.timelineStartFrame, clip); }
        ImGui::SameLine();
        if (ImGui::Button("Prev")) { SetCurrentFrame(state, frame - 1, clip); }
        ImGui::SameLine();
        if (ImGui::Button("Next")) { SetCurrentFrame(state, frame + 1, clip); }
        ImGui::SameLine();
        if (ImGui::Button("Add Keyframe")) { addKey(); }
        ImGui::SameLine();
        if (ImGui::Button("Delete Keyframe")) { deleteKey(); }

        if (ImGui::SliderInt("Timeline", &frame, state.timelineStartFrame, state.timelineEndFrame))
        {
            SetCurrentFrame(state, frame, clip);
        }

        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 size(ImGui::GetContentRegionAvail().x, 26.0f);
        draw->AddRectFilled(p, { p.x + size.x, p.y + size.y }, IM_COL32(35, 38, 44, 255));
        const int totalFrames = (std::max)(1, state.timelineEndFrame - state.timelineStartFrame);
        for (int markedFrame : state.markedFrames)
        {
            const float t = static_cast<float>(markedFrame - state.timelineStartFrame) / static_cast<float>(totalFrames);
            const float x = p.x + t * size.x;
            const bool selected = markedFrame == state.selectedKeyFrame;
            const bool hasKey = ClipHasKeyAtFrame(clip, markedFrame, state.fps);
            const ImU32 tickColor = selected ? IM_COL32(255, 80, 40, 255)
                : hasKey ? IM_COL32(255, 190, 70, 255)
                : IM_COL32(95, 120, 150, 160);
            const float tickHeight = hasKey || selected ? size.y - 4.0f : 9.0f;
            draw->AddLine({ x, p.y + size.y - tickHeight - 2.0f }, { x, p.y + size.y - 2.0f }, tickColor, selected ? 4.0f : hasKey ? 3.0f : 1.0f);
            if (selected)
            {
                draw->AddCircleFilled({ x, p.y + size.y * 0.5f }, 7.0f, IM_COL32(255, 80, 40, 255));
            }
            if (hasKey)
            {
                draw->AddCircleFilled({ x, p.y + 7.0f }, 4.0f, IM_COL32(255, 190, 70, 255));
            }
            ImGui::SetCursorScreenPos({ x - 6.0f, p.y });
            ImGui::PushID(markedFrame);
            ImGui::InvisibleButton("marker", { 12.0f, size.y });
            if (ImGui::IsItemClicked())
            {
                SetCurrentFrame(state, markedFrame, clip);
            }
            ImGui::PopID();
        }
        ImGui::Dummy(size);
    }
}
