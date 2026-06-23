#include "Effects/CharacterEffectPaintPanel.h"

#include "Effects/CharacterEffectPaintSerializer.h"
#include "Utils/FileDialog.h"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace Homec::Animation::Effects
{
    namespace
    {
        constexpr std::array<const char*, 7> kWeaponTypes = {
            "Sword", "Axe", "Bow", "Staff", "Dagger", "Shield", "Custom"
        };

        constexpr std::array<EffectLayerPaintType, 6> kLayerTypes = {
            EffectLayerPaintType::ParticleEmitter,
            EffectLayerPaintType::Mesh,
            EffectLayerPaintType::Sprite,
            EffectLayerPaintType::Trail,
            EffectLayerPaintType::Glow,
            EffectLayerPaintType::AttachmentPoint
        };

        ImU32 ToImColor(EffectColor color, int alphaOverride = -1)
        {
            const int a = alphaOverride >= 0 ? alphaOverride : static_cast<int>(std::clamp(color.a, 0.0f, 1.0f) * 255.0f);
            return IM_COL32(
                static_cast<int>(std::clamp(color.r, 0.0f, 1.0f) * 255.0f),
                static_cast<int>(std::clamp(color.g, 0.0f, 1.0f) * 255.0f),
                static_cast<int>(std::clamp(color.b, 0.0f, 1.0f) * 255.0f),
                a);
        }

        bool InputTextString(const char* label, std::string& value, size_t capacity = 256)
        {
            std::vector<char> buffer((std::max)(capacity, value.size() + 1), '\0');
            strncpy_s(buffer.data(), buffer.size(), value.c_str(), _TRUNCATE);
            if (ImGui::InputText(label, buffer.data(), buffer.size()))
            {
                value = buffer.data();
                return true;
            }
            return false;
        }

        bool ComboString(const char* label, std::string& value, const std::array<const char*, 7>& options)
        {
            int current = 0;
            for (int i = 0; i < static_cast<int>(options.size()); ++i)
            {
                if (value == options[i])
                {
                    current = i;
                    break;
                }
            }

            if (ImGui::Combo(label, &current, options.data(), static_cast<int>(options.size())))
            {
                value = options[current];
                return true;
            }
            return false;
        }

        bool ComboLayerType(const char* label, EffectLayerPaintType& type)
        {
            const char* currentLabel = ToString(type);
            bool changed = false;
            if (ImGui::BeginCombo(label, currentLabel))
            {
                for (EffectLayerPaintType option : kLayerTypes)
                {
                    const bool selected = option == type;
                    if (ImGui::Selectable(ToString(option), selected))
                    {
                        type = option;
                        changed = true;
                    }
                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            return changed;
        }

        EffectVec2 CanvasToNormalized(const ImVec2& mouse, const ImVec2& origin, const ImVec2& size)
        {
            return {
                std::clamp((mouse.x - origin.x) / (std::max)(1.0f, size.x), 0.0f, 1.0f),
                std::clamp((mouse.y - origin.y) / (std::max)(1.0f, size.y), 0.0f, 1.0f)
            };
        }

        std::string SanitizeFileName(std::string value)
        {
            for (char& ch : value)
            {
                const bool valid = std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '-';
                if (!valid)
                    ch = '_';
            }
            return value.empty() ? "ManualCharacterEffect" : value;
        }

        float Distance(EffectVec3 a, EffectVec3 b)
        {
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            const float dz = a.z - b.z;
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        }

        EffectVec3 Lerp(EffectVec3 a, EffectVec3 b, float t)
        {
            return {
                a.x + (b.x - a.x) * t,
                a.y + (b.y - a.y) * t,
                a.z + (b.z - a.z) * t
            };
        }

        EffectVec3 Add(EffectVec3 a, EffectVec3 b)
        {
            return { a.x + b.x, a.y + b.y, a.z + b.z };
        }

        EffectVec3 Sub(EffectVec3 a, EffectVec3 b)
        {
            return { a.x - b.x, a.y - b.y, a.z - b.z };
        }

        EffectVec3 Mul(EffectVec3 value, float scalar)
        {
            return { value.x * scalar, value.y * scalar, value.z * scalar };
        }

        float Length(EffectVec3 value)
        {
            return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
        }

        EffectVec3 Normalize(EffectVec3 value)
        {
            const float length = Length(value);
            if (length <= 0.00001f)
                return { 1.0f, 0.0f, 0.0f };
            return { value.x / length, value.y / length, value.z / length };
        }

        EffectVec3 Cross(EffectVec3 a, EffectVec3 b)
        {
            return {
                a.y * b.z - a.z * b.y,
                a.z * b.x - a.x * b.z,
                a.x * b.y - a.y * b.x
            };
        }

        EffectVec3 RotateAroundAxis(EffectVec3 point, EffectVec3 center, EffectVec3 axis, float angle)
        {
            axis = Normalize(axis);
            const EffectVec3 p = Sub(point, center);
            const float c = std::cos(angle);
            const float s = std::sin(angle);
            const float dot = p.x * axis.x + p.y * axis.y + p.z * axis.z;
            const EffectVec3 cross = Cross(axis, p);
            return Add(center, {
                p.x * c + cross.x * s + axis.x * dot * (1.0f - c),
                p.y * c + cross.y * s + axis.y * dot * (1.0f - c),
                p.z * c + cross.z * s + axis.z * dot * (1.0f - c)
            });
        }

        float Distance2D(ImVec2 a, ImVec2 b)
        {
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            return std::sqrt(dx * dx + dy * dy);
        }

        float DistanceToSegment(ImVec2 point, ImVec2 a, ImVec2 b)
        {
            const float vx = b.x - a.x;
            const float vy = b.y - a.y;
            const float wx = point.x - a.x;
            const float wy = point.y - a.y;
            const float lenSq = vx * vx + vy * vy;
            if (lenSq <= 0.0001f)
                return Distance2D(point, a);

            const float t = std::clamp((wx * vx + wy * vy) / lenSq, 0.0f, 1.0f);
            return Distance2D(point, { a.x + vx * t, a.y + vy * t });
        }

        std::vector<ImVec2> SmoothPolyline(const std::vector<ImVec2>& points, int iterations)
        {
            if (points.size() < 3 || iterations <= 0)
                return points;

            std::vector<ImVec2> current = points;
            for (int iteration = 0; iteration < iterations; ++iteration)
            {
                std::vector<ImVec2> next;
                next.reserve(current.size() * 2);
                next.push_back(current.front());
                for (size_t i = 0; i + 1 < current.size(); ++i)
                {
                    const ImVec2 a = current[i];
                    const ImVec2 b = current[i + 1];
                    next.push_back({ a.x * 0.75f + b.x * 0.25f, a.y * 0.75f + b.y * 0.25f });
                    next.push_back({ a.x * 0.25f + b.x * 0.75f, a.y * 0.25f + b.y * 0.75f });
                }
                next.push_back(current.back());
                current = std::move(next);
            }
            return current;
        }
    }

    CharacterEffectPaintPanel::CharacterEffectPaintPanel()
        : m_config(CreateNeutralEffectConfig())
    {
        m_libraryFolder = DefaultLibraryFolder();
        RefreshLibrary();
    }

    void CharacterEffectPaintPanel::Draw(float)
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImVec2 origin = viewport->WorkPos;
        const ImVec2 work = viewport->WorkSize;
        const float libraryWidth = 310.0f;
        const float inspectorWidth = 390.0f;
        const float canvasWidth = (std::max)(380.0f, work.x - libraryWidth - inspectorWidth);
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;

        ImGui::SetNextWindowPos(origin, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ libraryWidth, work.y }, ImGuiCond_Always);
        ImGui::Begin("Effect Library", nullptr, flags);
        DrawLibraryPanel();
        ImGui::End();

        ImGui::SetNextWindowPos({ origin.x + libraryWidth, origin.y }, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ canvasWidth, work.y }, ImGuiCond_Always);
        ImGui::Begin("Weapon Effect Paint", nullptr, flags);
        DrawCanvasPanel();
        ImGui::End();

        ImGui::SetNextWindowPos({ origin.x + libraryWidth + canvasWidth, origin.y }, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ inspectorWidth, work.y }, ImGuiCond_Always);
        ImGui::Begin("Effect Inspector", nullptr, flags);
        DrawInspectorPanel();
        ImGui::End();
    }

    void CharacterEffectPaintPanel::DrawLibraryPanel()
    {
        ImGui::TextUnformatted("Manual effect configs");
        InputTextString("Folder", m_libraryFolder, 512);
        if (ImGui::Button("Reload"))
            RefreshLibrary();
        ImGui::SameLine();
        if (ImGui::Button("New"))
            NewEffect();
        ImGui::SameLine();
        if (ImGui::Button("Save"))
            SaveEffect(false);
        ImGui::SameLine();
        if (ImGui::Button("Save As"))
            SaveEffect(true);

        ImGui::Separator();
        ImGui::BeginChild("EffectList", { 0.0f, 260.0f }, true);
        for (int i = 0; i < static_cast<int>(m_library.size()); ++i)
        {
            const CharacterEffectPaintSummary& item = m_library[i];
            const bool selected = i == m_selectedLibraryIndex;
            std::string label = item.displayName.empty() ? item.effectName : item.displayName;
            label += " [" + item.weaponType + "]##effect_" + std::to_string(i);
            if (ImGui::Selectable(label.c_str(), selected))
                m_selectedLibraryIndex = i;
        }
        ImGui::EndChild();

        if (ImGui::Button("Load Selected") && m_selectedLibraryIndex >= 0 && m_selectedLibraryIndex < static_cast<int>(m_library.size()))
            LoadEffect(m_library[m_selectedLibraryIndex].filePath);

        ImGui::Separator();
        ImGui::TextWrapped("Current: %s", m_currentPath.empty() ? "(unsaved)" : m_currentPath.c_str());
        if (!m_status.empty())
            ImGui::TextWrapped("%s", m_status.c_str());
    }

    void CharacterEffectPaintPanel::DrawCanvasPanel()
    {
        DrawToolButton("Select", CanvasTool::Select);
        ImGui::SameLine();
        DrawToolButton("Paint", CanvasTool::Paint);
        ImGui::SameLine();
        if (ImGui::Button("Move (G)"))
        {
            m_transformMode = TransformMode::Move;
            m_transformAxis = TransformAxis::Free;
            m_canvasTool = CanvasTool::Select;
        }
        ImGui::SameLine();
        if (ImGui::Button("Scale (S)"))
        {
            m_transformMode = TransformMode::Scale;
            m_transformAxis = TransformAxis::Free;
            m_canvasTool = CanvasTool::Select;
        }
        ImGui::SameLine();
        if (ImGui::Button("Rotate (R)"))
        {
            m_transformMode = TransformMode::Rotate;
            m_transformAxis = TransformAxis::Free;
            m_canvasTool = CanvasTool::Select;
        }

        ImGui::Separator();
        ComboString("Weapon Type", m_config.weaponType, kWeaponTypes);
        ImGui::SameLine();
        ComboLayerType("Paint Type", m_activePaintType);
        ImGui::SameLine();
        if (ImGui::Button("Add Empty Layer"))
            AddLayer(m_activePaintType);

        const std::vector<EffectPaintBrushPreset>& brushes = GetDefaultSphereBrushPresets();
        if (!brushes.empty())
        {
            m_selectedBrushPreset = std::clamp(m_selectedBrushPreset, 0, static_cast<int>(brushes.size()) - 1);
            if (ImGui::BeginCombo("Sphere Brush Set", brushes[m_selectedBrushPreset].displayName.c_str()))
            {
                for (int i = 0; i < static_cast<int>(brushes.size()); ++i)
                {
                    const bool selected = i == m_selectedBrushPreset;
                    if (ImGui::Selectable(brushes[i].displayName.c_str(), selected))
                    {
                        m_selectedBrushPreset = i;
                        m_activePaintType = brushes[i].layerType;
                    }
                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
        }

        if (ImGui::Button(m_previewVisible ? "Hide Effect" : "Show Effect"))
            m_previewVisible = !m_previewVisible;
        ImGui::SameLine();
        if (ImGui::Button(m_previewPlaying ? "Pause Preview" : "Start Preview"))
            m_previewPlaying = !m_previewPlaying;
        ImGui::SameLine();
        if (ImGui::Button("Clear Preview"))
        {
            m_previewPlaying = false;
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset View"))
        {
            m_cameraYaw = 0.65f;
            m_cameraPitch = 0.35f;
            m_cameraDistance = 3.6f;
            m_cameraPan = { 0.0f, 0.0f };
        }

        ImGui::DragFloat("Paint Depth", &m_paintDepth, 0.01f, -1.5f, 1.5f, "%.2f");
        ImGui::SameLine();
        ImGui::Text("Mode: %s | %s",
                    m_canvasTool == CanvasTool::Paint ? "Paint" : "Select",
                    TransformModeText());

        ImGui::Separator();
        ImGui::BeginChild("EffectPaintCanvas", { 0.0f, 0.0f }, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        const ImVec2 canvasOrigin = ImGui::GetCursorScreenPos();
        const ImVec2 canvasSize = ImGui::GetContentRegionAvail();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(canvasOrigin, { canvasOrigin.x + canvasSize.x, canvasOrigin.y + canvasSize.y }, IM_COL32(24, 26, 30, 255));
        DrawTransformGrid(draw, canvasOrigin, canvasSize);
        DrawWeaponGuide(draw, canvasOrigin, canvasSize);

        if (m_previewVisible)
        {
            for (int i = 0; i < static_cast<int>(m_config.layers.size()); ++i)
                DrawPaintLayer(draw, m_config.layers[i], canvasOrigin, canvasSize, i == m_selectedLayerIndex);
        }
        DrawTransformGizmo(draw, canvasOrigin, canvasSize);

        const bool hovered = ImGui::IsWindowHovered();
        const ImGuiIO& io = ImGui::GetIO();
        HandleTransformShortcuts(canvasOrigin, canvasSize);
        if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Right))
        {
            m_cameraYaw += io.MouseDelta.x * 0.01f;
            m_cameraPitch = std::clamp(m_cameraPitch + io.MouseDelta.y * 0.01f, -1.25f, 1.25f);
        }
        if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
        {
            m_cameraPan.x += io.MouseDelta.x;
            m_cameraPan.y += io.MouseDelta.y;
        }
        if (hovered && io.MouseWheel != 0.0f)
        {
            const float zoomFactor = io.MouseWheel > 0.0f ? 0.82f : 1.22f;
            m_cameraDistance = std::clamp(m_cameraDistance * zoomFactor, 0.22f, 12.0f);
        }
        if (hovered && m_transformMode != TransformMode::None && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        {
            if (m_transformMode == TransformMode::Move)
            {
                if (m_transformAxis == TransformAxis::Free)
                {
                    const EffectVec3 previous = ScreenToPaintPlane({ io.MousePos.x - io.MouseDelta.x, io.MousePos.y - io.MouseDelta.y }, canvasOrigin, canvasSize);
                    const EffectVec3 current = ScreenToPaintPlane(io.MousePos, canvasOrigin, canvasSize);
                    ApplyMoveDelta(Sub(current, previous));
                }
                else
                {
                    const EffectVec3 axis = AxisVector(m_transformAxis);
                    const ImVec2 center = Project3D(SelectedLayerCenter(), canvasOrigin, canvasSize);
                    const ImVec2 end = Project3D(Add(SelectedLayerCenter(), axis), canvasOrigin, canvasSize);
                    ImVec2 screenAxis{ end.x - center.x, end.y - center.y };
                    const float len = std::sqrt(screenAxis.x * screenAxis.x + screenAxis.y * screenAxis.y);
                    if (len > 0.001f)
                    {
                        screenAxis.x /= len;
                        screenAxis.y /= len;
                        const float projected = io.MouseDelta.x * screenAxis.x + io.MouseDelta.y * screenAxis.y;
                        const float worldAmount = projected / (std::max)(1.0f, len);
                        ApplyMoveDelta(Mul(axis, worldAmount));
                    }
                }
            }
            else if (m_transformMode == TransformMode::Scale)
            {
                ApplyScaleDelta((std::max)(0.02f, 1.0f + (io.MouseDelta.x - io.MouseDelta.y) * 0.006f));
            }
            else if (m_transformMode == TransformMode::Rotate)
            {
                const float angle = (io.MouseDelta.x - io.MouseDelta.y) * 0.012f;
                ApplyRotateDelta(angle, m_transformAxis);
            }
        }
        else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            if (m_canvasTool == CanvasTool::Paint)
                BeginPaintStroke(io.MousePos, canvasOrigin, canvasSize);
            else
                SelectLayerAtMouse(io.MousePos, canvasOrigin, canvasSize);
        }
        if (m_canvasTool == CanvasTool::Paint && m_isPainting && ImGui::IsMouseDown(ImGuiMouseButton_Left))
            ContinuePaintStroke(io.MousePos, canvasOrigin, canvasSize);
        if (m_isPainting && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            m_isPainting = false;
        if (hovered && !m_isPainting)
            DrawBrushPreview(draw, io.MousePos, canvasOrigin, canvasSize);

        ImGui::EndChild();
    }

    void CharacterEffectPaintPanel::DrawInspectorPanel()
    {
        InputTextString("Effect Name", m_config.effectName);
        InputTextString("Display Name", m_config.displayName);
        InputTextString("Category", m_config.category);
        InputTextString("Target Character", m_config.targetCharacter);
        InputTextString("Attach Bone", m_config.attachBoneName);
        InputTextString("Attach Socket", m_config.attachSocketName);
        ImGui::DragFloat3("Local Position", &m_config.localPosition.x, 0.01f);
        ImGui::DragFloat3("Local Rotation", &m_config.localRotation.x, 0.1f);
        ImGui::DragFloat3("Local Scale", &m_config.localScale.x, 0.01f, 0.0f, 100.0f);
        ImGui::Checkbox("Enabled", &m_config.enabled);
        ImGui::Checkbox("Visible", &m_config.visible);
        ImGui::Checkbox("Follow Character", &m_config.followCharacter);
        ImGui::Checkbox("Use Local Space", &m_config.useLocalSpace);
        ImGui::Checkbox("Use World Space", &m_config.useWorldSpace);

        ImGui::SeparatorText("Paint Layers");
        if (ImGui::Button("Duplicate") && m_selectedLayerIndex >= 0)
            DuplicateSelectedLayer();
        ImGui::SameLine();
        if (ImGui::Button("Delete") && m_selectedLayerIndex >= 0)
            DeleteSelectedLayer();
        ImGui::SameLine();
        if (ImGui::Button("Reset") && m_selectedLayerIndex >= 0)
            ResetSelectedLayer();

        ImGui::BeginChild("LayerList", { 0.0f, 140.0f }, true);
        for (int i = 0; i < static_cast<int>(m_config.layers.size()); ++i)
        {
            const EffectPaintLayer& layer = m_config.layers[i];
            std::string label = layer.layerName + " (" + ToString(layer.layerType) + ")##layer_" + std::to_string(i);
            if (ImGui::Selectable(label.c_str(), i == m_selectedLayerIndex))
                m_selectedLayerIndex = i;
        }
        ImGui::EndChild();

        if (m_selectedLayerIndex < 0 || m_selectedLayerIndex >= static_cast<int>(m_config.layers.size()))
        {
            ImGui::TextUnformatted("No layer selected.");
            return;
        }

        EffectPaintLayer& layer = m_config.layers[m_selectedLayerIndex];
        InputTextString("Layer Name", layer.layerName);
        ComboLayerType("Layer Type", layer.layerType);
        ImGui::Checkbox("Layer Enabled", &layer.enabled);
        ImGui::Checkbox("Layer Visible", &layer.visible);
        InputTextString("Layer Attach Bone", layer.attachBoneName);
        ImGui::DragFloat3("Layer Position", &layer.localPosition.x, 0.01f);
        ImGui::DragFloat3("Layer Rotation", &layer.localRotation.x, 0.1f);
        ImGui::DragFloat3("Layer Scale", &layer.localScale.x, 0.01f, 0.0f, 100.0f);
        ImGui::ColorEdit4("Color", &layer.color.r);
        ImGui::DragFloat("Brush Width", &layer.brushWidth, 0.25f, 1.0f, 80.0f);
        ImGui::DragFloat("Brush Depth", &layer.brushDepth, 0.01f, -1.5f, 1.5f, "%.2f");
        ImGui::Checkbox("Ribbon Strip", &layer.ribbonEnabled);
        ImGui::DragFloat("Ribbon Width", &layer.ribbonWidth, 0.005f, 0.0f, 2.0f, "%.3f");
        ImGui::DragFloat("Ribbon Core Width", &layer.ribbonCoreWidth, 0.005f, 0.0f, 2.0f, "%.3f");
        ImGui::ColorEdit4("Ribbon Color", &layer.ribbonColor.r);
        ImGui::ColorEdit4("Ribbon Core", &layer.ribbonCoreColor.r);
        InputTextString("Texture", layer.texture, 512);
        InputTextString("Material", layer.material, 512);
        InputTextString("Mesh", layer.mesh, 512);
        InputTextString("Blend Mode", layer.blendMode);
        ImGui::Checkbox("Depth Test", &layer.depthTest);
        ImGui::Checkbox("Depth Write", &layer.depthWrite);
        ImGui::DragInt("Sorting Order", &layer.sortingOrder, 1.0f);

        if (layer.layerType == EffectLayerPaintType::ParticleEmitter)
        {
            ImGui::SeparatorText("Particle Manual Values");
            ImGui::Text("Sphere Particles: %d", static_cast<int>(layer.particles.size()));
            ImGui::DragInt("Max Particles", &layer.maxParticles, 1.0f, 0, 100000);
            ImGui::DragFloat("Spawn Rate", &layer.spawnRate, 0.1f, 0.0f, 100000.0f);
            ImGui::DragInt("Burst Count", &layer.burstCount, 1.0f, 0, 100000);
            ImGui::DragFloat("Lifetime", &layer.particleLifetime, 0.01f, 0.0f, 1000.0f);
            ImGui::DragFloat("Start Size", &layer.startSize, 0.01f, 0.0f, 1000.0f);
            ImGui::DragFloat("End Size", &layer.endSize, 0.01f, 0.0f, 1000.0f);
            ImGui::DragFloat3("Velocity", &layer.velocity.x, 0.01f);
            ImGui::DragFloat3("Random Velocity", &layer.randomVelocity.x, 0.01f);
            ImGui::DragFloat("Gravity", &layer.gravity, 0.01f);
            ImGui::DragFloat("Drag", &layer.drag, 0.01f);
            ImGui::Checkbox("Noise Enabled", &layer.noiseEnabled);
            ImGui::DragFloat("Turbulence Strength", &layer.turbulenceStrength, 0.01f);
            ImGui::DragFloat("Turbulence Frequency", &layer.turbulenceFrequency, 0.01f);
            ImGui::DragFloat("Rotation", &layer.rotation, 0.1f);
            ImGui::DragFloat("Rotation Speed", &layer.rotationSpeed, 0.1f);
            ImGui::Checkbox("Scale Over Time", &layer.scaleOverTimeEnabled);
            ImGui::Checkbox("Color Over Time", &layer.colorOverTimeEnabled);
            ImGui::Checkbox("Alpha Over Time", &layer.alphaOverTimeEnabled);
            ImGui::Checkbox("Looping", &layer.looping);
            ImGui::Checkbox("Play On Start", &layer.playOnStart);
            ImGui::Checkbox("Start Paused", &layer.startPaused);
        }
        else if (layer.layerType == EffectLayerPaintType::Trail)
        {
            ImGui::SeparatorText("Trail Manual Values");
            ImGui::Checkbox("Emit Enabled", &layer.emitEnabled);
            ImGui::Checkbox("Emit On Attack Only", &layer.emitOnAttackOnly);
            ImGui::Checkbox("Manual Emit", &layer.manualEmit);
            ImGui::DragFloat("Trail Duration", &layer.trailDuration, 0.01f, 0.0f, 1000.0f);
        }
        else if (layer.layerType == EffectLayerPaintType::Mesh)
        {
            ImGui::SeparatorText("Mesh Manual Values");
            ImGui::Checkbox("Animation Enabled", &layer.meshAnimationEnabled);
            ImGui::DragFloat("Rotation Speed", &layer.rotationSpeed, 0.1f);
            ImGui::Checkbox("Scale Pulse", &layer.scalePulseEnabled);
            ImGui::Checkbox("UV Scroll", &layer.uvScrollEnabled);
            ImGui::DragFloat2("UV Scroll Speed", &layer.uvScrollSpeed.x, 0.01f);
        }
        else if (layer.layerType == EffectLayerPaintType::Glow)
        {
            ImGui::SeparatorText("Light / Glow Manual Values");
            ImGui::Checkbox("Light Enabled", &layer.lightEnabled);
            ImGui::DragFloat("Intensity", &layer.lightIntensity, 0.01f, 0.0f, 100000.0f);
            ImGui::DragFloat("Range", &layer.lightRange, 0.01f, 0.0f, 100000.0f);
            ImGui::Checkbox("Flicker Enabled", &layer.flickerEnabled);
            ImGui::DragFloat("Flicker Speed", &layer.flickerSpeed, 0.01f);
            ImGui::DragFloat("Flicker Amount", &layer.flickerAmount, 0.01f);
        }

        ImGui::Text("Stroke Points: %d", static_cast<int>(layer.paintPoints3D.size()));
        ImGui::Text("Sphere Stamps: %d", static_cast<int>(layer.particles.size()));
    }

    void CharacterEffectPaintPanel::DrawToolButton(const char* label, CanvasTool tool)
    {
        const bool active = m_canvasTool == tool;
        if (active)
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.30f, 0.43f, 0.68f, 1.0f));

        if (ImGui::Button(label, { 82.0f, 28.0f }))
        {
            m_canvasTool = tool;
            m_transformMode = TransformMode::None;
            m_transformAxis = TransformAxis::Free;
            m_isPainting = false;
        }

        if (active)
            ImGui::PopStyleColor();
    }

    void CharacterEffectPaintPanel::DrawWeaponGuide(ImDrawList* draw, const ImVec2& origin, const ImVec2& size) const
    {
        const ImU32 guide = IM_COL32(105, 115, 130, 255);
        const ImU32 muted = IM_COL32(64, 70, 82, 255);

        if (m_config.weaponType == "Bow")
        {
            draw->AddBezierCubic(Project3D({ 0.18f, 0.86f, 0.02f }, origin, size),
                                 Project3D({ -0.16f, 0.62f, 0.04f }, origin, size),
                                 Project3D({ -0.18f, 0.25f, 0.02f }, origin, size),
                                 Project3D({ -0.02f, 0.03f, 0.00f }, origin, size),
                                 guide, 4.0f);
            draw->AddBezierCubic(Project3D({ -0.02f, -0.03f, 0.00f }, origin, size),
                                 Project3D({ -0.18f, -0.25f, -0.02f }, origin, size),
                                 Project3D({ -0.12f, -0.62f, -0.04f }, origin, size),
                                 Project3D({ 0.15f, -0.86f, -0.02f }, origin, size),
                                 guide, 4.0f);
            draw->AddLine(Project3D({ 0.18f, 0.86f, 0.02f }, origin, size),
                          Project3D({ -0.02f, 0.03f, 0.00f }, origin, size), muted, 1.5f);
            draw->AddLine(Project3D({ -0.02f, -0.03f, 0.00f }, origin, size),
                          Project3D({ 0.15f, -0.86f, -0.02f }, origin, size), muted, 1.5f);
            draw->AddLine(Project3D({ -0.04f, -0.13f, 0.0f }, origin, size),
                          Project3D({ 0.05f, 0.13f, 0.0f }, origin, size), muted, 6.0f);
            return;
        }

        if (m_config.weaponType == "Shield")
        {
            ImVec2 previous{};
            ImVec2 first{};
            for (int i = 0; i <= 64; ++i)
            {
                const float a = static_cast<float>(i) / 64.0f * 6.2831853f;
                const EffectVec3 p{ std::cos(a) * 0.55f, std::sin(a) * 0.70f, 0.0f };
                const ImVec2 projected = Project3D(p, origin, size);
                if (i == 0)
                    first = projected;
                else
                    draw->AddLine(previous, projected, guide, 3.0f);
                previous = projected;
            }
            draw->AddCircle(Project3D({ 0.0f, 0.0f, 0.02f }, origin, size), 12.0f, muted, 24, 2.0f);
            return;
        }

        draw->AddLine(Project3D({ -0.72f, 0.0f, 0.0f }, origin, size),
                      Project3D({ 0.78f, 0.0f, 0.0f }, origin, size), guide, 5.0f);
        draw->AddLine(Project3D({ 0.78f, 0.0f, 0.0f }, origin, size),
                      Project3D({ 0.58f, -0.08f, 0.0f }, origin, size), guide, 3.0f);
        draw->AddLine(Project3D({ 0.78f, 0.0f, 0.0f }, origin, size),
                      Project3D({ 0.58f, 0.08f, 0.0f }, origin, size), guide, 3.0f);
        draw->AddLine(Project3D({ -0.78f, -0.24f, 0.0f }, origin, size),
                      Project3D({ -0.78f, 0.24f, 0.0f }, origin, size), muted, 5.0f);
        draw->AddLine(Project3D({ -0.80f, 0.0f, 0.0f }, origin, size),
                      Project3D({ -1.12f, 0.0f, 0.0f }, origin, size), muted, 8.0f);
    }

    void CharacterEffectPaintPanel::DrawTransformGrid(ImDrawList* draw, const ImVec2& origin, const ImVec2& size) const
    {
        const ImU32 gridColor = IM_COL32(52, 58, 68, 120);
        const ImU32 centerColor = IM_COL32(80, 88, 104, 170);
        for (int i = -10; i <= 10; ++i)
        {
            const float v = static_cast<float>(i) * 0.2f;
            const ImU32 color = i == 0 ? centerColor : gridColor;
            draw->AddLine(Project3D({ -2.0f, 0.0f, v }, origin, size),
                          Project3D({ 2.0f, 0.0f, v }, origin, size), color, i == 0 ? 1.8f : 1.0f);
            draw->AddLine(Project3D({ v, 0.0f, -2.0f }, origin, size),
                          Project3D({ v, 0.0f, 2.0f }, origin, size), color, i == 0 ? 1.8f : 1.0f);
        }
    }

    void CharacterEffectPaintPanel::DrawTransformGizmo(ImDrawList* draw, const ImVec2& origin, const ImVec2& size) const
    {
        if (m_selectedLayerIndex < 0 || m_selectedLayerIndex >= static_cast<int>(m_config.layers.size()))
            return;
        if (m_config.layers[m_selectedLayerIndex].paintPoints3D.empty() && m_config.layers[m_selectedLayerIndex].particles.empty())
            return;

        const EffectVec3 center3D = SelectedLayerCenter();
        const ImVec2 center = Project3D(center3D, origin, size);
        const struct AxisDraw
        {
            TransformAxis axis;
            EffectVec3 vector;
            ImU32 color;
            const char* label;
        } axes[] = {
            { TransformAxis::X, { 0.38f, 0.0f, 0.0f }, IM_COL32(235, 80, 80, 235), "X" },
            { TransformAxis::Y, { 0.0f, 0.38f, 0.0f }, IM_COL32(80, 220, 110, 235), "Y" },
            { TransformAxis::Z, { 0.0f, 0.0f, 0.38f }, IM_COL32(90, 150, 255, 235), "Z" }
        };

        draw->AddCircleFilled(center, 4.0f, IM_COL32(255, 255, 255, 230), 18);
        for (const AxisDraw& item : axes)
        {
            const bool active = m_transformAxis == item.axis;
            const ImVec2 end = Project3D(Add(center3D, item.vector), origin, size);
            draw->AddLine(center, end, item.color, active ? 4.0f : 2.5f);
            const ImVec2 dir{ end.x - center.x, end.y - center.y };
            const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
            if (len > 0.001f)
            {
                const ImVec2 n{ dir.x / len, dir.y / len };
                const ImVec2 left{ -n.y, n.x };
                draw->AddTriangleFilled(
                    end,
                    { end.x - n.x * 12.0f + left.x * 5.0f, end.y - n.y * 12.0f + left.y * 5.0f },
                    { end.x - n.x * 12.0f - left.x * 5.0f, end.y - n.y * 12.0f - left.y * 5.0f },
                    item.color);
            }
            draw->AddText({ end.x + 5.0f, end.y - 5.0f }, item.color, item.label);
        }

        if (m_transformMode == TransformMode::Scale)
        {
            draw->AddCircle(center, 34.0f, IM_COL32(255, 230, 120, 220), 48, 2.0f);
            draw->AddCircle(center, 48.0f, IM_COL32(255, 230, 120, 120), 48, 1.0f);
        }
        else if (m_transformMode == TransformMode::Rotate)
        {
            draw->AddCircle(center, 40.0f, IM_COL32(130, 200, 255, 220), 64, 2.0f);
            draw->AddCircle(center, 58.0f, IM_COL32(130, 200, 255, 110), 64, 1.0f);
        }
    }

    void CharacterEffectPaintPanel::DrawPaintLayer(ImDrawList* draw, const EffectPaintLayer& layer, const ImVec2& origin, const ImVec2& size, bool selected) const
    {
        if (!layer.visible || (layer.paintPoints3D.empty() && layer.particles.empty()))
            return;

        DrawRibbonStrip(draw, layer, origin, size, selected);

        for (const EffectPaintParticle& particle : layer.particles)
            DrawSphereParticle(draw, particle, origin, size, selected);

        std::vector<ImVec2> points;
        points.reserve(layer.paintPoints3D.size());
        for (EffectVec3 point : layer.paintPoints3D)
            points.push_back(Project3D(point, origin, size));

        const ImU32 color = ToImColor(layer.color, layer.enabled ? -1 : 110);
        if (points.size() == 1 && !layer.ribbonEnabled)
        {
            draw->AddCircleFilled(points[0], layer.brushWidth * 0.5f, color, 18);
        }
        else if (!layer.ribbonEnabled)
        {
            draw->AddPolyline(points.data(), static_cast<int>(points.size()), color, ImDrawFlags_None, layer.brushWidth);
        }

        if (selected)
        {
            for (const ImVec2& point : points)
                draw->AddCircle(point, 4.0f, IM_COL32(255, 255, 255, 220), 12, 1.5f);
        }
    }

    void CharacterEffectPaintPanel::DrawRibbonStrip(ImDrawList* draw, const EffectPaintLayer& layer, const ImVec2& origin, const ImVec2& size, bool selected) const
    {
        if (!layer.ribbonEnabled || layer.paintPoints3D.size() < 2)
            return;

        std::vector<ImVec2> points;
        points.reserve(layer.paintPoints3D.size());
        for (EffectVec3 point : layer.paintPoints3D)
            points.push_back(Project3D(point, origin, size));
        points = SmoothPolyline(points, 2);

        const float avgDepthScale = (std::min)(size.x, size.y) * 0.58f / (std::max)(0.25f, m_cameraDistance);
        const float outerWidth = (std::max)(1.0f, layer.ribbonWidth * avgDepthScale);
        const float coreWidth = (std::max)(1.0f, layer.ribbonCoreWidth * avgDepthScale);

        draw->AddPolyline(points.data(), static_cast<int>(points.size()), ToImColor(layer.ribbonColor, 28), ImDrawFlags_None, outerWidth * 3.20f);
        draw->AddPolyline(points.data(), static_cast<int>(points.size()), ToImColor(layer.ribbonColor, 48), ImDrawFlags_None, outerWidth * 2.20f);
        draw->AddPolyline(points.data(), static_cast<int>(points.size()), ToImColor(layer.ribbonColor, 92), ImDrawFlags_None, outerWidth * 1.45f);
        draw->AddPolyline(points.data(), static_cast<int>(points.size()), ToImColor(layer.ribbonColor), ImDrawFlags_None, outerWidth);
        draw->AddPolyline(points.data(), static_cast<int>(points.size()), ToImColor(layer.ribbonCoreColor), ImDrawFlags_None, coreWidth);
        if (selected)
            draw->AddPolyline(points.data(), static_cast<int>(points.size()), IM_COL32(255, 255, 255, 140), ImDrawFlags_None, 1.5f);
    }

    void CharacterEffectPaintPanel::DrawBrushPreview(ImDrawList* draw, const ImVec2& mouse, const ImVec2& origin, const ImVec2& size) const
    {
        const std::vector<EffectPaintBrushPreset>& brushes = GetDefaultSphereBrushPresets();
        if (brushes.empty())
            return;

        const EffectPaintBrushPreset& brush = brushes[std::clamp(m_selectedBrushPreset, 0, static_cast<int>(brushes.size()) - 1)];
        const EffectVec3 p = ScreenToPaintPlane(mouse, origin, size);
        const float radius = (std::max)(1.0f, ProjectedRadius(brush.radius, p, size));
        if (brush.solidParticles)
        {
            draw->AddCircleFilled(mouse, radius, ToImColor(brush.color), 36);
            return;
        }
        draw->AddCircleFilled(mouse, radius * 2.4f, ToImColor(brush.color, 42), 36);
        draw->AddCircle(mouse, radius, ToImColor(brush.coreColor, 220), 36, 1.5f);
        draw->AddCircle(mouse, radius * brush.coreRadiusScale, IM_COL32(255, 245, 255, 220), 24, 1.0f);
    }

    void CharacterEffectPaintPanel::DrawSphereParticle(ImDrawList* draw, const EffectPaintParticle& particle, const ImVec2& origin, const ImVec2& size, bool selected) const
    {
        if (!particle.enabled)
            return;

        const ImVec2 center = Project3D(particle.position, origin, size);
        const float radius = (std::max)(1.0f, ProjectedRadius(particle.radius, particle.position, size));
        EffectColor color = particle.color;
        color.a *= particle.alpha;

        if (particle.solid)
        {
            draw->AddCircleFilled(center, radius, ToImColor(color), 32);
            return;
        }

        draw->AddCircleFilled(center, radius * 2.6f, ToImColor(color, static_cast<int>(std::clamp(color.a * 0.18f, 0.0f, 1.0f) * 255.0f)), 32);
        draw->AddCircleFilled(center, radius * 1.45f, ToImColor(color, static_cast<int>(std::clamp(color.a * 0.42f, 0.0f, 1.0f) * 255.0f)), 32);
        draw->AddCircleFilled(center, radius, ToImColor(color), 32);
        draw->AddCircleFilled({ center.x - radius * 0.28f, center.y - radius * 0.28f }, radius * 0.32f, IM_COL32(255, 235, 255, 210), 18);
        if (selected)
            draw->AddCircle(center, radius + 2.0f, IM_COL32(255, 255, 255, 180), 24, 1.0f);
    }

    ImVec2 CharacterEffectPaintPanel::Project3D(EffectVec3 point, const ImVec2& origin, const ImVec2& size) const
    {
        const float cy = std::cos(m_cameraYaw);
        const float sy = std::sin(m_cameraYaw);
        const float cp = std::cos(m_cameraPitch);
        const float sp = std::sin(m_cameraPitch);

        const float x1 = point.x * cy - point.z * sy;
        const float z1 = point.x * sy + point.z * cy;
        const float y1 = point.y * cp - z1 * sp;
        const float z2 = point.y * sp + z1 * cp;
        const float depth = (std::max)(0.25f, m_cameraDistance + z2);
        const float scale = (std::min)(size.x, size.y) * 0.58f / depth;
        return {
            origin.x + size.x * 0.5f + x1 * scale + m_cameraPan.x,
            origin.y + size.y * 0.52f - y1 * scale + m_cameraPan.y
        };
    }

    float CharacterEffectPaintPanel::ProjectedRadius(float radius, EffectVec3 point, const ImVec2& size) const
    {
        const float cy = std::cos(m_cameraYaw);
        const float sy = std::sin(m_cameraYaw);
        const float cp = std::cos(m_cameraPitch);
        const float sp = std::sin(m_cameraPitch);
        const float z1 = point.x * sy + point.z * cy;
        const float z2 = point.y * sp + z1 * cp;
        const float depth = (std::max)(0.25f, m_cameraDistance + z2);
        return radius * (std::min)(size.x, size.y) * 0.58f / depth;
    }

    EffectVec3 CharacterEffectPaintPanel::ScreenToPaintPlane(const ImVec2& mouse, const ImVec2& origin, const ImVec2& size) const
    {
        const float k = (std::min)(size.x, size.y) * 0.58f;
        const float sx = (mouse.x - (origin.x + size.x * 0.5f + m_cameraPan.x)) / (std::max)(0.001f, k);
        const float syScreen = ((origin.y + size.y * 0.52f + m_cameraPan.y) - mouse.y) / (std::max)(0.001f, k);

        const float cy = std::cos(m_cameraYaw);
        const float sy = std::sin(m_cameraYaw);
        const float cp = std::cos(m_cameraPitch);
        const float sp = std::sin(m_cameraPitch);

        // Intersect the mouse ray with the stable editor grid plane (world Y = Paint Depth).
        // This keeps straight strokes straight in world space instead of drifting with camera depth.
        const float denominator = syScreen * cp + sp;
        if (std::abs(denominator) <= 0.0001f)
        {
            const float fallbackDepth = (std::max)(0.25f, m_cameraDistance);
            const float fallbackX = sx * fallbackDepth;
            const float fallbackZ = syScreen * fallbackDepth;
            return {
                fallbackX * cy + fallbackZ * sy,
                m_paintDepth,
                -fallbackX * sy + fallbackZ * cy
            };
        }

        const float q = (m_paintDepth + m_cameraDistance * sp) / denominator;
        const float viewX = sx * q;
        const float viewY = syScreen * q;
        const float viewZ = q - m_cameraDistance;

        const float yawSpaceZ = -viewY * sp + viewZ * cp;
        return {
            viewX * cy + yawSpaceZ * sy,
            m_paintDepth,
            -viewX * sy + yawSpaceZ * cy
        };
    }

    void CharacterEffectPaintPanel::BeginPaintStroke(const ImVec2& mouse, const ImVec2& origin, const ImVec2& size)
    {
        AddLayer(m_activePaintType);
        m_isPainting = true;
        ContinuePaintStroke(mouse, origin, size);
    }

    void CharacterEffectPaintPanel::ContinuePaintStroke(const ImVec2& mouse, const ImVec2& origin, const ImVec2& size)
    {
        if (m_selectedLayerIndex < 0 || m_selectedLayerIndex >= static_cast<int>(m_config.layers.size()))
            return;

        EffectPaintLayer& layer = m_config.layers[m_selectedLayerIndex];
        layer.brushDepth = m_paintDepth;
        const EffectVec2 next = CanvasToNormalized(mouse, origin, size);
        const EffectVec3 next3D = ScreenToPaintPlane(mouse, origin, size);
        if (!layer.paintPoints3D.empty())
        {
            const EffectVec3 last = layer.paintPoints3D.back();
            const float dx = next3D.x - last.x;
            const float dy = next3D.y - last.y;
            const float dz = next3D.z - last.z;
            if ((dx * dx + dy * dy + dz * dz) < 0.00001f)
                return;

            const std::vector<EffectPaintBrushPreset>& brushes = GetDefaultSphereBrushPresets();
            const float spacing = brushes.empty() ? 0.05f : brushes[std::clamp(m_selectedBrushPreset, 0, static_cast<int>(brushes.size()) - 1)].spacing;
            const float length = Distance(last, next3D);
            const int stepCount = (std::max)(1, static_cast<int>(length / (std::max)(0.001f, spacing)));
            const EffectVec3 tangent = Normalize(Sub(next3D, last));
            for (int i = 1; i <= stepCount; ++i)
                StampSphereParticles(layer, Lerp(last, next3D, static_cast<float>(i) / static_cast<float>(stepCount)), tangent);
        }
        else
        {
            StampSphereParticles(layer, next3D);
        }
        layer.paintPoints.push_back(next);
        layer.paintPoints3D.push_back(next3D);
    }

    void CharacterEffectPaintPanel::StampSphereParticles(EffectPaintLayer& layer, EffectVec3 position)
    {
        StampSphereParticles(layer, position, { 1.0f, 0.0f, 0.0f });
    }

    void CharacterEffectPaintPanel::StampSphereParticles(EffectPaintLayer& layer, EffectVec3 position, EffectVec3 tangent)
    {
        const std::vector<EffectPaintBrushPreset>& brushes = GetDefaultSphereBrushPresets();
        if (brushes.empty())
            return;

        const EffectPaintBrushPreset& brush = brushes[std::clamp(m_selectedBrushPreset, 0, static_cast<int>(brushes.size()) - 1)];
        layer.layerType = brush.layerType;
        layer.brushWidth = brush.radius * 220.0f;
        layer.color = brush.color;
        layer.ribbonEnabled = !brush.solidParticles;
        layer.ribbonWidth = brush.radius * 1.95f;
        layer.ribbonCoreWidth = brush.radius * 0.48f;
        layer.ribbonColor = brush.color;
        layer.ribbonColor.a = (std::max)(layer.ribbonColor.a, 0.56f);
        layer.ribbonCoreColor = brush.coreColor;
        layer.maxParticles = static_cast<int>(layer.particles.size()) + (brush.createCoreParticles ? 2 : 1);

        EffectPaintParticle outer;
        outer.position = position;
        outer.radius = brush.radius;
        outer.color = brush.color;
        outer.alpha = brush.color.a;
        outer.solid = brush.solidParticles;
        layer.particles.push_back(outer);

        if (brush.createCoreParticles)
        {
            EffectPaintParticle core;
            core.position = position;
            core.radius = brush.radius * brush.coreRadiusScale;
            core.color = brush.coreColor;
            core.alpha = brush.coreColor.a;
            layer.particles.push_back(core);
        }

        if (brush.satelliteCount > 0)
        {
            const EffectVec3 forward = Normalize({ tangent.x, 0.0f, tangent.z });
            EffectVec3 side = Normalize(Cross({ 0.0f, 1.0f, 0.0f }, forward));
            if (Length(side) <= 0.0001f)
                side = { 1.0f, 0.0f, 0.0f };
            for (int i = 0; i < brush.satelliteCount; ++i)
            {
                const float t = static_cast<float>(i) / static_cast<float>((std::max)(1, brush.satelliteCount - 1));
                const float angle = t * 6.2831853f;
                const float spread = brush.satelliteSpread * (0.35f + 0.65f * t);
                EffectPaintParticle satellite;
                satellite.position = Add(Add(position, Mul(side, std::cos(angle) * spread)),
                                         Mul(forward, (t - 0.5f) * brush.satelliteSpread * 0.35f));
                satellite.position.y = position.y;
                satellite.radius = brush.radius * brush.satelliteRadiusScale * (0.75f + 0.35f * t);
                satellite.color = brush.coreColor;
                satellite.alpha = brush.coreColor.a * brush.satelliteAlphaScale;
                satellite.color.a = satellite.alpha;
                satellite.solid = true;
                layer.particles.push_back(satellite);
            }
        }
    }

    bool CharacterEffectPaintPanel::SelectLayerAtMouse(const ImVec2& mouse, const ImVec2& origin, const ImVec2& size)
    {
        int bestLayer = -1;
        float bestDistance = 18.0f;

        for (int layerIndex = static_cast<int>(m_config.layers.size()) - 1; layerIndex >= 0; --layerIndex)
        {
            const EffectPaintLayer& layer = m_config.layers[layerIndex];
            if (!layer.visible)
                continue;

            for (const EffectPaintParticle& particle : layer.particles)
            {
                if (!particle.enabled)
                    continue;

                const ImVec2 center = Project3D(particle.position, origin, size);
                const float radius = ProjectedRadius(particle.radius, particle.position, size);
                const float distance = (std::max)(0.0f, Distance2D(mouse, center) - radius);
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    bestLayer = layerIndex;
                }
            }

            if (layer.paintPoints3D.size() == 1)
            {
                const float distance = Distance2D(mouse, Project3D(layer.paintPoints3D.front(), origin, size));
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    bestLayer = layerIndex;
                }
            }
            else
            {
                for (size_t i = 1; i < layer.paintPoints3D.size(); ++i)
                {
                    const ImVec2 a = Project3D(layer.paintPoints3D[i - 1], origin, size);
                    const ImVec2 b = Project3D(layer.paintPoints3D[i], origin, size);
                    const float distance = DistanceToSegment(mouse, a, b);
                    if (distance < bestDistance)
                    {
                        bestDistance = distance;
                        bestLayer = layerIndex;
                    }
                }
            }
        }

        if (bestLayer >= 0)
        {
            m_selectedLayerIndex = bestLayer;
            return true;
        }

        return false;
    }

    void CharacterEffectPaintPanel::HandleTransformShortcuts(const ImVec2&, const ImVec2&)
    {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.WantTextInput)
            return;

        if (ImGui::IsKeyPressed(ImGuiKey_G))
        {
            m_transformMode = TransformMode::Move;
            m_transformAxis = TransformAxis::Free;
            m_canvasTool = CanvasTool::Select;
            m_isPainting = false;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_S))
        {
            m_transformMode = TransformMode::Scale;
            m_transformAxis = TransformAxis::Free;
            m_canvasTool = CanvasTool::Select;
            m_isPainting = false;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_R))
        {
            m_transformMode = TransformMode::Rotate;
            m_transformAxis = TransformAxis::Free;
            m_canvasTool = CanvasTool::Select;
            m_isPainting = false;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_X))
            m_transformAxis = TransformAxis::X;
        if (ImGui::IsKeyPressed(ImGuiKey_Y))
            m_transformAxis = TransformAxis::Y;
        if (ImGui::IsKeyPressed(ImGuiKey_Z))
            m_transformAxis = TransformAxis::Z;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_Enter))
        {
            m_transformMode = TransformMode::None;
            m_transformAxis = TransformAxis::Free;
        }
    }

    void CharacterEffectPaintPanel::ApplyMoveDelta(EffectVec3 delta)
    {
        if (m_selectedLayerIndex < 0 || m_selectedLayerIndex >= static_cast<int>(m_config.layers.size()))
            return;

        EffectPaintLayer& layer = m_config.layers[m_selectedLayerIndex];
        layer.localPosition = Add(layer.localPosition, delta);
        for (EffectVec3& point : layer.paintPoints3D)
            point = Add(point, delta);
        for (EffectPaintParticle& particle : layer.particles)
            particle.position = Add(particle.position, delta);
    }

    void CharacterEffectPaintPanel::ApplyScaleDelta(float scaleFactor)
    {
        if (m_selectedLayerIndex < 0 || m_selectedLayerIndex >= static_cast<int>(m_config.layers.size()))
            return;

        EffectPaintLayer& layer = m_config.layers[m_selectedLayerIndex];
        const EffectVec3 center = SelectedLayerCenter();
        auto scalePoint = [center, scaleFactor](EffectVec3 point)
        {
            return Add(center, Mul(Sub(point, center), scaleFactor));
        };

        layer.localScale = Mul(layer.localScale, scaleFactor);
        for (EffectVec3& point : layer.paintPoints3D)
            point = scalePoint(point);
        for (EffectPaintParticle& particle : layer.particles)
        {
            particle.position = scalePoint(particle.position);
            particle.radius = (std::max)(0.001f, particle.radius * scaleFactor);
        }
        layer.ribbonWidth = (std::max)(0.0f, layer.ribbonWidth * scaleFactor);
        layer.ribbonCoreWidth = (std::max)(0.0f, layer.ribbonCoreWidth * scaleFactor);
    }

    void CharacterEffectPaintPanel::ApplyRotateDelta(float angleRadians, TransformAxis axis)
    {
        if (m_selectedLayerIndex < 0 || m_selectedLayerIndex >= static_cast<int>(m_config.layers.size()))
            return;

        EffectPaintLayer& layer = m_config.layers[m_selectedLayerIndex];
        const EffectVec3 center = SelectedLayerCenter();
        EffectVec3 axisVector = AxisVector(axis);
        if (axis == TransformAxis::Free)
            axisVector = { 0.0f, 0.0f, 1.0f };

        for (EffectVec3& point : layer.paintPoints3D)
            point = RotateAroundAxis(point, center, axisVector, angleRadians);
        for (EffectPaintParticle& particle : layer.particles)
            particle.position = RotateAroundAxis(particle.position, center, axisVector, angleRadians);

        const float degrees = angleRadians * 57.2957795f;
        switch (axis)
        {
        case TransformAxis::X:
            layer.localRotation.x += degrees;
            break;
        case TransformAxis::Y:
            layer.localRotation.y += degrees;
            break;
        case TransformAxis::Z:
        case TransformAxis::Free:
        default:
            layer.localRotation.z += degrees;
            break;
        }
    }

    EffectVec3 CharacterEffectPaintPanel::SelectedLayerCenter() const
    {
        if (m_selectedLayerIndex < 0 || m_selectedLayerIndex >= static_cast<int>(m_config.layers.size()))
            return {};

        const EffectPaintLayer& layer = m_config.layers[m_selectedLayerIndex];
        EffectVec3 sum{};
        int count = 0;
        for (EffectVec3 point : layer.paintPoints3D)
        {
            sum = Add(sum, point);
            ++count;
        }
        for (const EffectPaintParticle& particle : layer.particles)
        {
            sum = Add(sum, particle.position);
            ++count;
        }
        if (count <= 0)
            return layer.localPosition;
        return Mul(sum, 1.0f / static_cast<float>(count));
    }

    EffectVec3 CharacterEffectPaintPanel::AxisVector(TransformAxis axis) const
    {
        switch (axis)
        {
        case TransformAxis::X: return { 1.0f, 0.0f, 0.0f };
        case TransformAxis::Y: return { 0.0f, 1.0f, 0.0f };
        case TransformAxis::Z: return { 0.0f, 0.0f, 1.0f };
        case TransformAxis::Free:
        default: return {};
        }
    }

    const char* CharacterEffectPaintPanel::TransformModeText() const
    {
        const char* mode = "Paint";
        if (m_transformMode == TransformMode::Move)
            mode = "Move";
        else if (m_transformMode == TransformMode::Scale)
            mode = "Scale";
        else if (m_transformMode == TransformMode::Rotate)
            mode = "Rotate";

        const char* axis = "";
        if (m_transformAxis == TransformAxis::X)
            axis = " X";
        else if (m_transformAxis == TransformAxis::Y)
            axis = " Y";
        else if (m_transformAxis == TransformAxis::Z)
            axis = " Z";

        static char buffer[32]{};
        snprintf(buffer, sizeof(buffer), "%s%s", mode, axis);
        return buffer;
    }

    void CharacterEffectPaintPanel::AddLayer(EffectLayerPaintType type)
    {
        m_config.layers.push_back(CreateNeutralLayer(type, static_cast<int>(m_config.layers.size()) + 1));
        EffectPaintLayer& layer = m_config.layers.back();
        const std::vector<EffectPaintBrushPreset>& brushes = GetDefaultSphereBrushPresets();
        if (!brushes.empty())
        {
            const EffectPaintBrushPreset& brush = brushes[std::clamp(m_selectedBrushPreset, 0, static_cast<int>(brushes.size()) - 1)];
            layer.layerType = brush.layerType;
            layer.color = brush.color;
            layer.brushWidth = brush.radius * 220.0f;
            layer.ribbonEnabled = !brush.solidParticles;
            layer.ribbonWidth = brush.radius * 1.95f;
            layer.ribbonCoreWidth = brush.radius * 0.48f;
            layer.ribbonColor = brush.color;
            layer.ribbonColor.a = (std::max)(layer.ribbonColor.a, 0.56f);
            layer.ribbonCoreColor = brush.coreColor;
        }
        else
        {
            layer.color = {};
        }
        m_selectedLayerIndex = static_cast<int>(m_config.layers.size()) - 1;
    }

    void CharacterEffectPaintPanel::DuplicateSelectedLayer()
    {
        if (m_selectedLayerIndex < 0 || m_selectedLayerIndex >= static_cast<int>(m_config.layers.size()))
            return;
        EffectPaintLayer copy = m_config.layers[m_selectedLayerIndex];
        copy.layerName += "_Copy";
        m_config.layers.push_back(std::move(copy));
        m_selectedLayerIndex = static_cast<int>(m_config.layers.size()) - 1;
    }

    void CharacterEffectPaintPanel::DeleteSelectedLayer()
    {
        if (m_selectedLayerIndex < 0 || m_selectedLayerIndex >= static_cast<int>(m_config.layers.size()))
            return;
        m_config.layers.erase(m_config.layers.begin() + m_selectedLayerIndex);
        m_selectedLayerIndex = m_config.layers.empty() ? -1 : (std::min)(m_selectedLayerIndex, static_cast<int>(m_config.layers.size()) - 1);
    }

    void CharacterEffectPaintPanel::ResetSelectedLayer()
    {
        if (m_selectedLayerIndex < 0 || m_selectedLayerIndex >= static_cast<int>(m_config.layers.size()))
            return;
        const EffectLayerPaintType type = m_config.layers[m_selectedLayerIndex].layerType;
        m_config.layers[m_selectedLayerIndex] = CreateNeutralLayer(type, m_selectedLayerIndex + 1);
    }

    void CharacterEffectPaintPanel::NewEffect()
    {
        m_config = CreateNeutralEffectConfig();
        m_currentPath.clear();
        m_selectedLayerIndex = -1;
        m_status = "New neutral effect created.";
    }

    void CharacterEffectPaintPanel::RefreshLibrary()
    {
        m_library = ListCharacterEffectPaintConfigs(m_libraryFolder);
        if (m_selectedLibraryIndex >= static_cast<int>(m_library.size()))
            m_selectedLibraryIndex = -1;
    }

    void CharacterEffectPaintPanel::SaveEffect(bool saveAs)
    {
        std::string path = m_currentPath;
        if (saveAs || path.empty())
        {
            path = Utils::SaveFileDialog(
                L"Character effect\0*.effect.json\0JSON\0*.json\0All files\0*.*\0",
                L"json",
                DefaultEffectPath());
        }
        if (path.empty())
            return;

        std::string error;
        if (SaveCharacterEffectPaintConfig(m_config, path, &error))
        {
            m_currentPath = path;
            m_status = "Saved: " + path;
            RefreshLibrary();
        }
        else
        {
            m_status = "Save failed: " + error;
        }
    }

    void CharacterEffectPaintPanel::LoadEffect(const std::string& path)
    {
        CharacterEffectPaintConfig loaded;
        std::string error;
        if (LoadCharacterEffectPaintConfig(path, loaded, &error))
        {
            m_config = std::move(loaded);
            m_currentPath = path;
            m_selectedLayerIndex = m_config.layers.empty() ? -1 : 0;
            m_status = "Loaded: " + path;
        }
        else
        {
            m_status = "Load failed: " + error;
        }
    }

    std::string CharacterEffectPaintPanel::DefaultLibraryFolder() const
    {
        const std::filesystem::path filePath(__FILE__);
        return (filePath.parent_path().parent_path().parent_path().parent_path() /
                "Homec.Renderer" / "assets" / "CharacterEffects").string();
    }

    std::string CharacterEffectPaintPanel::DefaultEffectPath() const
    {
        return (std::filesystem::path(m_libraryFolder) /
                (SanitizeFileName(m_config.effectName) + ".effect.json")).string();
    }
}
