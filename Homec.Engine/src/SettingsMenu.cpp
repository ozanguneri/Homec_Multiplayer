#include "Homec/Engine/SettingsMenu.h"
#include "Homec/Engine/LocalizationManager.h"
#include "Homec/Engine/SettingsManager.h"
#include "Homec/Engine/UIPanel.h"
#include "Homec/Engine/UIButton.h"
#include "Homec/Engine/UISlider.h"
#include "Homec/Engine/UIToggle.h"
#include "Homec/Engine/UIDropdown.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/Input.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <Homec/UI/UILayoutLoader.h>
#include <filesystem>

namespace Homec::Engine
{
    static const wchar_t* TabNames[] = {
        L"Gameplay", L"Controls", L"Video", L"Graphics", L"Audio", L"Interface"
    };

    static const char* TabKeys[] = {
        "settings.tabs.gameplay",
        "settings.tabs.controls",
        "settings.tabs.video",
        "settings.tabs.graphics",
        "settings.tabs.audio",
        "settings.tabs.interface"
    };

    static std::vector<std::wstring> BuildLocalizedOptions(
        LocalizationManager* localization,
        std::initializer_list<std::pair<const char*, const wchar_t*>> entries)
    {
        std::vector<std::wstring> options;
        options.reserve(entries.size());

        for (const auto& entry : entries)
        {
            if (localization)
                options.push_back(localization->GetText(entry.first, entry.second));
            else
                options.push_back(entry.second);
        }

        return options;
    }

    SettingsMenu::~SettingsMenu()
    {
        ClearTabControls();
        delete m_BtnApply;
        delete m_BtnReset;
        for (int i = 0; i < TAB_COUNT; i++)
            delete m_TabButtons[i];
        delete m_BtnBack;
        delete m_Panel;
    }

    void SettingsMenu::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                                  int viewportW, int viewportH)
    {
        m_Renderer  = renderer;
        m_UI        = ui;
        m_ViewportW = viewportW;
        m_ViewportH = viewportH;

        // Load layout from JSON
        namespace fs = std::filesystem;
        fs::path assets = fs::path(m_Renderer->GetAssetsPath());
        std::string jsonPath = (assets / L"UI" / L"Layouts" / L"settings_menu.json").string();
        m_Layout = Homec::UI::UILayoutLoader::LoadSettingsMenu(jsonPath);

        BuildUI();
    }

    void SettingsMenu::ReloadLayout()
    {
        namespace fs = std::filesystem;
        fs::path assets = fs::path(m_Renderer->GetAssetsPath());
        std::string jsonPath = (assets / L"UI" / L"Layouts" / L"settings_menu.json").string();
        m_Layout = Homec::UI::UILayoutLoader::LoadSettingsMenu(jsonPath);

        // Cleanup old UI
        ClearTabControls();
        delete m_BtnApply; m_BtnApply = nullptr;
        delete m_BtnReset; m_BtnReset = nullptr;
        for (int i = 0; i < TAB_COUNT; i++) { delete m_TabButtons[i]; m_TabButtons[i] = nullptr; }
        delete m_BtnBack; m_BtnBack = nullptr;
        delete m_Panel;   m_Panel   = nullptr;

        BuildUI();
    }

    std::wstring SettingsMenu::Localize(const char* key, const wchar_t* fallback) const
    {
        if (m_Localization)
            return m_Localization->GetText(key, fallback);

        return fallback ? std::wstring(fallback) : std::wstring();
    }

    std::wstring SettingsMenu::GetTabLabel(SettingsTab tab) const
    {
        const int index = static_cast<int>(tab);
        if (index < 0 || index >= TAB_COUNT)
            return L"";

        return Localize(TabKeys[index], TabNames[index]);
    }

    void SettingsMenu::RefreshLocalizedText()
    {
        if (!m_Panel)
            return;

        const std::wstring panelTitleFallback = std::wstring(m_Layout.panel.title.begin(), m_Layout.panel.title.end());
        m_Panel->SetTitle(Localize("settings.title", panelTitleFallback.c_str()));

        if (m_BtnApply)
            m_BtnApply->SetLabel(Localize("common.apply", L"Apply"));
        if (m_BtnReset)
            m_BtnReset->SetLabel(Localize("common.reset", L"Reset"));
        if (m_BtnBack)
            m_BtnBack->SetLabel(Localize("common.back", L"Back"));

        for (int i = 0; i < TAB_COUNT; ++i)
        {
            if (m_TabButtons[i])
                m_TabButtons[i]->SetLabel(GetTabLabel(static_cast<SettingsTab>(i)));
        }

        SwitchTab(m_ActiveTab);
    }

    void SettingsMenu::BuildUI()
    {
        namespace fs = std::filesystem;
        fs::path assets = fs::path(m_Renderer->GetAssetsPath());
        fs::path uiDir  = assets / L"UI";

        auto& lay = m_Layout;

        std::wstring panelBg = (uiDir / lay.panel.texBackground).wstring();

        // Settings panel
        const float panelW = lay.panel.width;
        const float panelH = lay.panel.height;
        float panelX = (m_ViewportW - panelW) * 0.5f;
        float panelY = (m_ViewportH - panelH) * 0.5f;

        m_Panel = new UIPanel();
        m_Panel->Initialize(m_Renderer, panelBg);
        m_Panel->SetPosition(panelX, panelY);
        m_Panel->SetSize(panelW, panelH);
        const std::wstring panelTitleFallback = std::wstring(lay.panel.title.begin(), lay.panel.title.end());
        m_Panel->SetTitle(Localize("settings.title", panelTitleFallback.c_str()));

        // Tab button textures
        std::wstring btnNormal  = (uiDir / lay.backButton.texNormal).wstring();
        std::wstring btnHover   = (uiDir / lay.backButton.texHover).wstring();
        std::wstring btnPressed = (uiDir / lay.backButton.texPressed).wstring();

        // Tab buttons - horizontal row near top
        const float tabBtnW    = lay.tabs.buttonWidth;
        const float tabBtnH    = lay.tabs.buttonHeight;
        const float tabSpacing = lay.tabs.spacing;
        int tabCount = TAB_COUNT;

        float totalTabW = tabCount * tabBtnW + (tabCount - 1) * tabSpacing;
        float tabStartX = panelX + (panelW - totalTabW) * 0.5f;
        float tabY = panelY + lay.tabs.offsetY;

        for (int i = 0; i < tabCount; i++)
        {
            m_TabButtons[i] = new UIButton();
            m_TabButtons[i]->Initialize(m_Renderer, btnNormal, btnHover, btnPressed);
            m_TabButtons[i]->SetPosition(tabStartX + i * (tabBtnW + tabSpacing), tabY);
            m_TabButtons[i]->SetSize(tabBtnW, tabBtnH);

            if (i < static_cast<int>(lay.tabs.labels.size()))
            {
                m_TabButtons[i]->SetLabel(GetTabLabel(static_cast<SettingsTab>(i)));
            }
            else
                m_TabButtons[i]->SetLabel(GetTabLabel(static_cast<SettingsTab>(i)));
            m_TabButtons[i]->SetFontSize(lay.tabs.fontSize);

            auto& d = lay.debug;
            m_TabButtons[i]->SetDebugDraw(d.showHitBoxes,
                d.normalColor.r,  d.normalColor.g,  d.normalColor.b,  d.normalColor.a,
                d.hoverColor.r,   d.hoverColor.g,   d.hoverColor.b,   d.hoverColor.a,
                d.pressedColor.r, d.pressedColor.g, d.pressedColor.b, d.pressedColor.a,
                d.borderColor.r,  d.borderColor.g,  d.borderColor.b,  d.borderColor.a);
            m_TabButtons[i]->SetDebugDrawArea(d.showDrawBoxes,
                d.drawAreaColor.r,  d.drawAreaColor.g,  d.drawAreaColor.b,  d.drawAreaColor.a,
                d.drawAreaBorder.r, d.drawAreaBorder.g, d.drawAreaBorder.b, d.drawAreaBorder.a);

            SettingsTab tab = static_cast<SettingsTab>(i);
            m_TabButtons[i]->SetOnClick([this, tab]() { SwitchTab(tab); });
            m_Panel->AddChild(m_TabButtons[i]);
        }

        // Bottom buttons: Apply | Reset | Back
        const float bottomBtnW = 130.0f;
        const float bottomBtnH = lay.backButton.height;
        float bottomY = panelY + panelH - bottomBtnH - lay.backButtonMarginBottom;
        float totalBottomW = bottomBtnW * 3.0f + 12.0f * 2.0f;
        float bottomStartX = panelX + (panelW - totalBottomW) * 0.5f;

        // Apply button
        m_BtnApply = new UIButton();
        m_BtnApply->Initialize(m_Renderer, btnNormal, btnHover, btnPressed);
        m_BtnApply->SetPosition(bottomStartX, bottomY);
        m_BtnApply->SetSize(bottomBtnW, bottomBtnH);
        m_BtnApply->SetLabel(Localize("common.apply", L"Apply"));
        m_BtnApply->SetFontSize(lay.backButton.fontSize);
        m_BtnApply->SetDebugDraw(lay.debug.showHitBoxes,
            lay.debug.normalColor.r, lay.debug.normalColor.g, lay.debug.normalColor.b, lay.debug.normalColor.a,
            lay.debug.hoverColor.r, lay.debug.hoverColor.g, lay.debug.hoverColor.b, lay.debug.hoverColor.a,
            lay.debug.pressedColor.r, lay.debug.pressedColor.g, lay.debug.pressedColor.b, lay.debug.pressedColor.a,
            lay.debug.borderColor.r, lay.debug.borderColor.g, lay.debug.borderColor.b, lay.debug.borderColor.a);
        m_BtnApply->SetOnClick([this]() {
            if (m_Settings)
            {
                m_Settings->ApplySettings();
                m_Settings->SaveSettings(m_Settings->GetDefaultConfigPath());
            }
        });
        m_Panel->AddChild(m_BtnApply);

        // Reset button
        m_BtnReset = new UIButton();
        m_BtnReset->Initialize(m_Renderer, btnNormal, btnHover, btnPressed);
        m_BtnReset->SetPosition(bottomStartX + bottomBtnW + 12.0f, bottomY);
        m_BtnReset->SetSize(bottomBtnW, bottomBtnH);
        m_BtnReset->SetLabel(Localize("common.reset", L"Reset"));
        m_BtnReset->SetFontSize(lay.backButton.fontSize);
        m_BtnReset->SetLabelColor(1.0f, 0.65f, 0.35f);
        m_BtnReset->SetDebugDraw(lay.debug.showHitBoxes,
            lay.debug.normalColor.r, lay.debug.normalColor.g, lay.debug.normalColor.b, lay.debug.normalColor.a,
            lay.debug.hoverColor.r, lay.debug.hoverColor.g, lay.debug.hoverColor.b, lay.debug.hoverColor.a,
            lay.debug.pressedColor.r, lay.debug.pressedColor.g, lay.debug.pressedColor.b, lay.debug.pressedColor.a,
            lay.debug.borderColor.r, lay.debug.borderColor.g, lay.debug.borderColor.b, lay.debug.borderColor.a);
        m_BtnReset->SetOnClick([this]() {
            if (m_Settings)
            {
                m_Settings->ResetToDefault();
                m_Settings->ApplySettings();
                SyncControlsFromSettings();
            }
        });
        m_Panel->AddChild(m_BtnReset);

        // Back button
        m_BtnBack = new UIButton();
        m_BtnBack->Initialize(m_Renderer, btnNormal, btnHover, btnPressed);
        m_BtnBack->SetPosition(bottomStartX + (bottomBtnW + 12.0f) * 2.0f, bottomY);
        m_BtnBack->SetSize(bottomBtnW, bottomBtnH);
        m_BtnBack->SetLabel(Localize("common.back", L"Back"));
        m_BtnBack->SetFontSize(lay.backButton.fontSize);
        m_BtnBack->SetDebugDraw(lay.debug.showHitBoxes,
            lay.debug.normalColor.r, lay.debug.normalColor.g, lay.debug.normalColor.b, lay.debug.normalColor.a,
            lay.debug.hoverColor.r, lay.debug.hoverColor.g, lay.debug.hoverColor.b, lay.debug.hoverColor.a,
            lay.debug.pressedColor.r, lay.debug.pressedColor.g, lay.debug.pressedColor.b, lay.debug.pressedColor.a,
            lay.debug.borderColor.r, lay.debug.borderColor.g, lay.debug.borderColor.b, lay.debug.borderColor.a);
        m_BtnBack->SetOnClick([this]() {
            Hide();
            if (m_OnBack) m_OnBack();
        });
        m_Panel->AddChild(m_BtnBack);

        // Build initial tab controls
        SwitchTab(m_ActiveTab);
    }

    void SettingsMenu::ClearTabControls()
    {
        for (auto* s : m_Sliders)   delete s;
        for (auto* t : m_Toggles)   delete t;
        for (auto* d : m_Dropdowns) delete d;
        m_Sliders.clear();
        m_Toggles.clear();
        m_Dropdowns.clear();
    }

    void SettingsMenu::SwitchTab(SettingsTab tab)
    {
        m_ActiveTab = tab;
        m_ScrollOffset = 0.0f;
        ClearTabControls();

        switch (tab)
        {
        case SettingsTab::Gameplay:  BuildGameplayControls();  break;
        case SettingsTab::Controls:  BuildControlsControls();  break;
        case SettingsTab::Video:     BuildVideoControls();     break;
        case SettingsTab::Graphics:  BuildGraphicsControls();  break;
        case SettingsTab::Audio:     BuildAudioControls();     break;
        case SettingsTab::Interface: BuildInterfaceControls(); break;
        default: break;
        }

        SyncControlsFromSettings();
    }

    // ---- Helper: compute content area metrics ----
    struct ContentMetrics
    {
        float x, y, w, itemH;
    };

    static ContentMetrics GetContentMetrics(UIPanel* panel, const Homec::UI::ContentAreaLayout& ca, float controlW = 0.0f)
    {
        ContentMetrics m;
        m.x = panel->GetX() + ca.marginX;
        m.y = panel->GetY() + ca.offsetY + ca.textMarginY;
        m.w = (controlW > 0.0f) ? controlW : (panel->GetW() - ca.marginX * 2.0f - ca.textMarginX * 2.0f);
        m.itemH = ca.lineHeight;
        return m;
    }

    // ---- Build per-tab controls ----

    void SettingsMenu::BuildGameplayControls()
    {
        auto cm = GetContentMetrics(m_Panel, m_Layout.contentArea);
        float cx = cm.x + m_Layout.contentArea.textMarginX;
        float cy = cm.y + 30.0f;  // skip title line
        bool dbg = m_Layout.debug.showHitBoxes;

        auto makeToggle = [&](const std::wstring& label) -> UIToggle*
        {
            auto* t = new UIToggle();
            t->SetPosition(cx, cy);
            t->SetSize(cm.w, cm.itemH);
            t->SetLabel(label);
            t->SetFontSize(m_Layout.contentArea.itemFontSize);
            t->SetDebugDraw(dbg);
            m_Toggles.push_back(t);
            cy += cm.itemH;
            return t;
        };

        // Auto Loot
        auto* tAutoLoot = makeToggle(Localize("settings.gameplay.auto_loot", L"Auto Loot"));
        tAutoLoot->SetOnChange([this](bool v) { if (m_Settings) m_Settings->Gameplay().AutoLoot.Value = v; });

        // Auto Target
        auto* tAutoTarget = makeToggle(Localize("settings.gameplay.auto_target", L"Auto Target"));
        tAutoTarget->SetOnChange([this](bool v) { if (m_Settings) m_Settings->Gameplay().AutoTarget.Value = v; });

        // Show Damage Numbers
        auto* tDmg = makeToggle(Localize("settings.gameplay.show_damage_numbers", L"Show Damage Numbers"));
        tDmg->SetOnChange([this](bool v) { if (m_Settings) m_Settings->Gameplay().ShowDamageNumbers.Value = v; });

        // Nameplates
        auto* tNames = makeToggle(Localize("settings.gameplay.nameplates", L"Nameplates"));
        tNames->SetOnChange([this](bool v) { if (m_Settings) m_Settings->Gameplay().Nameplates.Value = v; });

        m_ContentTotalH = cy - (cm.y + 30.0f);
    }

    void SettingsMenu::BuildControlsControls()
    {
        auto cm = GetContentMetrics(m_Panel, m_Layout.contentArea);
        float cx = cm.x + m_Layout.contentArea.textMarginX;
        float cy = cm.y + 30.0f;
        bool dbg = m_Layout.debug.showHitBoxes;

        // Mouse Sensitivity slider
        {
            auto* s = new UISlider();
            s->SetPosition(cx, cy);
            s->SetSize(cm.w, cm.itemH);
            s->SetLabel(Localize("settings.controls.mouse_sensitivity", L"Mouse Sensitivity"));
            s->SetRange(0.1f, 5.0f);
            s->SetFontSize(m_Layout.contentArea.itemFontSize);
            s->SetDebugDraw(dbg);
            s->SetOnChange([this](float v) { if (m_Settings) m_Settings->Controls().MouseSensitivity.Value = v; });
            m_Sliders.push_back(s);
            cy += cm.itemH;
        }

        // Camera Speed slider
        {
            auto* s = new UISlider();
            s->SetPosition(cx, cy);
            s->SetSize(cm.w, cm.itemH);
            s->SetLabel(Localize("settings.controls.camera_speed", L"Camera Speed"));
            s->SetRange(0.1f, 5.0f);
            s->SetFontSize(m_Layout.contentArea.itemFontSize);
            s->SetDebugDraw(dbg);
            s->SetOnChange([this](float v) { if (m_Settings) m_Settings->Controls().CameraSpeed.Value = v; });
            m_Sliders.push_back(s);
            cy += cm.itemH;
        }

        // Invert Y toggle
        {
            auto* t = new UIToggle();
            t->SetPosition(cx, cy);
            t->SetSize(cm.w, cm.itemH);
            t->SetLabel(Localize("settings.controls.invert_y_axis", L"Invert Y Axis"));
            t->SetFontSize(m_Layout.contentArea.itemFontSize);
            t->SetDebugDraw(dbg);
            t->SetOnChange([this](bool v) { if (m_Settings) m_Settings->Controls().InvertY.Value = v; });
            m_Toggles.push_back(t);
            cy += cm.itemH;
        }

        m_ContentTotalH = cy - (cm.y + 30.0f);
    }

    void SettingsMenu::BuildVideoControls()
    {
        auto cm = GetContentMetrics(m_Panel, m_Layout.contentArea);
        float cx = cm.x + m_Layout.contentArea.textMarginX;
        float cy = cm.y + 30.0f;
        bool dbg = m_Layout.debug.showHitBoxes;

        // Resolution dropdown
        {
            auto* d = new UIDropdown();
            d->SetPosition(cx, cy);
            d->SetSize(cm.w, cm.itemH);
            d->SetLabel(Localize("settings.video.resolution", L"Resolution"));
            d->SetFontSize(m_Layout.contentArea.itemFontSize);
            d->SetDebugDraw(dbg);

            std::vector<std::wstring> resOpts;
            for (int i = 0; i < SettingsManager::RESOLUTION_COUNT; i++)
                resOpts.push_back(SettingsManager::Resolutions[i].Label);
            d->SetOptions(resOpts);

            d->SetOnChange([this](int idx) { if (m_Settings) m_Settings->Video().Resolution.Index = idx; });
            m_Dropdowns.push_back(d);
            cy += cm.itemH;
        }

        // Display Mode dropdown
        {
            auto* d = new UIDropdown();
            d->SetPosition(cx, cy);
            d->SetSize(cm.w, cm.itemH);
            d->SetLabel(Localize("settings.video.display_mode", L"Display Mode"));
            d->SetFontSize(m_Layout.contentArea.itemFontSize);
            d->SetDebugDraw(dbg);

            std::vector<std::wstring> modeOpts = BuildLocalizedOptions(
                m_Localization,
                {
                    { "settings.video.display_mode.fullscreen", L"Fullscreen" },
                    { "settings.video.display_mode.borderless", L"Borderless Window" },
                    { "settings.video.display_mode.windowed", L"Windowed" }
                });
            d->SetOptions(modeOpts);

            d->SetOnChange([this](int idx) { if (m_Settings) m_Settings->Video().DisplayMode.Index = idx; });
            m_Dropdowns.push_back(d);
            cy += cm.itemH;
        }

        // VSync toggle
        {
            auto* t = new UIToggle();
            t->SetPosition(cx, cy);
            t->SetSize(cm.w, cm.itemH);
            t->SetLabel(Localize("settings.video.vsync", L"VSync"));
            t->SetFontSize(m_Layout.contentArea.itemFontSize);
            t->SetDebugDraw(dbg);
            t->SetOnChange([this](bool v) { if (m_Settings) m_Settings->Video().VSync.Value = v; });
            m_Toggles.push_back(t);
            cy += cm.itemH;
        }

        // FPS Limit dropdown
        {
            auto* d = new UIDropdown();
            d->SetPosition(cx, cy);
            d->SetSize(cm.w, cm.itemH);
            d->SetLabel(Localize("settings.video.fps_limit", L"FPS Limit"));
            d->SetFontSize(m_Layout.contentArea.itemFontSize);
            d->SetDebugDraw(dbg);

            std::vector<std::wstring> fpsOpts;
            fpsOpts.reserve(SettingsManager::FPS_LIMIT_COUNT);
            for (int i = 0; i < SettingsManager::FPS_LIMIT_COUNT; i++)
            {
                if (SettingsManager::FPSLimits[i].Limit == 0)
                    fpsOpts.push_back(Localize("settings.option.unlimited", L"Unlimited"));
                else
                    fpsOpts.push_back(SettingsManager::FPSLimits[i].Label);
            }
            d->SetOptions(fpsOpts);

            d->SetOnChange([this](int idx) { if (m_Settings) m_Settings->Video().FPSLimit.Index = idx; });
            m_Dropdowns.push_back(d);
            cy += cm.itemH;
        }

        m_ContentTotalH = cy - (cm.y + 30.0f);
    }

    void SettingsMenu::BuildGraphicsControls()
    {
        auto cm = GetContentMetrics(m_Panel, m_Layout.contentArea);
        float cx = cm.x + m_Layout.contentArea.textMarginX;
        float cy = cm.y + 30.0f;
        bool dbg = m_Layout.debug.showHitBoxes;

        auto makeDropdown = [&](const std::wstring& label,
                                const std::vector<std::wstring>& opts,
                                std::function<void(int)> onChange) -> UIDropdown*
        {
            auto* d = new UIDropdown();
            d->SetPosition(cx, cy);
            d->SetSize(cm.w, cm.itemH);
            d->SetLabel(label);
            d->SetFontSize(m_Layout.contentArea.itemFontSize);
            d->SetDebugDraw(dbg);
            d->SetOptions(opts);
            d->SetOnChange(std::move(onChange));
            m_Dropdowns.push_back(d);
            cy += cm.itemH;
            return d;
        };

        auto makeToggle = [&](const std::wstring& label,
                               std::function<void(bool)> onChange) -> UIToggle*
        {
            auto* t = new UIToggle();
            t->SetPosition(cx, cy);
            t->SetSize(cm.w, cm.itemH);
            t->SetLabel(label);
            t->SetFontSize(m_Layout.contentArea.itemFontSize);
            t->SetDebugDraw(dbg);
            t->SetOnChange(std::move(onChange));
            m_Toggles.push_back(t);
            cy += cm.itemH;
            return t;
        };

        auto makeSlider = [&](const std::wstring& label, float min, float max,
                               std::function<void(float)> onChange) -> UISlider*
        {
            auto* s = new UISlider();
            s->SetPosition(cx, cy);
            s->SetSize(cm.w, cm.itemH);
            s->SetLabel(label);
            s->SetRange(min, max);
            s->SetFontSize(m_Layout.contentArea.itemFontSize);
            s->SetDebugDraw(dbg);
            s->SetOnChange(std::move(onChange));
            m_Sliders.push_back(s);
            cy += cm.itemH;
            return s;
        };

        // ---- Preset ----
        makeDropdown(Localize("settings.graphics.quality", L"Graphics Quality"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.low", L"Low" },
                    { "settings.option.medium", L"Medium" },
                    { "settings.option.high", L"High" },
                    { "settings.option.ultra", L"Ultra" }
                }),
            [this](int idx) {
                if (!m_Settings) return;
                m_Settings->Graphics().GraphicsPreset.Index = idx;
                m_Settings->ApplyGraphicsPreset(idx);
                SyncControlsFromSettings();
            });

        // ---- Advanced Graphics ----
        makeDropdown(Localize("settings.graphics.shadow_quality", L"Shadow Quality"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.low", L"Low" },
                    { "settings.option.medium", L"Medium" },
                    { "settings.option.high", L"High" },
                    { "settings.option.ultra", L"Ultra" }
                }),
            [this](int idx) { if (m_Settings) m_Settings->Graphics().ShadowQuality.Index = idx; });

        makeDropdown(Localize("settings.graphics.texture_quality", L"Texture Quality"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.low", L"Low" },
                    { "settings.option.medium", L"Medium" },
                    { "settings.option.high", L"High" }
                }),
            [this](int idx) { if (m_Settings) m_Settings->Graphics().TextureQuality.Index = idx; });

        makeDropdown(Localize("settings.graphics.view_distance", L"View Distance"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.low", L"Low" },
                    { "settings.option.medium", L"Medium" },
                    { "settings.option.high", L"High" }
                }),
            [this](int idx) { if (m_Settings) m_Settings->Graphics().ViewDistance.Index = idx; });

        makeDropdown(Localize("settings.graphics.grass_density", L"Grass Density"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.low", L"Low" },
                    { "settings.option.medium", L"Medium" },
                    { "settings.option.high", L"High" }
                }),
            [this](int idx) { if (m_Settings) m_Settings->Graphics().GrassDensity.Index = idx; });

        makeDropdown(Localize("settings.graphics.anti_aliasing", L"Anti-Aliasing"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.off", L"Off" },
                    { "settings.option.fxaa", L"FXAA" },
                    { "settings.option.msaa", L"MSAA" }
                }),
            [this](int idx) { if (m_Settings) m_Settings->Graphics().AntiAliasing.Index = idx; });

        makeToggle(Localize("settings.graphics.post_processing", L"Post Processing"),
            [this](bool v) { if (m_Settings) m_Settings->Graphics().PostProcessing.Value = v; });

        makeToggle(Localize("settings.graphics.ambient_occlusion", L"Ambient Occlusion"),
            [this](bool v) { if (m_Settings) m_Settings->Graphics().AmbientOcclusion.Value = v; });

        // ---- World / Environment ----
        makeDropdown(Localize("settings.graphics.environment_quality", L"Environment Quality"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.low", L"Low" },
                    { "settings.option.medium", L"Medium" },
                    { "settings.option.high", L"High" }
                }),
            [this](int idx) { if (m_Settings) m_Settings->Graphics().EnvironmentQuality.Index = idx; });

        makeDropdown(Localize("settings.graphics.foliage_distance", L"Foliage Distance"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.low", L"Low" },
                    { "settings.option.medium", L"Medium" },
                    { "settings.option.high", L"High" }
                }),
            [this](int idx) { if (m_Settings) m_Settings->Graphics().FoliageDistance.Index = idx; });

        makeDropdown(Localize("settings.graphics.effects_quality", L"Effects Quality"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.low", L"Low" },
                    { "settings.option.medium", L"Medium" },
                    { "settings.option.high", L"High" }
                }),
            [this](int idx) { if (m_Settings) m_Settings->Graphics().EffectsQuality.Index = idx; });

        // ---- Character ----
        makeDropdown(Localize("settings.graphics.character_detail", L"Character Detail"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.low", L"Low" },
                    { "settings.option.medium", L"Medium" },
                    { "settings.option.high", L"High" }
                }),
            [this](int idx) { if (m_Settings) m_Settings->Graphics().CharacterDetail.Index = idx; });

        makeDropdown(Localize("settings.graphics.animation_quality", L"Animation Quality"),
            BuildLocalizedOptions(m_Localization,
                {
                    { "settings.option.low", L"Low" },
                    { "settings.option.high", L"High" }
                }),
            [this](int idx) { if (m_Settings) m_Settings->Graphics().AnimationQuality.Index = idx; });

        makeToggle(Localize("settings.graphics.show_other_player_effects", L"Show Other Players Effects"),
            [this](bool v) { if (m_Settings) m_Settings->Graphics().ShowOtherPlayerEffects.Value = v; });

        // ---- Performance ----
        makeSlider(Localize("settings.graphics.render_scale", L"Render Scale"), 0.5f, 1.0f,
            [this](float v) { if (m_Settings) m_Settings->Graphics().RenderScale.Value = v; });

        makeSlider(Localize("settings.graphics.lod_bias", L"LOD Bias"), 0.0f, 2.0f,
            [this](float v) { if (m_Settings) m_Settings->Graphics().LODBias.Value = v; });

        makeSlider(Localize("settings.graphics.max_visible_players", L"Max Visible Players"), 5.0f, 50.0f,
            [this](float v) { if (m_Settings) m_Settings->Graphics().MaxVisiblePlayers.Value = v; });

        m_ContentTotalH = cy - (cm.y + 30.0f);
    }

    void SettingsMenu::BuildAudioControls()
    {
        auto cm = GetContentMetrics(m_Panel, m_Layout.contentArea);
        float cx = cm.x + m_Layout.contentArea.textMarginX;
        float cy = cm.y + 30.0f;
        bool dbg = m_Layout.debug.showHitBoxes;

        auto makeSlider = [&](const std::wstring& label, float min, float max,
                              std::function<void(float)> onChange) -> UISlider*
        {
            auto* s = new UISlider();
            s->SetPosition(cx, cy);
            s->SetSize(cm.w, cm.itemH);
            s->SetLabel(label);
            s->SetRange(min, max);
            s->SetFontSize(m_Layout.contentArea.itemFontSize);
            s->SetDebugDraw(dbg);
            s->SetOnChange(std::move(onChange));
            m_Sliders.push_back(s);
            cy += cm.itemH;
            return s;
        };

        makeSlider(Localize("settings.audio.master_volume", L"Master Volume"), 0.0f, 1.0f,
            [this](float v) { if (m_Settings) m_Settings->Audio().MasterVolume.Value = v; });

        makeSlider(Localize("settings.audio.music_volume", L"Music Volume"), 0.0f, 1.0f,
            [this](float v) { if (m_Settings) m_Settings->Audio().MusicVolume.Value = v; });

        makeSlider(Localize("settings.audio.sfx_volume", L"SFX Volume"), 0.0f, 1.0f,
            [this](float v) { if (m_Settings) m_Settings->Audio().SFXVolume.Value = v; });

        makeSlider(Localize("settings.audio.ui_volume", L"UI Volume"), 0.0f, 1.0f,
            [this](float v) { if (m_Settings) m_Settings->Audio().UIVolume.Value = v; });

        m_ContentTotalH = cy - (cm.y + 30.0f);
    }

    void SettingsMenu::BuildInterfaceControls()
    {
        auto cm = GetContentMetrics(m_Panel, m_Layout.contentArea);
        float cx = cm.x + m_Layout.contentArea.textMarginX;
        float cy = cm.y + 30.0f;
        bool dbg = m_Layout.debug.showHitBoxes;

        // Language dropdown
        {
            auto* d = new UIDropdown();
            d->SetPosition(cx, cy);
            d->SetSize(cm.w, cm.itemH);
            d->SetLabel(Localize("common.language", L"Language"));
            d->SetFontSize(m_Layout.contentArea.itemFontSize);
            d->SetDebugDraw(dbg);

            std::vector<std::wstring> languageOptions;
            std::vector<std::string> languageCodes;
            if (m_Localization && !m_Localization->GetAvailableLanguages().empty())
            {
                for (const auto& language : m_Localization->GetAvailableLanguages())
                {
                    languageCodes.push_back(language.first);
                    languageOptions.push_back(language.second);
                }
            }
            else
            {
                languageCodes = { "en", "tr" };
                languageOptions = { L"English", L"Türkçe" };
            }

            d->SetOptions(languageOptions);
            d->SetOnChange([this, languageCodes](int idx)
            {
                if (!m_Settings || idx < 0 || idx >= static_cast<int>(languageCodes.size()))
                    return;

                m_Settings->Interface().LanguageCode = languageCodes[static_cast<size_t>(idx)];
            });
            m_Dropdowns.push_back(d);
            cy += cm.itemH;
        }

        // UI Scale slider
        {
            auto* s = new UISlider();
            s->SetPosition(cx, cy);
            s->SetSize(cm.w, cm.itemH);
            s->SetLabel(Localize("settings.interface.ui_scale", L"UI Scale"));
            s->SetRange(0.5f, 2.0f);
            s->SetFontSize(m_Layout.contentArea.itemFontSize);
            s->SetDebugDraw(dbg);
            s->SetOnChange([this](float v) { if (m_Settings) m_Settings->Interface().UIScale.Value = v; });
            m_Sliders.push_back(s);
            cy += cm.itemH;
        }

        // Show Minimap toggle
        {
            auto* t = new UIToggle();
            t->SetPosition(cx, cy);
            t->SetSize(cm.w, cm.itemH);
            t->SetLabel(Localize("settings.interface.show_minimap", L"Show Minimap"));
            t->SetFontSize(m_Layout.contentArea.itemFontSize);
            t->SetDebugDraw(dbg);
            t->SetOnChange([this](bool v) { if (m_Settings) m_Settings->Interface().ShowMinimap.Value = v; });
            m_Toggles.push_back(t);
            cy += cm.itemH;
        }

        // Chat Opacity slider
        {
            auto* s = new UISlider();
            s->SetPosition(cx, cy);
            s->SetSize(cm.w, cm.itemH);
            s->SetLabel(Localize("settings.interface.chat_opacity", L"Chat Opacity"));
            s->SetRange(0.0f, 1.0f);
            s->SetFontSize(m_Layout.contentArea.itemFontSize);
            s->SetDebugDraw(dbg);
            s->SetOnChange([this](float v) { if (m_Settings) m_Settings->Interface().ChatOpacity.Value = v; });
            m_Sliders.push_back(s);
            cy += cm.itemH;
        }

        m_ContentTotalH = cy - (cm.y + 30.0f);
    }

    void SettingsMenu::SyncControlsFromSettings()
    {
        if (!m_Settings) return;

        switch (m_ActiveTab)
        {
        case SettingsTab::Gameplay:
        {
            auto& gp = m_Settings->Gameplay();
            if (m_Toggles.size() > 0) m_Toggles[0]->SetChecked(gp.AutoLoot.Value);
            if (m_Toggles.size() > 1) m_Toggles[1]->SetChecked(gp.AutoTarget.Value);
            if (m_Toggles.size() > 2) m_Toggles[2]->SetChecked(gp.ShowDamageNumbers.Value);
            if (m_Toggles.size() > 3) m_Toggles[3]->SetChecked(gp.Nameplates.Value);
            break;
        }
        case SettingsTab::Controls:
        {
            auto& ct = m_Settings->Controls();
            if (m_Sliders.size() > 0) m_Sliders[0]->SetValue(ct.MouseSensitivity.Value);
            if (m_Sliders.size() > 1) m_Sliders[1]->SetValue(ct.CameraSpeed.Value);
            if (m_Toggles.size() > 0) m_Toggles[0]->SetChecked(ct.InvertY.Value);
            break;
        }
        case SettingsTab::Video:
        {
            auto& vd = m_Settings->Video();
            if (m_Dropdowns.size() > 0) m_Dropdowns[0]->SetSelectedIndex(vd.Resolution.Index);
            if (m_Dropdowns.size() > 1) m_Dropdowns[1]->SetSelectedIndex(vd.DisplayMode.Index);
            if (m_Toggles.size() > 0)   m_Toggles[0]->SetChecked(vd.VSync.Value);
            if (m_Dropdowns.size() > 2) m_Dropdowns[2]->SetSelectedIndex(vd.FPSLimit.Index);
            break;
        }
        case SettingsTab::Graphics:
        {
            auto& gr = m_Settings->Graphics();
            // Dropdowns: preset, shadow, texture, viewDist, grass, AA, envQuality,
            //            foliageDist, effectsQuality, charDetail, animQuality
            if (m_Dropdowns.size() > 0)  m_Dropdowns[0]->SetSelectedIndex(gr.GraphicsPreset.Index);
            if (m_Dropdowns.size() > 1)  m_Dropdowns[1]->SetSelectedIndex(gr.ShadowQuality.Index);
            if (m_Dropdowns.size() > 2)  m_Dropdowns[2]->SetSelectedIndex(gr.TextureQuality.Index);
            if (m_Dropdowns.size() > 3)  m_Dropdowns[3]->SetSelectedIndex(gr.ViewDistance.Index);
            if (m_Dropdowns.size() > 4)  m_Dropdowns[4]->SetSelectedIndex(gr.GrassDensity.Index);
            if (m_Dropdowns.size() > 5)  m_Dropdowns[5]->SetSelectedIndex(gr.AntiAliasing.Index);
            // Toggles: postProcessing, AO, showOtherPlayerEffects
            if (m_Toggles.size() > 0) m_Toggles[0]->SetChecked(gr.PostProcessing.Value);
            if (m_Toggles.size() > 1) m_Toggles[1]->SetChecked(gr.AmbientOcclusion.Value);
            // More dropdowns after toggles: env, foliage, effects, charDetail, animQuality
            if (m_Dropdowns.size() > 6)  m_Dropdowns[6]->SetSelectedIndex(gr.EnvironmentQuality.Index);
            if (m_Dropdowns.size() > 7)  m_Dropdowns[7]->SetSelectedIndex(gr.FoliageDistance.Index);
            if (m_Dropdowns.size() > 8)  m_Dropdowns[8]->SetSelectedIndex(gr.EffectsQuality.Index);
            if (m_Dropdowns.size() > 9)  m_Dropdowns[9]->SetSelectedIndex(gr.CharacterDetail.Index);
            if (m_Dropdowns.size() > 10) m_Dropdowns[10]->SetSelectedIndex(gr.AnimationQuality.Index);
            if (m_Toggles.size() > 2) m_Toggles[2]->SetChecked(gr.ShowOtherPlayerEffects.Value);
            // Sliders: renderScale, lodBias, maxVisiblePlayers
            if (m_Sliders.size() > 0) m_Sliders[0]->SetValue(gr.RenderScale.Value);
            if (m_Sliders.size() > 1) m_Sliders[1]->SetValue(gr.LODBias.Value);
            if (m_Sliders.size() > 2) m_Sliders[2]->SetValue(gr.MaxVisiblePlayers.Value);
            break;
        }
        case SettingsTab::Audio:
        {
            auto& au = m_Settings->Audio();
            if (m_Sliders.size() > 0) m_Sliders[0]->SetValue(au.MasterVolume.Value);
            if (m_Sliders.size() > 1) m_Sliders[1]->SetValue(au.MusicVolume.Value);
            if (m_Sliders.size() > 2) m_Sliders[2]->SetValue(au.SFXVolume.Value);
            if (m_Sliders.size() > 3) m_Sliders[3]->SetValue(au.UIVolume.Value);
            break;
        }
        case SettingsTab::Interface:
        {
            auto& ui = m_Settings->Interface();
            int languageIndex = 0;
            if (m_Localization && !m_Localization->GetAvailableLanguages().empty())
            {
                const auto& availableLanguages = m_Localization->GetAvailableLanguages();
                for (size_t i = 0; i < availableLanguages.size(); ++i)
                {
                    if (availableLanguages[i].first == ui.LanguageCode)
                    {
                        languageIndex = static_cast<int>(i);
                        break;
                    }
                }
            }
            else if (ui.LanguageCode == "tr")
            {
                languageIndex = 1;
            }

            if (m_Dropdowns.size() > 0) m_Dropdowns[0]->SetSelectedIndex(languageIndex);
            if (m_Sliders.size() > 0) m_Sliders[0]->SetValue(ui.UIScale.Value);
            if (m_Toggles.size() > 0) m_Toggles[0]->SetChecked(ui.ShowMinimap.Value);
            if (m_Sliders.size() > 1) m_Sliders[1]->SetValue(ui.ChatOpacity.Value);
            break;
        }
        default: break;
        }
    }

    void SettingsMenu::Show()
    {
        m_Visible = true;
        m_Panel->SetVisible(true);
        SyncControlsFromSettings();
    }

    void SettingsMenu::Hide()
    {
        m_Visible = false;
        m_Panel->SetVisible(false);
        // Close any open dropdowns
        for (auto* d : m_Dropdowns)
            if (d->IsOpen()) d->Update(0, 0, false);
    }

    void SettingsMenu::UpdateTabControls(float mouseX, float mouseY, bool lButtonDown)
    {
        // Adjust mouse Y by scroll offset so controls at their build positions
        // receive correct hit-test coordinates
        float adjY = mouseY + m_ScrollOffset;

        // Check if mouse is within the visible content area
        auto& ca = m_Layout.contentArea;
        float contentY = m_Panel->GetY() + ca.offsetY + ca.textMarginY + 30.0f;
        float contentH = ca.height - ca.textMarginY - 30.0f;
        float contentX = m_Panel->GetX() + ca.marginX;
        float contentW = m_Panel->GetW() - ca.marginX * 2.0f;
        bool inVisibleArea = (mouseX >= contentX && mouseX <= contentX + contentW &&
                              mouseY >= contentY && mouseY <= contentY + contentH);

        // Update dropdowns first (open dropdowns accept input anywhere for closing)
        for (auto* d : m_Dropdowns)
        {
            if (d->IsOpen())
                d->Update(mouseX, adjY, lButtonDown);
            else if (inVisibleArea)
                d->Update(mouseX, adjY, lButtonDown);
        }

        // Only update other controls if no dropdown is open
        bool anyDropdownOpen = false;
        for (auto* d : m_Dropdowns)
            if (d->IsOpen()) { anyDropdownOpen = true; break; }

        if (!anyDropdownOpen && inVisibleArea)
        {
            for (auto* s : m_Sliders)
                s->Update(mouseX, adjY, lButtonDown);
            for (auto* t : m_Toggles)
                t->Update(mouseX, adjY, lButtonDown);
        }
    }

    void SettingsMenu::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        if (!m_Visible) return;

        // Handle mouse wheel scroll within content area
        if (Input::ScrollDelta != 0)
        {
            auto& ca = m_Layout.contentArea;
            float contentX = m_Panel->GetX() + ca.marginX;
            float contentY = m_Panel->GetY() + ca.offsetY;
            float contentW = m_Panel->GetW() - ca.marginX * 2.0f;
            float contentH = ca.height;

            if (mouseX >= contentX && mouseX <= contentX + contentW &&
                mouseY >= contentY && mouseY <= contentY + contentH)
            {
                float scrollSpeed = 30.0f;
                m_ScrollOffset -= (Input::ScrollDelta / 120.0f) * scrollSpeed;

                float visibleH = contentH - ca.textMarginY - 30.0f;
                float maxScroll = m_ContentTotalH - visibleH;
                if (maxScroll < 0.0f) maxScroll = 0.0f;
                if (m_ScrollOffset < 0.0f) m_ScrollOffset = 0.0f;
                if (m_ScrollOffset > maxScroll) m_ScrollOffset = maxScroll;

                Input::ScrollDelta = 0;
            }
        }

        m_Panel->Update(mouseX, mouseY, lButtonDown);
        UpdateTabControls(mouseX, mouseY, lButtonDown);
    }

    void SettingsMenu::DrawTabControls()
    {
        auto* rt = m_Renderer->GetD2DRenderTarget();
        if (!rt) return;

        // Clip to the scrollable content area (below tab title)
        auto& ca = m_Layout.contentArea;
        float contentX = m_Panel->GetX() + ca.marginX;
        float contentY = m_Panel->GetY() + ca.offsetY + ca.textMarginY + 30.0f;
        float contentW = m_Panel->GetW() - ca.marginX * 2.0f;
        float contentH = ca.height - ca.textMarginY - 30.0f;

        D2D1_RECT_F clipRect = D2D1::RectF(contentX, contentY,
                                            contentX + contentW, contentY + contentH);
        rt->PushAxisAlignedClip(clipRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        // Draw controls with scroll offset applied
        auto shiftDraw = [&](UIElement* elem) {
            float origY = elem->GetY();
            elem->SetPosition(elem->GetX(), origY - m_ScrollOffset);
            elem->Draw(m_Renderer, m_UI);
            elem->SetPosition(elem->GetX(), origY);
        };

        for (auto* s : m_Sliders)   shiftDraw(s);
        for (auto* t : m_Toggles)   shiftDraw(t);
        for (auto* d : m_Dropdowns) shiftDraw(d);

        rt->PopAxisAlignedClip();
    }

    void SettingsMenu::DrawTabControlOverlays()
    {
        // Draw dropdown expanded lists on top of everything (no clip)
        for (auto* d : m_Dropdowns)
        {
            float origY = d->GetY();
            d->SetPosition(d->GetX(), origY - m_ScrollOffset);
            d->DrawOverlay(m_Renderer, m_UI);
            d->SetPosition(d->GetX(), origY);
        }
    }

    void SettingsMenu::DrawTabContent()
    {
        if (!m_Renderer || !m_UI) return;

        auto& ca = m_Layout.contentArea;

        float panelX = m_Panel->GetX();
        float panelY = m_Panel->GetY();
        float panelW = m_Panel->GetW();

        // Content area below tabs
        float contentX = panelX + ca.marginX;
        float contentY = panelY + ca.offsetY;
        float contentW = panelW - ca.marginX * 2.0f;
        float contentH = ca.height;

        // Content area background (semi-transparent)
        m_Renderer->DrawFilledRectUI(contentX, contentY, contentW, contentH,
                                     ca.bgColor.r, ca.bgColor.g, ca.bgColor.b, ca.bgColor.a * 0.6f);
        m_Renderer->DrawRectUI(contentX, contentY, contentW, contentH,
                               ca.borderColor.r, ca.borderColor.g, ca.borderColor.b, ca.borderColor.a * 0.5f);

        // Active tab indicator
        auto& actC = m_Layout.tabs.activeColor;
        auto& inC  = m_Layout.tabs.inactiveColor;
        int activeIdx = static_cast<int>(m_ActiveTab);
        for (int i = 0; i < TAB_COUNT; i++)
        {
            if (i == activeIdx)
                m_TabButtons[i]->SetLabelColor(actC.r, actC.g, actC.b);
            else
                m_TabButtons[i]->SetLabelColor(inC.r, inC.g, inC.b);
        }

        // Tab title
        float textX = contentX + ca.textMarginX;
        float textY = contentY + ca.textMarginY;
        auto& tc = ca.titleColor;
        const std::wstring activeTabLabel = GetTabLabel(static_cast<SettingsTab>(activeIdx));
        m_UI->DrawTextElement(activeTabLabel, textX, textY, ca.titleFontSize,
                              tc.r, tc.g, tc.b);

        // Draw interactive controls (clipped + scroll-offset applied inside)
        DrawTabControls();

        // Scrollbar indicator
        float visibleH = contentH - ca.textMarginY - 30.0f;
        if (m_ContentTotalH > visibleH && visibleH > 0.0f)
        {
            float scrollTrackX = contentX + contentW - 6.0f;
            float scrollTrackY = contentY + ca.textMarginY + 30.0f;
            float scrollTrackH = visibleH;

            // Track background
            m_Renderer->DrawFilledRectUI(scrollTrackX, scrollTrackY, 4.0f, scrollTrackH,
                                         0.15f, 0.12f, 0.08f, 0.4f);

            // Thumb
            float thumbRatio = visibleH / m_ContentTotalH;
            float thumbH = scrollTrackH * thumbRatio;
            if (thumbH < 20.0f) thumbH = 20.0f;

            float maxScroll = m_ContentTotalH - visibleH;
            float scrollRatio = (maxScroll > 0.0f) ? (m_ScrollOffset / maxScroll) : 0.0f;
            float thumbY = scrollTrackY + scrollRatio * (scrollTrackH - thumbH);

            m_Renderer->DrawFilledRectUI(scrollTrackX, thumbY, 4.0f, thumbH,
                                         0.75f, 0.60f, 0.20f, 0.7f);
        }
    }

    void SettingsMenu::Draw()
    {
        if (!m_Visible || !m_Renderer) return;

        // Dark overlay (reduced opacity for transparency)
        auto& ov = m_Layout.overlay.color;
        m_Renderer->DrawFilledRectUI(0.0f, 0.0f,
            static_cast<float>(m_ViewportW),
            static_cast<float>(m_ViewportH),
            ov.r, ov.g, ov.b, ov.a * 0.4f);

        m_Panel->Draw(m_Renderer, m_UI);
        DrawTabContent();

        // Dropdown overlays must be drawn last (on top)
        DrawTabControlOverlays();
    }
}
