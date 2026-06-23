#include "Homec/Engine/DisconnectDialog.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/Input.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <Windows.h>
#include <filesystem>

namespace Homec::Engine
{
    void DisconnectDialog::Initialize(Renderer::DX11Renderer* renderer, UISystem* ui, int vw, int vh)
    {
        m_Renderer  = renderer;
        m_UI        = ui;
        m_ViewportW = vw;
        m_ViewportH = vh;

        // Load background image from assets
        if (renderer)
        {
            std::filesystem::path bgPath =
                std::filesystem::path(renderer->GetAssetsPath()) / L"Textures" / L"UI" / L"PANELS" / L"disconnected.png";
            m_BgBitmap = renderer->LoadBitmapUI(bgPath.wstring());
        }
    }

    DisconnectDialog::~DisconnectDialog()
    {
        if (m_BgBitmap)
        {
            reinterpret_cast<ID2D1Bitmap*>(m_BgBitmap)->Release();
            m_BgBitmap = nullptr;
        }
    }

    void DisconnectDialog::Show(const std::wstring& message)
    {
        m_Message        = message;
        m_Confirmed      = false;
        m_Visible        = true;
        m_LButtonWasDown = false;

        m_PanelW = 500.0f; m_PanelH = 260.0f;
        m_PanelX = (m_ViewportW - m_PanelW) * 0.5f;
        m_PanelY = (m_ViewportH - m_PanelH) * 0.5f;

        m_BtnW = 160.0f; m_BtnH = 42.0f;
        m_BtnX = m_PanelX + (m_PanelW - m_BtnW) * 0.5f;
        m_BtnY = m_PanelY + m_PanelH - m_BtnH - 22.0f;
    }

    void DisconnectDialog::Hide() { m_Visible = false; m_Confirmed = false; }

    void DisconnectDialog::Update()
    {
        if (!m_Visible) return;

        // Refresh cursor position directly — avoids stale Input::MouseScreenX/Y
        HWND hwnd = Input::OwnerWindow;
        if (hwnd)
        {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            m_MouseX = static_cast<float>(pt.x);
            m_MouseY = static_cast<float>(pt.y);
        }

        // Don't register clicks if the game window lost focus
        if (hwnd && GetForegroundWindow() != hwnd)
        {
            m_LButtonWasDown = false;
            return;
        }

        bool lDown   = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        bool clicked = !m_LButtonWasDown && lDown;
        m_LButtonWasDown = lDown;
        if (clicked && IsMouseOverButton())
        {
            m_Confirmed = true;
            m_Visible   = false;
        }
    }

    bool DisconnectDialog::IsMouseOverButton() const
    {
        return m_MouseX >= m_BtnX && m_MouseX <= m_BtnX + m_BtnW
            && m_MouseY >= m_BtnY && m_MouseY <= m_BtnY + m_BtnH;
    }

    void DisconnectDialog::Draw()
    {
        if (!m_Visible || !m_Renderer) return;
        // Full-screen dark overlay
        m_Renderer->DrawFilledRectUI(0.0f, 0.0f,
            static_cast<float>(m_ViewportW), static_cast<float>(m_ViewportH),
            0.0f, 0.0f, 0.0f, 0.65f);
        DrawPanel();
        DrawConfirmButton(IsMouseOverButton());
    }

    void DisconnectDialog::DrawPanel()
    {
        const float brd = 3.0f;
        // Outer gold border
        m_Renderer->DrawFilledRectUI(m_PanelX - brd, m_PanelY - brd,
            m_PanelW + brd * 2.0f, m_PanelH + brd * 2.0f,
            0.62f, 0.48f, 0.10f, 1.0f);

        // Background image — fallback to dark fill if load failed
        if (m_BgBitmap)
            m_Renderer->DrawBitmapUI(reinterpret_cast<ID2D1Bitmap*>(m_BgBitmap),
                m_PanelX, m_PanelY, m_PanelW, m_PanelH, 1.0f);
        else
            m_Renderer->DrawFilledRectUI(m_PanelX, m_PanelY, m_PanelW, m_PanelH,
                0.07f, 0.04f, 0.01f, 0.97f);

        // Inner gold hairline border
        m_Renderer->DrawRectUI(m_PanelX + 6.0f, m_PanelY + 6.0f,
            m_PanelW - 12.0f, m_PanelH - 12.0f,
            0.55f, 0.40f, 0.08f, 0.80f);

        // Corner gold square decorations
        const float cs = 8.0f;
        float cxArr[4] = { m_PanelX + 6.0f,             m_PanelX + m_PanelW - 6.0f,
                            m_PanelX + 6.0f,             m_PanelX + m_PanelW - 6.0f };
        float cyArr[4] = { m_PanelY + 6.0f,             m_PanelY + 6.0f,
                            m_PanelY + m_PanelH - 6.0f, m_PanelY + m_PanelH - 6.0f };
        for (int i = 0; i < 4; i++)
            m_Renderer->DrawFilledRectUI(cxArr[i] - cs * 0.5f, cyArr[i] - cs * 0.5f,
                cs, cs, 0.70f, 0.55f, 0.15f, 1.0f);

        // Message text — slightly darker shadow first, then light text
        if (m_UI)
        {
            m_UI->DrawTextElement(m_Message,
                m_PanelX + 31.0f, m_PanelY + 71.0f,
                19.0f, 0.0f, 0.0f, 0.0f, 0.6f);   // shadow
            m_UI->DrawTextElement(m_Message,
                m_PanelX + 30.0f, m_PanelY + 70.0f,
                19.0f, 0.95f, 0.90f, 0.75f, 1.0f); // foreground
        }
    }

    void DisconnectDialog::DrawConfirmButton(bool hovered)
    {
        float bgR = hovered ? 0.22f : 0.12f;
        float bgG = hovered ? 0.15f : 0.08f;
        float bgB = hovered ? 0.04f : 0.02f;
        m_Renderer->DrawFilledRectUI(m_BtnX, m_BtnY, m_BtnW, m_BtnH,
            bgR, bgG, bgB, 0.95f);
        float bR = hovered ? 0.85f : 0.62f;
        float bG = hovered ? 0.68f : 0.48f;
        float bB = hovered ? 0.20f : 0.10f;
        m_Renderer->DrawRectUI(m_BtnX, m_BtnY, m_BtnW, m_BtnH, bR, bG, bB, 1.0f);
        if (m_UI)
        {
            float lr = hovered ? 1.0f  : 0.90f;
            float lg = hovered ? 0.92f : 0.82f;
            float lb = hovered ? 0.60f : 0.45f;
            m_UI->DrawTextElement(L"Onayla",
                m_BtnX + 52.0f, m_BtnY + 11.0f, 19.0f, lr, lg, lb, 1.0f);
        }
    }
}
