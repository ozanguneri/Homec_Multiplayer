#include "HierarchyPanel.h"
#include "imgui.h"

namespace Homec::Animation::Editor
{
    namespace
    {
        void DrawBoneNode(EditorState& state, int boneIndex)
        {
            const Bone& bone = state.project.skeleton.bones[boneIndex];
            if (!bone.isArmatureNode)
            {
                return;
            }
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | (state.selectedBone == boneIndex ? ImGuiTreeNodeFlags_Selected : 0);
            if (bone.children.empty())
            {
                flags |= ImGuiTreeNodeFlags_Leaf;
            }
            const bool open = ImGui::TreeNodeEx(
                reinterpret_cast<void*>(static_cast<intptr_t>(boneIndex)),
                flags,
                "%s%s",
                bone.name.c_str(),
                bone.isSkinBone ? "" : " (armature)");
            if (ImGui::IsItemClicked())
            {
                state.selectedBone = boneIndex;
            }
            if (open)
            {
                for (int child : bone.children)
                {
                    DrawBoneNode(state, child);
                }
                ImGui::TreePop();
            }
        }
    }

    void DrawHierarchyPanel(EditorState& state)
    {
        if (ImGui::CollapsingHeader("Meshes", ImGuiTreeNodeFlags_DefaultOpen))
        {
            for (int i = 0; i < static_cast<int>(state.project.meshes.size()); ++i)
            {
                if (ImGui::Selectable(state.project.meshes[i].name.c_str(), state.selectedMesh == i))
                {
                    state.selectedMesh = i;
                }
            }
        }
        if (ImGui::CollapsingHeader("Armature", ImGuiTreeNodeFlags_DefaultOpen))
        {
            int skinBoneCount = 0;
            for (const Bone& bone : state.project.skeleton.bones)
            {
                if (bone.isSkinBone)
                {
                    ++skinBoneCount;
                }
            }
            ImGui::Text("Skin bones: %d", skinBoneCount);
            if (state.project.skeleton.rootBoneIndex >= 0)
            {
                DrawBoneNode(state, state.project.skeleton.rootBoneIndex);
            }
            else
            {
                ImGui::TextUnformatted("No skeleton/armature found.");
            }
        }
    }
}
