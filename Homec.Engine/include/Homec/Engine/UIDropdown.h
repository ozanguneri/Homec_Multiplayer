#pragma once
#include "UIElement.h"
#include <functional>
#include <string>
#include <vector>

namespace Homec::Engine
{
    class HOMEC_ENGINE_API UIDropdown : public UIElement
    {
    public:
        UIDropdown() = default;
        ~UIDropdown() override = default;

        void SetOptions(const std::vector<std::wstring>& options) { m_Options = options; }
        void SetSelectedIndex(int idx);
        int  GetSelectedIndex() const { return m_SelectedIndex; }
        const std::wstring& GetSelectedText() const;

        void SetLabel(const std::wstring& label) { m_Label = label; }
        void SetOnChange(std::function<void(int)> cb) { m_OnChange = std::move(cb); }

        void SetLabelColor(float r, float g, float b, float a = 1.0f)
        { m_LabelR = r; m_LabelG = g; m_LabelB = b; m_LabelA = a; }
        void SetBoxColor(float r, float g, float b, float a = 1.0f)
        { m_BoxR = r; m_BoxG = g; m_BoxB = b; m_BoxA = a; }
        void SetHighlightColor(float r, float g, float b, float a = 1.0f)
        { m_HlR = r; m_HlG = g; m_HlB = b; m_HlA = a; }

        void SetDebugDraw(bool enabled) { m_DebugDraw = enabled; }
        void SetFontSize(float s) { m_FontSize = s; }

        bool IsOpen() const { return m_Open; }

        void Update(float mouseX, float mouseY, bool lButtonDown) override;
        void Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui) override;

        // Draw the expanded dropdown list (call after all other elements)
        void DrawOverlay(Homec::Renderer::DX11Renderer* renderer, UISystem* ui);

    private:
        std::vector<std::wstring> m_Options;
        int  m_SelectedIndex = 0;
        bool m_Open     = false;
        bool m_WasDown  = false;
        int  m_HoverIdx = -1;
        bool m_DebugDraw = false;

        std::wstring m_Label;
        float m_FontSize = 14.0f;

        float m_LabelR = 0.85f, m_LabelG = 0.82f, m_LabelB = 0.70f, m_LabelA = 1.0f;
        float m_BoxR   = 0.12f, m_BoxG   = 0.10f, m_BoxB   = 0.07f, m_BoxA   = 0.9f;
        float m_HlR    = 0.40f, m_HlG    = 0.30f, m_HlB    = 0.10f, m_HlA    = 0.8f;

        std::function<void(int)> m_OnChange;

        static const std::wstring s_Empty;

        float GetBoxX() const { return m_X + m_W * 0.42f; }
        float GetBoxW() const { return m_W * 0.50f; }
        float GetItemH() const { return m_H; }
    };
}
