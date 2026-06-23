#pragma once

#include "Effects/CharacterEffectPaintData.h"
#include "imgui.h"

#include <string>
#include <vector>

namespace Homec::Animation::Effects
{
    class CharacterEffectPaintPanel
    {
    public:
        CharacterEffectPaintPanel();
        void Draw(float deltaSeconds);

    private:
        enum class TransformMode
        {
            None,
            Move,
            Scale,
            Rotate
        };

        enum class TransformAxis
        {
            Free,
            X,
            Y,
            Z
        };

        enum class CanvasTool
        {
            Select,
            Paint
        };

        void DrawLibraryPanel();
        void DrawCanvasPanel();
        void DrawInspectorPanel();
        void DrawToolButton(const char* label, CanvasTool tool);
        void DrawTransformGrid(ImDrawList* draw, const ImVec2& origin, const ImVec2& size) const;
        void DrawTransformGizmo(ImDrawList* draw, const ImVec2& origin, const ImVec2& size) const;
        void DrawWeaponGuide(ImDrawList* draw, const ImVec2& origin, const ImVec2& size) const;
        void DrawPaintLayer(ImDrawList* draw, const EffectPaintLayer& layer, const ImVec2& origin, const ImVec2& size, bool selected) const;
        void DrawSphereParticle(ImDrawList* draw, const EffectPaintParticle& particle, const ImVec2& origin, const ImVec2& size, bool selected) const;
        void DrawRibbonStrip(ImDrawList* draw, const EffectPaintLayer& layer, const ImVec2& origin, const ImVec2& size, bool selected) const;
        void DrawBrushPreview(ImDrawList* draw, const ImVec2& mouse, const ImVec2& origin, const ImVec2& size) const;
        ImVec2 Project3D(EffectVec3 point, const ImVec2& origin, const ImVec2& size) const;
        float ProjectedRadius(float radius, EffectVec3 point, const ImVec2& size) const;
        EffectVec3 ScreenToPaintPlane(const ImVec2& mouse, const ImVec2& origin, const ImVec2& size) const;
        void BeginPaintStroke(const ImVec2& mouse, const ImVec2& origin, const ImVec2& size);
        void ContinuePaintStroke(const ImVec2& mouse, const ImVec2& origin, const ImVec2& size);
        void StampSphereParticles(EffectPaintLayer& layer, EffectVec3 position);
        void StampSphereParticles(EffectPaintLayer& layer, EffectVec3 position, EffectVec3 tangent);
        bool SelectLayerAtMouse(const ImVec2& mouse, const ImVec2& origin, const ImVec2& size);
        void HandleTransformShortcuts(const ImVec2& origin, const ImVec2& size);
        void ApplyMoveDelta(EffectVec3 delta);
        void ApplyScaleDelta(float scaleFactor);
        void ApplyRotateDelta(float angleRadians, TransformAxis axis);
        EffectVec3 SelectedLayerCenter() const;
        EffectVec3 AxisVector(TransformAxis axis) const;
        const char* TransformModeText() const;
        void AddLayer(EffectLayerPaintType type);
        void DuplicateSelectedLayer();
        void DeleteSelectedLayer();
        void ResetSelectedLayer();
        void NewEffect();
        void RefreshLibrary();
        void SaveEffect(bool saveAs);
        void LoadEffect(const std::string& path);

        std::string DefaultLibraryFolder() const;
        std::string DefaultEffectPath() const;

        CharacterEffectPaintConfig m_config;
        std::vector<CharacterEffectPaintSummary> m_library;
        std::string m_libraryFolder;
        std::string m_currentPath;
        std::string m_status;
        int m_selectedLibraryIndex = -1;
        int m_selectedLayerIndex = -1;
        EffectLayerPaintType m_activePaintType = EffectLayerPaintType::ParticleEmitter;
        int m_selectedBrushPreset = 0;
        CanvasTool m_canvasTool = CanvasTool::Select;
        bool m_isPainting = false;
        bool m_previewVisible = true;
        bool m_previewPlaying = false;
        float m_cameraYaw = 0.65f;
        float m_cameraPitch = 0.35f;
        float m_cameraDistance = 3.6f;
        ImVec2 m_cameraPan{ 0.0f, 0.0f };
        float m_paintDepth = 0.0f;
        TransformMode m_transformMode = TransformMode::None;
        TransformAxis m_transformAxis = TransformAxis::Free;
    };
}
