#pragma once
#include "UIElement.h"
#include <functional>
#include <string>

struct ID2D1Bitmap;

namespace Homec::Engine
{
    class HOMEC_ENGINE_API UISlider : public UIElement
    {
    public:
        UISlider() = default;
        ~UISlider() override = default;

        void SetRange(float minVal, float maxVal) { m_Min = minVal; m_Max = maxVal; }
        void SetValue(float val);
        float GetValue() const { return m_Value; }

        void SetLabel(const std::wstring& label) { m_Label = label; }
        void SetOnChange(std::function<void(float)> cb) { m_OnChange = std::move(cb); }

        // Colors
        void SetTrackColor(float r, float g, float b, float a = 1.0f)
        { m_TrackR = r; m_TrackG = g; m_TrackB = b; m_TrackA = a; }
        void SetFillColor(float r, float g, float b, float a = 1.0f)
        { m_FillR = r; m_FillG = g; m_FillB = b; m_FillA = a; }
        void SetThumbColor(float r, float g, float b, float a = 1.0f)
        { m_ThumbR = r; m_ThumbG = g; m_ThumbB = b; m_ThumbA = a; }
        void SetLabelColor(float r, float g, float b, float a = 1.0f)
        { m_LabelR = r; m_LabelG = g; m_LabelB = b; m_LabelA = a; }

        void SetDebugDraw(bool enabled) { m_DebugDraw = enabled; }
        void SetFontSize(float s) { m_FontSize = s; }

        void Update(float mouseX, float mouseY, bool lButtonDown) override;
        void Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui) override;

    private:
        float ValueToNorm() const;
        void  NormToValue(float norm);
        float GetTrackX() const;
        float GetTrackW() const;

        float m_Value = 0.5f;
        float m_Min   = 0.0f;
        float m_Max   = 1.0f;

        std::wstring m_Label;
        float m_FontSize = 14.0f;

        bool m_Dragging = false;
        bool m_DebugDraw = false;

        // Track colors
        float m_TrackR = 0.15f, m_TrackG = 0.12f, m_TrackB = 0.08f, m_TrackA = 0.8f;
        float m_FillR  = 0.75f, m_FillG  = 0.55f, m_FillB  = 0.15f, m_FillA  = 1.0f;
        float m_ThumbR = 0.95f, m_ThumbG = 0.85f, m_ThumbB = 0.45f, m_ThumbA = 1.0f;
        float m_LabelR = 0.85f, m_LabelG = 0.82f, m_LabelB = 0.70f, m_LabelA = 1.0f;

        std::function<void(float)> m_OnChange;
    };
}
