#pragma once
#include "Export.h"
#include <string>

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;

    class HOMEC_ENGINE_API UIElement
    {
    public:
        virtual ~UIElement() = default;

        virtual void Update(float mouseX, float mouseY, bool lButtonDown) = 0;
        virtual void Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui) = 0;

        void SetPosition(float x, float y) { m_X = x; m_Y = y; }
        void SetSize(float w, float h)     { m_W = w; m_H = h; }
        void SetVisible(bool v)            { m_Visible = v; }
        bool IsVisible() const             { return m_Visible; }

        float GetX() const { return m_X; }
        float GetY() const { return m_Y; }
        float GetW() const { return m_W; }
        float GetH() const { return m_H; }

        bool HitTest(float mx, float my) const
        {
            return mx >= m_X && mx <= m_X + m_W &&
                   my >= m_Y && my <= m_Y + m_H;
        }

    protected:
        float m_X = 0.0f, m_Y = 0.0f;
        float m_W = 0.0f, m_H = 0.0f;
        bool  m_Visible = true;
    };
}
