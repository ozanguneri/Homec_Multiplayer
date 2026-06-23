#include "Homec/Engine/StatsPanel.h"
#include "Homec/Engine/UIPanel.h"
#include "Homec/Engine/UIButton.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/GameDataManager.h"
#include "Homec/Engine/NetworkClient.h"
#include "Homec/Engine/CharacterData.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <filesystem>
#include <sstream>

namespace Homec::Engine
{
    StatsPanel::~StatsPanel()
    {
        for (int i = 0; i < STAT_BUTTON_COUNT; ++i)
            delete m_StatButtons[i];
        delete m_Panel;
    }

    void StatsPanel::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                                int viewportW, int viewportH)
    {
        m_Renderer  = renderer;
        m_UI        = ui;
        m_ViewportW = viewportW;
        m_ViewportH = viewportH;

        BuildUI();
    }

    void StatsPanel::BuildUI()
    {
        namespace fs = std::filesystem;
        fs::path assets = fs::path(m_Renderer->GetAssetsPath());
        fs::path uiDir  = assets / L"UI";

        std::wstring panelBg = (uiDir / L"Panels" / L"stats_panel.png").wstring();

        // Panel dimensions — screen-relative: center-left
        const float panelW = 400.0f;
        const float panelH = 440.0f;
        float panelX = static_cast<float>(m_ViewportW) * 0.15f;
        float panelY = (static_cast<float>(m_ViewportH) - panelH) * 0.5f;

        m_Panel = new UIPanel();
        m_Panel->Initialize(m_Renderer, panelBg);
        m_Panel->SetPosition(panelX, panelY);
        m_Panel->SetSize(panelW, panelH);
        m_Panel->SetTitle(L"Survival Status");
        m_Panel->SetVisible(false);

        // Create + buttons for each stat
        std::wstring btnN = (uiDir / L"Buttons" / L"btn_green.png").wstring();
        std::wstring btnH = (uiDir / L"Buttons" / L"btn_green_hover.png").wstring();
        std::wstring btnP = (uiDir / L"Buttons" / L"btn_green_pressed.png").wstring();

        const float btnW = 36.0f;
        const float btnH2 = 28.0f;
        const float rowStartY = panelY + 100.0f;
        const float rowH = 38.0f;
        float btnX = panelX + panelW - btnW - 25.0f;

        for (int i = 0; i < STAT_BUTTON_COUNT; ++i)
        {
            m_StatButtons[i] = new UIButton();
            m_StatButtons[i]->Initialize(m_Renderer, btnN, btnH, btnP);
            m_StatButtons[i]->SetSize(btnW, btnH2);
            m_StatButtons[i]->SetPosition(btnX, rowStartY + i * rowH);
            m_StatButtons[i]->SetLabel(L"+");
            m_StatButtons[i]->SetFontSize(16.0f);
            m_StatButtons[i]->SetLabelColor(1.0f, 1.0f, 1.0f);
            m_StatButtons[i]->SetVisible(false);

            uint8_t statType = static_cast<uint8_t>(i);
            m_StatButtons[i]->SetOnClick([this, statType]() {
                OnAllocateStat(statType);
            });

            m_Panel->AddChild(m_StatButtons[i]);
        }
    }

    void StatsPanel::OnAllocateStat(uint8_t statType)
    {
        if (!m_Network || !m_GameData) return;

        const auto& stats = m_GameData->GetStats();
        if (stats.StatPoints <= 0) return;

        m_Network->SendAllocateStat(statType, 1);
    }

    void StatsPanel::Show()
    {
        m_Visible = true;
        if (m_Panel) m_Panel->SetVisible(true);
        for (int i = 0; i < STAT_BUTTON_COUNT; ++i)
            if (m_StatButtons[i]) m_StatButtons[i]->SetVisible(true);
    }

    void StatsPanel::Hide()
    {
        m_Visible = false;
        if (m_Panel) m_Panel->SetVisible(false);
        for (int i = 0; i < STAT_BUTTON_COUNT; ++i)
            if (m_StatButtons[i]) m_StatButtons[i]->SetVisible(false);
    }

    void StatsPanel::Toggle()
    {
        if (m_Visible) Hide();
        else           Show();
    }

    void StatsPanel::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        if (!m_Visible || !m_Panel) return;
        m_Panel->Update(mouseX, mouseY, lButtonDown);
    }

    void StatsPanel::Draw()
    {
        if (!m_Visible || !m_Renderer || !m_Panel) return;

        m_Panel->Draw(m_Renderer, m_UI);

        float px = m_Panel->GetX();
        float py = m_Panel->GetY();
        float pw = m_Panel->GetW();

        float labelX   = px + 25.0f;
        float valueX   = px + 160.0f;
        float rowStart = py + 100.0f;
        float rowH     = 38.0f;

        static const wchar_t* statLabels[] = {
            L"STR", L"DEX", L"INT", L"HP Points", L"MP Points"
        };

        if (m_GameData && m_GameData->IsLoaded())
        {
            const auto& stats = m_GameData->GetStats();

            // Level & EXP header
            float headerY = py + 52.0f;
            m_Renderer->DrawFilledRectUI(labelX - 5.0f, headerY, pw - 50.0f, 38.0f,
                                         0.06f, 0.04f, 0.02f, 0.6f);
            m_Renderer->DrawRectUI(labelX - 5.0f, headerY, pw - 50.0f, 38.0f,
                                   0.5f, 0.4f, 0.15f, 0.7f);

            std::wstringstream lvlSs;
            lvlSs << L"Level: " << m_GameData->GetLevel()
                  << L"    EXP: " << m_GameData->GetExpProgressInLevel()
                  << L" / " << m_GameData->GetExpRequiredForCurrentLevel();
            m_UI->DrawTextElement(lvlSs.str(), labelX, headerY + 10.0f, 16.0f,
                                  0.95f, 0.90f, 0.55f);

            int32_t statValues[] = {
                stats.STR, stats.DEX, stats.INT,
                stats.HPPoints, stats.MPPoints
            };

            for (int i = 0; i < STAT_BUTTON_COUNT; ++i)
            {
                float y = rowStart + i * rowH;

                // Row background
                m_Renderer->DrawFilledRectUI(labelX - 5.0f, y - 2.0f, pw - 50.0f, rowH - 4.0f,
                                             0.05f, 0.03f, 0.01f, 0.5f);

                // Label
                m_UI->DrawTextElement(statLabels[i], labelX, y + 4.0f, 16.0f,
                                      0.85f, 0.75f, 0.50f);

                // Value
                std::wstring val = std::to_wstring(statValues[i]);
                m_UI->DrawTextElement(val, valueX, y + 4.0f, 16.0f,
                                      0.95f, 0.92f, 0.80f);

                // Enable/disable + button based on remaining stat points
                if (m_StatButtons[i])
                    m_StatButtons[i]->SetVisible(m_Visible && stats.StatPoints > 0);
            }

            // Remaining stat points
            float summaryY = rowStart + STAT_BUTTON_COUNT * rowH + 12.0f;
            m_Renderer->DrawFilledRectUI(labelX - 5.0f, summaryY, pw - 50.0f, 32.0f,
                                         0.08f, 0.06f, 0.02f, 0.65f);

            std::wstringstream ss;
            ss << L"Stat Points: " << stats.StatPoints;
            m_UI->DrawTextElement(ss.str(), labelX, summaryY + 6.0f, 18.0f,
                                  0.95f, 0.85f, 0.45f);

            // Combat totals
            float combatY = summaryY + 40.0f;
            m_Renderer->DrawFilledRectUI(labelX - 5.0f, combatY, pw - 50.0f, 92.0f,
                                         0.04f, 0.03f, 0.01f, 0.5f);
            m_Renderer->DrawRectUI(labelX - 5.0f, combatY, pw - 50.0f, 92.0f,
                                   0.4f, 0.32f, 0.10f, 0.6f);

            m_UI->DrawTextElement(L"Combat Stats", labelX, combatY + 4.0f, 16.0f,
                                  0.95f, 0.85f, 0.45f);

            std::wstringstream atk;
            atk << L"ATK: " << m_GameData->GetAttack()
                << L"    DEF: " << m_GameData->GetDefense();
            m_UI->DrawTextElement(atk.str(), labelX, combatY + 26.0f, 14.0f,
                                  0.85f, 0.82f, 0.70f);

            std::wstringstream hpmp;
            hpmp << L"HP: " << m_GameData->GetCurrentHP() << L"/" << m_GameData->GetTotalHP()
                 << L"    MP: " << m_GameData->GetCurrentMP() << L"/" << m_GameData->GetTotalMP();
            m_UI->DrawTextElement(hpmp.str(), labelX, combatY + 46.0f, 14.0f,
                                  0.85f, 0.82f, 0.70f);

            auto clamp01 = [](float v)
            {
                if (v < 0.0f) return 0.0f;
                if (v > 1.0f) return 1.0f;
                return v;
            };

            auto drawVital = [&](const wchar_t* label,
                                 int32_t value,
                                 float normalized,
                                 float x,
                                 float y,
                                 float r,
                                 float g,
                                 float b,
                                 const wchar_t* suffix = L"")
            {
                const float barX = x + 58.0f;
                const float barW = 66.0f;
                const float barH = 7.0f;
                const float fillW = barW * clamp01(normalized);

                m_UI->DrawTextElement(label, x, y - 2.0f, 11.0f,
                                      0.78f, 0.82f, 0.72f);
                m_Renderer->DrawFilledRectUI(barX, y + 2.0f, barW, barH,
                                             0.05f, 0.06f, 0.05f, 0.75f);
                m_Renderer->DrawFilledRectUI(barX, y + 2.0f, fillW, barH,
                                             r, g, b, 0.86f);
                m_Renderer->DrawRectUI(barX, y + 2.0f, barW, barH,
                                       0.22f, 0.24f, 0.20f, 0.85f);

                std::wstring valueText = std::to_wstring(value) + suffix;
                m_UI->DrawTextElement(valueText, barX + barW + 6.0f, y - 2.0f, 11.0f,
                                      0.88f, 0.88f, 0.80f);
            };

            const int32_t hunger = m_GameData->GetHunger();
            const int32_t thirst = m_GameData->GetThirst();
            const int32_t stamina = m_GameData->GetStamina();
            const int32_t temp = m_GameData->GetTemperature();
            const float tempNorm = clamp01((static_cast<float>(temp) + 20.0f) / 70.0f);
            const bool cold = temp < 5;
            const bool hot = temp > 35;

            drawVital(L"Hunger", hunger, static_cast<float>(hunger) / 100.0f,
                      labelX, combatY + 66.0f, 0.78f, 0.56f, 0.24f);
            drawVital(L"Thirst", thirst, static_cast<float>(thirst) / 100.0f,
                      labelX + 168.0f, combatY + 66.0f, 0.28f, 0.58f, 0.95f);
            drawVital(L"Stamina", stamina, static_cast<float>(stamina) / 100.0f,
                      labelX, combatY + 80.0f, 0.35f, 0.76f, 0.38f);
            drawVital(L"Temp", temp, tempNorm,
                      labelX + 168.0f, combatY + 80.0f,
                      hot ? 0.95f : (cold ? 0.30f : 0.60f),
                      hot ? 0.38f : (cold ? 0.55f : 0.78f),
                      hot ? 0.18f : (cold ? 0.95f : 0.46f),
                      L"C");
        }
        else
        {
            m_UI->DrawTextElement(L"No character data loaded.", labelX, rowStart, 16.0f,
                                  0.6f, 0.6f, 0.6f);
        }
    }
}
