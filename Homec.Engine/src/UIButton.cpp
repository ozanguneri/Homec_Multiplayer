#include "Homec/Engine/UIButton.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <d2d1.h>

namespace Homec::Engine
{
    UIButton::~UIButton()
    {
        if (m_NormalTex)  { m_NormalTex->Release();  m_NormalTex  = nullptr; }
        if (m_HoverTex)   { m_HoverTex->Release();   m_HoverTex   = nullptr; }
        if (m_PressedTex) { m_PressedTex->Release(); m_PressedTex = nullptr; }
    }

    void UIButton::Initialize(Homec::Renderer::DX11Renderer* renderer,
                              const std::wstring& normalPath,
                              const std::wstring& hoverPath,
                              const std::wstring& pressedPath)
    {
        if (!renderer) return;
        m_NormalTex  = renderer->LoadBitmapUI(normalPath);
        m_HoverTex   = renderer->LoadBitmapUI(hoverPath);
        m_PressedTex = renderer->LoadBitmapUI(pressedPath);
    }

    void UIButton::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        m_Clicked = false;
        if (!m_Visible) return;

        // Hit inset ile kucultulmus alan: texture'dan bagimsiz tiklama bolgesi
        bool hover = (mouseX >= m_X + m_HitInsetX && mouseX <= m_X + m_W - m_HitInsetX &&
                      mouseY >= m_Y + m_HitInsetY && mouseY <= m_Y + m_H - m_HitInsetY);

        if (hover && lButtonDown)
            m_State = ButtonState::Pressed;
        else if (hover)
            m_State = ButtonState::Hover;
        else
            m_State = ButtonState::Normal;

        if (hover && lButtonDown && !m_WasDown)
        {
            m_Clicked = true;
            if (m_OnClick) m_OnClick();
        }
        m_WasDown = lButtonDown && hover;
    }

    void UIButton::Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui)
    {
        if (!renderer || !m_Visible) return;

        ID2D1Bitmap* tex = nullptr;
        switch (m_State)
        {
        case ButtonState::Pressed: tex = m_PressedTex; break;
        case ButtonState::Hover:   tex = m_HoverTex;   break;
        default:                   tex = m_NormalTex;   break;
        }

        if (tex)
            renderer->DrawBitmapUI(tex, m_X, m_Y, m_W, m_H);
        else
        {
            // Fallback: colored rectangle
            float bgR = (m_State == ButtonState::Hover)   ? 0.22f :
                        (m_State == ButtonState::Pressed) ? 0.30f : 0.12f;
            float bgG = (m_State == ButtonState::Hover)   ? 0.15f :
                        (m_State == ButtonState::Pressed) ? 0.20f : 0.08f;
            float bgB = (m_State == ButtonState::Hover)   ? 0.04f :
                        (m_State == ButtonState::Pressed) ? 0.06f : 0.02f;
            renderer->DrawFilledRectUI(m_X, m_Y, m_W, m_H, bgR, bgG, bgB, 0.95f);
            renderer->DrawRectUI(m_X, m_Y, m_W, m_H, 0.62f, 0.48f, 0.10f, 1.0f);
        }

        // Label centered
        if (ui && !m_Label.empty())
        {
            float textW = m_Label.size() * m_FontSize * 0.5f;
            float tx = m_X + (m_W - textW) * 0.5f;
            float ty = m_Y + (m_H - m_FontSize) * 0.5f;
            // Shadow
            ui->DrawTextElement(m_Label, tx + 1.0f, ty + 1.0f, m_FontSize,
                                0.0f, 0.0f, 0.0f, 0.6f);
            // Foreground
            ui->DrawTextElement(m_Label, tx, ty, m_FontSize,
                                m_LabelR, m_LabelG, m_LabelB, m_LabelA);
        }

        // Debug: once cizim alani (sari = texture siniri), sonra hit alani (mavi/yesil)
        if (renderer)
        {
            // 1) Cizim/texture alani - sari
            if (m_DebugDrawArea)
            {
                renderer->DrawFilledRectUI(m_X, m_Y, m_W, m_H,
                    m_DbgDAR, m_DbgDAG, m_DbgDAB, m_DbgDAA);
                renderer->DrawRectUI(m_X, m_Y, m_W, m_H,
                    m_DbgDARbr, m_DbgDAGbg, m_DbgDABbb, m_DbgDAAbba);
            }
            // 2) Hit alani - mavi/yesil/turuncu (hitInset uygulanmis gercek tiklama alani)
            if (m_DebugDraw)
            {
                float hx = m_X + m_HitInsetX;
                float hy = m_Y + m_HitInsetY;
                float hw = m_W - m_HitInsetX * 2.0f;
                float hh = m_H - m_HitInsetY * 2.0f;
                float fr, fg, fb, fa;
                switch (m_State)
                {
                case ButtonState::Hover:   fr = m_DbgHR; fg = m_DbgHG; fb = m_DbgHB; fa = m_DbgHA; break;
                case ButtonState::Pressed: fr = m_DbgPR; fg = m_DbgPG; fb = m_DbgPB; fa = m_DbgPA; break;
                default:                   fr = m_DbgNR; fg = m_DbgNG; fb = m_DbgNB; fa = m_DbgNA; break;
                }
                renderer->DrawFilledRectUI(hx, hy, hw, hh, fr, fg, fb, fa);
                renderer->DrawRectUI(hx, hy, hw, hh, m_DbgBR, m_DbgBG, m_DbgBB, m_DbgBA);
            }
        }
    }
}
