#pragma once
#include <string>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;

    class HOMEC_ENGINE_API DisconnectDialog
    {
    public:
        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui, int viewportW, int viewportH);
        ~DisconnectDialog();
        void Show(const std::wstring& message);
        void Hide();
        bool IsVisible()   const { return m_Visible; }
        bool IsConfirmed() const { return m_Confirmed; }
        void Update();
        void Draw();
    private:
        void DrawPanel();
        void DrawConfirmButton(bool hovered);
        bool IsMouseOverButton() const;
        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem* m_UI = nullptr;
        int m_ViewportW = 1600;
        int m_ViewportH = 900;
        bool m_Visible   = false;
        bool m_Confirmed = false;
        std::wstring m_Message;
        bool m_LButtonWasDown = false;
        float m_MouseX = 0.0f, m_MouseY = 0.0f;   // fresh per-frame cursor pos (client coords)
        float m_PanelX = 0, m_PanelY = 0, m_PanelW = 500, m_PanelH = 260;
        float m_BtnX = 0, m_BtnY = 0, m_BtnW = 160, m_BtnH = 42;
        void* m_BgBitmap = nullptr;                // ID2D1Bitmap* owned by this dialog
    };
}
