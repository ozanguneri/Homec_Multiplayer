#pragma once
#include "UIElement.h"
#include <functional>
#include <string>

struct ID2D1Bitmap;

namespace Homec::Engine
{
    enum class ButtonState { Normal, Hover, Pressed };

    class HOMEC_ENGINE_API UIButton : public UIElement
    {
    public:
        UIButton() = default;
        ~UIButton() override;

        void Initialize(Homec::Renderer::DX11Renderer* renderer,
                        const std::wstring& normalPath,
                        const std::wstring& hoverPath,
                        const std::wstring& pressedPath);

        void SetLabel(const std::wstring& text) { m_Label = text; }
        void SetOnClick(std::function<void()> callback) { m_OnClick = std::move(callback); }
        void SetLabelColor(float r, float g, float b, float a = 1.0f)
        {
            m_LabelR = r; m_LabelG = g; m_LabelB = b; m_LabelA = a;
        }
        void SetFontSize(float size) { m_FontSize = size; }
        void SetHitInset(float x, float y) { m_HitInsetX = x; m_HitInsetY = y; }

        // Debug: hit-area gorsellestirmesi
        void SetDebugDraw(bool enabled,
                          float nr, float ng, float nb, float na,
                          float hr, float hg, float hb, float ha,
                          float pr, float pg, float pb, float pa,
                          float br, float bg, float bb, float ba)
        {
            m_DebugDraw = enabled;
            m_DbgNR = nr; m_DbgNG = ng; m_DbgNB = nb; m_DbgNA = na;
            m_DbgHR = hr; m_DbgHG = hg; m_DbgHB = hb; m_DbgHA = ha;
            m_DbgPR = pr; m_DbgPG = pg; m_DbgPB = pb; m_DbgPA = pa;
            m_DbgBR = br; m_DbgBG = bg; m_DbgBB = bb; m_DbgBA = ba;
        }
        void SetDebugDrawArea(bool enabled,
                              float fr, float fg, float fb, float fa,
                              float br, float bg, float bb, float ba)
        {
            m_DebugDrawArea = enabled;
            m_DbgDAR = fr; m_DbgDAG = fg; m_DbgDAB = fb; m_DbgDAA = fa;
            m_DbgDARbr = br; m_DbgDAGbg = bg; m_DbgDABbb = bb; m_DbgDAAbba = ba;
        }

        ButtonState GetState() const { return m_State; }
        bool WasClicked() const { return m_Clicked; }

        void Update(float mouseX, float mouseY, bool lButtonDown) override;
        void Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui) override;

    private:
        ID2D1Bitmap*  m_NormalTex  = nullptr;
        ID2D1Bitmap*  m_HoverTex   = nullptr;
        ID2D1Bitmap*  m_PressedTex = nullptr;
        ButtonState   m_State      = ButtonState::Normal;
        bool          m_Clicked    = false;
        bool          m_WasDown    = false;
        std::wstring  m_Label;
        float         m_FontSize   = 18.0f;
        float         m_LabelR = 0.95f, m_LabelG = 0.90f, m_LabelB = 0.75f, m_LabelA = 1.0f;
        std::function<void()> m_OnClick;

        // Hit inset: hit alani cizim alanindan bagimsiz olarak kucultulur
        float m_HitInsetX = 0.0f;
        float m_HitInsetY = 0.0f;

        // Debug hit-area
        bool  m_DebugDraw = false;
        float m_DbgNR = 0.0f, m_DbgNG = 0.5f, m_DbgNB = 1.0f, m_DbgNA = 0.25f;
        float m_DbgHR = 0.0f, m_DbgHG = 1.0f, m_DbgHB = 0.4f, m_DbgHA = 0.40f;
        float m_DbgPR = 1.0f, m_DbgPG = 0.3f, m_DbgPB = 0.0f, m_DbgPA = 0.50f;
        float m_DbgBR = 0.0f, m_DbgBG = 0.6f, m_DbgBB = 1.0f, m_DbgBA = 1.00f;

        // Debug draw-area (cizim/texture alani - sari)
        bool  m_DebugDrawArea = false;
        float m_DbgDAR = 1.0f, m_DbgDAG = 0.8f, m_DbgDAB = 0.0f, m_DbgDAA = 0.12f;
        float m_DbgDARbr = 1.0f, m_DbgDAGbg = 0.8f, m_DbgDABbb = 0.0f, m_DbgDAAbba = 0.80f;
    };
}
