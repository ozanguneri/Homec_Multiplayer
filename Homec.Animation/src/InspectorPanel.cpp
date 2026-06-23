#include "InspectorPanel.h"
#include "Utils/MathConvert.h"
#include "imgui.h"

namespace Homec::Animation::Editor
{
    namespace
    {
        void DrawMatrix(const Matrix4& matrix)
        {
            for (int row = 0; row < 4; ++row)
            {
                ImGui::Text("%.3f %.3f %.3f %.3f", matrix.m[row * 4 + 0], matrix.m[row * 4 + 1], matrix.m[row * 4 + 2], matrix.m[row * 4 + 3]);
            }
        }
    }

    void DrawInspectorPanel(EditorState& state)
    {
        if (state.selectedMesh >= 0 && state.selectedMesh < static_cast<int>(state.project.meshes.size()))
        {
            const ModelMesh& mesh = state.project.meshes[state.selectedMesh];
            ImGui::Text("Mesh: %s", mesh.name.c_str());
            ImGui::Text("Vertices: %d", static_cast<int>(mesh.vertices.size()));
            ImGui::Text("Triangles: %d", static_cast<int>(mesh.indices.size() / 3));
            ImGui::Text("Skinning: %s", mesh.hasSkinning ? "yes" : "no");
            ImGui::Separator();
        }

        if (state.selectedBone >= 0 && state.selectedBone < static_cast<int>(state.project.skeleton.bones.size()))
        {
            Bone& bone = state.project.skeleton.bones[state.selectedBone];
            auto transform = Math::Decompose(bone.localTransform);
            ImGui::Text("Bone: %s", bone.name.c_str());
            ImGui::Text("Parent: %d", bone.parentIndex);
            bool changed = false;
            changed |= ImGui::DragFloat3("Position", &transform.position.x, 0.01f);
            changed |= ImGui::DragFloat4("Rotation", &transform.rotation.x, 0.01f);
            changed |= ImGui::DragFloat3("Scale", &transform.scale.x, 0.01f);
            if (changed)
            {
                bone.localTransform = Math::Compose(transform.position, transform.rotation, transform.scale);
                state.project.skeleton.UpdateGlobalTransforms();
            }

            ImGui::SeparatorText("Local Matrix");
            DrawMatrix(bone.localTransform);
            ImGui::SeparatorText("Global Matrix");
            DrawMatrix(bone.globalTransform);
        }
        else
        {
            ImGui::TextUnformatted("No bone selected.");
        }

        ImGui::SeparatorText("Import Settings");
        ImGui::DragFloat("Unit Scale", &state.importSettings.unitScale, 0.01f, 0.001f, 100.0f);
        ImGui::Checkbox("Convert To Left Handed", &state.importSettings.convertToLeftHanded);
        ImGui::Checkbox("Flip UVs", &state.importSettings.flipUVs);
        ImGui::Checkbox("Apply Pre Rotation", &state.importSettings.applyPreRotation);
        ImGui::DragFloat("Global Scale", &state.importSettings.globalScale, 0.01f, 0.001f, 100.0f);

        if (!state.project.missingTextures.empty())
        {
            ImGui::SeparatorText("Missing Textures");
            for (const std::string& texture : state.project.missingTextures)
            {
                ImGui::TextWrapped("%s", texture.c_str());
            }
        }
    }
}
