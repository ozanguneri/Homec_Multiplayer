#pragma once
#include "Export.h"
#include <Homec/UI/UILayoutConfig.h>
#include <string>
#include <functional>

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;
    class UIPanel;
    class UIButton;
    class UIMenuManager;
    class LocalizationManager;

    class HOMEC_ENGINE_API PauseMenu
    {
    public:
        PauseMenu() = default;
        ~PauseMenu();

        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH);
        void ReloadLayout();

        void Show();
        void Hide();
        void Toggle();
        bool IsVisible() const { return m_Visible; }

        void Update(float mouseX, float mouseY, bool lButtonDown);
        void Draw();

        // Callbacks
        void SetOnOptions(std::function<void()> cb)    { m_OnOptions = std::move(cb); }
        void SetOnDisconnect(std::function<void()> cb) { m_OnDisconnect = std::move(cb); }
        void SetOnBackToGame(std::function<void()> cb) { m_OnBackToGame = std::move(cb); }
        void SetLocalizationManager(LocalizationManager* mgr) { m_Localization = mgr; }
        void RefreshLocalizedText();

    private:
        void BuildUI();
        std::wstring Localize(const char* key, const wchar_t* fallback) const;

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem*       m_UI        = nullptr;
        UIMenuManager*  m_Manager   = nullptr;
        UIPanel*        m_Panel     = nullptr;
        UIButton*       m_BtnOptions    = nullptr;
        UIButton*       m_BtnDisconnect = nullptr;
        UIButton*       m_BtnBack       = nullptr;
        LocalizationManager* m_Localization = nullptr;

        int  m_ViewportW = 1600;
        int  m_ViewportH = 900;
        bool m_Visible   = false;

        std::function<void()> m_OnOptions;
        std::function<void()> m_OnDisconnect;
        std::function<void()> m_OnBackToGame;

        Homec::UI::PauseMenuLayout m_Layout;
    };
}
