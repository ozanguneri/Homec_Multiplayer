#pragma once
#include "UIElement.h"
#include <functional>
#include <string>

namespace Homec::Engine
{
    class HOMEC_ENGINE_API UIToggle : public UIElement
    {
    public:
        UIToggle() = default;
        ~UIToggle() override = default;

        void SetChecked(bool val) { m_Checked = val; }
        bool IsChecked() const { return m_Checked; }

        void SetLabel(const std::wstring& label) { m_Label = label; }
        void SetOnChange(std::function<void(bool)> cb) { m_OnChange = std::move(cb); }

        void SetLabelColor(float r, float g, float b, float a = 1.0f)
        { m_LabelR = r; m_LabelG = g; m_LabelB = b; m_LabelA = a; }
        void SetOnColor(float r, float g, float b)
        { m_OnR = r; m_OnG = g; m_OnB = b; }
        void SetOffColor(float r, float g, float b)
        { m_OffR = r; m_OffG = g; m_OffB = b; }

        void SetDebugDraw(bool enabled) { m_DebugDraw = enabled; }
        void SetFontSize(float s) { m_FontSize = s; }

        void Update(float mouseX, float mouseY, bool lButtonDown) override;
        void Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui) override;

    private:
        bool m_Checked = false;
        bool m_WasDown = false;
        bool m_DebugDraw = false;
        std::wstring m_Label;
        float m_FontSize = 14.0f;

        float m_LabelR = 0.85f, m_LabelG = 0.82f, m_LabelB = 0.70f, m_LabelA = 1.0f;
        float m_OnR  = 0.30f, m_OnG  = 0.75f, m_OnB  = 0.30f;
        float m_OffR = 0.35f, m_OffG = 0.30f, m_OffB = 0.25f;

        std::function<void(bool)> m_OnChange;
    };
}
