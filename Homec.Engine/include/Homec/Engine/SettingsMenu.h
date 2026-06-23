#pragma once
#include "Export.h"
#include <Homec/UI/UILayoutConfig.h>
#include <string>
#include <functional>
#include <vector>

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;
    class UIPanel;
    class UIButton;
    class UISlider;
    class UIToggle;
    class UIDropdown;
    class SettingsManager;
    class LocalizationManager;

    enum class SettingsTab
    {
        Gameplay,
        Controls,
        Video,
        Graphics,
        Audio,
        Interface,
        Count
    };

    class HOMEC_ENGINE_API SettingsMenu
    {
    public:
        SettingsMenu() = default;
        ~SettingsMenu();

        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH);
        void ReloadLayout();

        void Show();
        void Hide();
        bool IsVisible() const { return m_Visible; }

        void Update(float mouseX, float mouseY, bool lButtonDown);
        void Draw();

        // Called when closing settings to go back to pause menu
        void SetOnBack(std::function<void()> cb) { m_OnBack = std::move(cb); }

        // SettingsManager binding — must be set before Show()
        void SetSettingsManager(SettingsManager* mgr) { m_Settings = mgr; }
        void SetLocalizationManager(LocalizationManager* mgr) { m_Localization = mgr; }
        void RefreshLocalizedText();

        SettingsTab GetActiveTab() const { return m_ActiveTab; }

    private:
        void BuildUI();
        std::wstring Localize(const char* key, const wchar_t* fallback) const;
        std::wstring GetTabLabel(SettingsTab tab) const;
        void SwitchTab(SettingsTab tab);
        void DrawTabContent();

        void BuildGameplayControls();
        void BuildControlsControls();
        void BuildVideoControls();
        void BuildGraphicsControls();
        void BuildAudioControls();
        void BuildInterfaceControls();

        void ClearTabControls();
        void SyncControlsFromSettings();

        void UpdateTabControls(float mouseX, float mouseY, bool lButtonDown);
        void DrawTabControls();
        void DrawTabControlOverlays();

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem*  m_UI        = nullptr;
        UIPanel*   m_Panel     = nullptr;
        UIButton*  m_BtnBack   = nullptr;
        UIButton*  m_BtnApply  = nullptr;
        UIButton*  m_BtnReset  = nullptr;

        SettingsManager* m_Settings = nullptr;
        LocalizationManager* m_Localization = nullptr;

        // Tab buttons
        static constexpr int TAB_COUNT = static_cast<int>(SettingsTab::Count);
        UIButton*  m_TabButtons[TAB_COUNT] = {};

        // Per-tab interactive controls
        std::vector<UISlider*>   m_Sliders;
        std::vector<UIToggle*>   m_Toggles;
        std::vector<UIDropdown*> m_Dropdowns;

        int  m_ViewportW  = 1600;
        int  m_ViewportH  = 900;
        bool m_Visible    = false;
        SettingsTab m_ActiveTab = SettingsTab::Gameplay;

        // Scroll state
        float m_ScrollOffset  = 0.0f;
        float m_ContentTotalH = 0.0f;

        std::function<void()> m_OnBack;

        Homec::UI::SettingsMenuLayout m_Layout;
    };
}
