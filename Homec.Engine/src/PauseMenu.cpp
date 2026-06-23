#include "Homec/Engine/PauseMenu.h"
#include "Homec/Engine/LocalizationManager.h"
#include "Homec/Engine/UIMenuManager.h"
#include "Homec/Engine/UIPanel.h"
#include "Homec/Engine/UIButton.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <Homec/UI/UILayoutLoader.h>
#include <filesystem>

namespace Homec::Engine
{
    PauseMenu::~PauseMenu()
    {
        delete m_BtnOptions;
        delete m_BtnDisconnect;
        delete m_BtnBack;
        delete m_Panel;
        delete m_Manager;
    }

    void PauseMenu::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                               int viewportW, int viewportH)
    {
        m_Renderer  = renderer;
        m_UI        = ui;
        m_ViewportW = viewportW;
        m_ViewportH = viewportH;

        m_Manager = new UIMenuManager();
        m_Manager->Initialize(renderer, ui, viewportW, viewportH);

        // Load layout from JSON
        namespace fs = std::filesystem;
        fs::path assets = fs::path(m_Renderer->GetAssetsPath());
        std::string jsonPath = (assets / L"UI" / L"Layouts" / L"pause_menu.json").string();
        m_Layout = Homec::UI::UILayoutLoader::LoadPauseMenu(jsonPath);

        BuildUI();
    }

    void PauseMenu::ReloadLayout()
    {
        namespace fs = std::filesystem;
        fs::path assets = fs::path(m_Renderer->GetAssetsPath());
        std::string jsonPath = (assets / L"UI" / L"Layouts" / L"pause_menu.json").string();
        m_Layout = Homec::UI::UILayoutLoader::LoadPauseMenu(jsonPath);

        // Cleanup old UI
        delete m_BtnOptions;    m_BtnOptions    = nullptr;
        delete m_BtnDisconnect; m_BtnDisconnect = nullptr;
        delete m_BtnBack;       m_BtnBack       = nullptr;
        delete m_Panel;         m_Panel         = nullptr;

        BuildUI();
    }

    std::wstring PauseMenu::Localize(const char* key, const wchar_t* fallback) const
    {
        if (m_Localization)
            return m_Localization->GetText(key, fallback);

        return fallback ? std::wstring(fallback) : std::wstring();
    }

    void PauseMenu::RefreshLocalizedText()
    {
        if (!m_Panel)
            return;

        const std::wstring panelTitleFallback = std::wstring(m_Layout.panel.title.begin(), m_Layout.panel.title.end());
        m_Panel->SetTitle(Localize("pause.title", panelTitleFallback.c_str()));

        if (m_BtnOptions)
            m_BtnOptions->SetLabel(Localize("pause.options", L"Options"));
        if (m_BtnDisconnect)
            m_BtnDisconnect->SetLabel(Localize("pause.disconnect", L"Disconnect"));
        if (m_BtnBack)
            m_BtnBack->SetLabel(Localize("pause.back_to_game", L"Back to Game"));
    }

    void PauseMenu::BuildUI()
    {
        namespace fs = std::filesystem;
        fs::path assets = fs::path(m_Renderer->GetAssetsPath());
        fs::path uiDir  = assets / L"UI";

        auto& L = m_Layout;

        // Panel background
        std::wstring panelBg = (uiDir / L.panel.texBackground).wstring();

        // Panel dimensions and centering
        const float panelW = L.panel.width;
        const float panelH = L.panel.height;
        float panelX = (m_ViewportW - panelW) * 0.5f;
        float panelY = (m_ViewportH - panelH) * 0.5f;

        m_Panel = new UIPanel();
        m_Panel->Initialize(m_Renderer, panelBg);
        m_Panel->SetPosition(panelX, panelY);
        m_Panel->SetSize(panelW, panelH);
        const std::wstring panelTitleFallback = std::wstring(L.panel.title.begin(), L.panel.title.end());
        m_Panel->SetTitle(Localize("pause.title", panelTitleFallback.c_str()));

        // Create buttons from layout config
        auto makeBtn = [&](const Homec::UI::ButtonLayout& bl) -> UIButton*
        {
            std::wstring bN = (uiDir / bl.texNormal).wstring();
            std::wstring bH = (uiDir / bl.texHover).wstring();
            std::wstring bP = (uiDir / bl.texPressed).wstring();
            UIButton* btn = new UIButton();
            btn->Initialize(m_Renderer, bN, bH, bP);
            btn->SetSize(bl.width, bl.height);
            btn->SetLabel(std::wstring(bl.label.begin(), bl.label.end()));
            btn->SetLabelColor(bl.labelColor.r, bl.labelColor.g, bl.labelColor.b);
            if (bl.fontSize > 0.0f) btn->SetFontSize(bl.fontSize);
            btn->SetHitInset(bl.hitInsetX, bl.hitInsetY);

            // Debug
            auto& d = L.debug;
            btn->SetDebugDraw(d.showHitBoxes,
                d.normalColor.r,  d.normalColor.g,  d.normalColor.b,  d.normalColor.a,
                d.hoverColor.r,   d.hoverColor.g,   d.hoverColor.b,   d.hoverColor.a,
                d.pressedColor.r, d.pressedColor.g, d.pressedColor.b, d.pressedColor.a,
                d.borderColor.r,  d.borderColor.g,  d.borderColor.b,  d.borderColor.a);
            btn->SetDebugDrawArea(d.showDrawBoxes,
                d.drawAreaColor.r,  d.drawAreaColor.g,  d.drawAreaColor.b,  d.drawAreaColor.a,
                d.drawAreaBorder.r, d.drawAreaBorder.g, d.drawAreaBorder.b, d.drawAreaBorder.a);
            return btn;
        };

        // Fallback if JSON has no buttons — use defaults
        if (L.buttons.empty())
        {
            Homec::UI::ButtonLayout def;
            def.label = "Options";
            L.buttons.push_back(def);
            def.label = "Disconnect";
            def.labelColor = { 1.0f, 0.55f, 0.55f, 1.0f };
            L.buttons.push_back(def);
            def.label = "Back to Game";
            def.labelColor = { 1.0f, 1.0f, 1.0f, 1.0f };
            L.buttons.push_back(def);
        }

        float btnX = panelX + (panelW - L.buttons[0].width) * 0.5f;
        float currentY = panelY + L.buttonStartOffY;

        // Options button (index 0)
        if (L.buttons.size() > 0)
        {
            m_BtnOptions = makeBtn(L.buttons[0]);
            m_BtnOptions->SetPosition(btnX, currentY);
            m_BtnOptions->SetLabel(Localize("pause.options", L"Options"));
            m_BtnOptions->SetOnClick([this]() { if (m_OnOptions) m_OnOptions(); });
            m_Panel->AddChild(m_BtnOptions);
            currentY += L.buttons[0].height + L.buttonSpacing;
        }

        // Disconnect button (index 1)
        if (L.buttons.size() > 1)
        {
            m_BtnDisconnect = makeBtn(L.buttons[1]);
            m_BtnDisconnect->SetPosition(btnX, currentY);
            m_BtnDisconnect->SetLabel(Localize("pause.disconnect", L"Disconnect"));
            m_BtnDisconnect->SetOnClick([this]() { if (m_OnDisconnect) m_OnDisconnect(); });
            m_Panel->AddChild(m_BtnDisconnect);
            currentY += L.buttons[1].height + L.buttonSpacing;
        }

        // Back to Game button (index 2)
        if (L.buttons.size() > 2)
        {
            m_BtnBack = makeBtn(L.buttons[2]);
            m_BtnBack->SetPosition(btnX, currentY);
            m_BtnBack->SetLabel(Localize("pause.back_to_game", L"Back to Game"));
            m_BtnBack->SetOnClick([this]() {
                Hide();
                if (m_OnBackToGame) m_OnBackToGame();
            });
            m_Panel->AddChild(m_BtnBack);
        }
    }

    void PauseMenu::Show()
    {
        m_Visible = true;
        m_Panel->SetVisible(true);
    }

    void PauseMenu::Hide()
    {
        m_Visible = false;
        m_Panel->SetVisible(false);
    }

    void PauseMenu::Toggle()
    {
        if (m_Visible) Hide();
        else           Show();
    }

    void PauseMenu::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        if (!m_Visible) return;
        m_Panel->Update(mouseX, mouseY, lButtonDown);
    }

    void PauseMenu::Draw()
    {
        if (!m_Visible || !m_Renderer) return;

        // Dark overlay from layout config
        auto& ov = m_Layout.overlay.color;
        m_Renderer->DrawFilledRectUI(0.0f, 0.0f,
            static_cast<float>(m_ViewportW),
            static_cast<float>(m_ViewportH),
            ov.r, ov.g, ov.b, ov.a);

        m_Panel->Draw(m_Renderer, m_UI);
    }
}
