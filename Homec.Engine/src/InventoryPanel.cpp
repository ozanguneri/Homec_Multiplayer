#include "Homec/Engine/InventoryPanel.h"
#include "Homec/Engine/UIPanel.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/GameDataManager.h"
#include "Homec/Engine/CharacterData.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <algorithm>
#include <filesystem>
#include <sstream>

namespace Homec::Engine
{
    namespace
    {
        struct UIColor
        {
            float R = 1.0f;
            float G = 1.0f;
            float B = 1.0f;
            float A = 1.0f;
        };

        float Clamp01(float value)
        {
            return (std::max)(0.0f, (std::min)(1.0f, value));
        }

        UIColor SurvivalItemAccent(uint32_t itemTemplateId)
        {
            switch (itemTemplateId)
            {
            case 1001: return { 0.66f, 0.42f, 0.20f, 1.0f }; // Wood
            case 1002: return { 0.48f, 0.55f, 0.58f, 1.0f }; // Stone
            case 1003: return { 0.34f, 0.65f, 0.36f, 1.0f }; // Fiber
            case 1004: return { 0.78f, 0.70f, 0.42f, 1.0f }; // Lashing
            default:   return { 0.56f, 0.58f, 0.52f, 1.0f };
            }
        }

        const wchar_t* SurvivalItemGlyph(uint32_t itemTemplateId)
        {
            switch (itemTemplateId)
            {
            case 1001: return L"W";
            case 1002: return L"S";
            case 1003: return L"F";
            case 1004: return L"L";
            default:   return L"?";
            }
        }

        void DrawSection(Homec::Renderer::DX11Renderer* renderer,
                         float x, float y, float w, float h,
                         const UIColor& accent)
        {
            renderer->DrawFilledRectUI(x, y, w, h, 0.035f, 0.045f, 0.040f, 0.86f);
            renderer->DrawFilledRectUI(x, y, 3.0f, h, accent.R, accent.G, accent.B, 0.85f);
            renderer->DrawRectUI(x, y, w, h, 0.17f, 0.20f, 0.16f, 0.78f);
        }

        void DrawVitalBar(Homec::Renderer::DX11Renderer* renderer,
                          UISystem* ui,
                          const wchar_t* label,
                          int32_t value,
                          int32_t maxValue,
                          float x, float y,
                          float w,
                          const UIColor& fill)
        {
            const float pct = maxValue > 0
                ? Clamp01(static_cast<float>(value) / static_cast<float>(maxValue))
                : 0.0f;

            ui->DrawTextElement(label, x, y - 1.0f, 12.0f, 0.74f, 0.78f, 0.68f, 0.95f);

            const float barX = x + 72.0f;
            const float barY = y + 3.0f;
            const float barW = w - 118.0f;
            renderer->DrawFilledRectUI(barX, barY, barW, 9.0f, 0.08f, 0.10f, 0.09f, 0.88f);
            renderer->DrawFilledRectUI(barX, barY, barW * pct, 9.0f, fill.R, fill.G, fill.B, 0.96f);
            renderer->DrawRectUI(barX, barY, barW, 9.0f, 0.24f, 0.27f, 0.22f, 0.72f);

            std::wstringstream valueText;
            valueText << value;
            ui->DrawTextElement(valueText.str(), x + w - 38.0f, y - 1.0f, 12.0f,
                                0.88f, 0.86f, 0.72f, 0.95f);
        }

        void DrawTemperature(Homec::Renderer::DX11Renderer* renderer,
                             UISystem* ui,
                             int32_t temperature,
                             float x, float y,
                             float w)
        {
            UIColor tempColor = { 0.58f, 0.76f, 0.82f, 1.0f };
            if (temperature <= 5)
                tempColor = { 0.36f, 0.58f, 0.88f, 1.0f };
            else if (temperature >= 32)
                tempColor = { 0.90f, 0.56f, 0.24f, 1.0f };

            renderer->DrawFilledRectUI(x, y, w, 26.0f, 0.06f, 0.07f, 0.06f, 0.88f);
            renderer->DrawFilledRectUI(x, y, 3.0f, 26.0f, tempColor.R, tempColor.G, tempColor.B, 0.94f);
            renderer->DrawRectUI(x, y, w, 26.0f, 0.22f, 0.25f, 0.22f, 0.78f);
            ui->DrawTextElement(L"Temp", x + 10.0f, y + 5.0f, 12.0f,
                                0.70f, 0.75f, 0.68f, 0.95f);

            std::wstringstream tempText;
            tempText << temperature << L" C";
            ui->DrawTextElement(tempText.str(), x + w - 56.0f, y + 5.0f, 12.0f,
                                0.88f, 0.86f, 0.72f, 0.95f);
        }

        void DrawMaterialCard(Homec::Renderer::DX11Renderer* renderer,
                              UISystem* ui,
                              float x, float y,
                              float w, float h,
                              uint32_t itemTemplateId,
                              uint32_t quantity,
                              bool filled)
        {
            renderer->DrawFilledRectUI(x, y, w, h, 0.050f, 0.060f, 0.052f, filled ? 0.92f : 0.55f);
            renderer->DrawRectUI(x, y, w, h, 0.18f, 0.21f, 0.17f, 0.78f);

            if (!filled)
            {
                renderer->DrawFilledRectUI(x + 10.0f, y + 11.0f, 30.0f, 30.0f,
                                           0.11f, 0.12f, 0.10f, 0.75f);
                ui->DrawTextElement(L"Empty", x + 52.0f, y + 17.0f, 13.0f,
                                    0.46f, 0.49f, 0.43f, 0.85f);
                return;
            }

            const UIColor accent = SurvivalItemAccent(itemTemplateId);
            renderer->DrawFilledRectUI(x + 10.0f, y + 11.0f, 30.0f, 30.0f,
                                       accent.R, accent.G, accent.B, 0.92f);
            renderer->DrawRectUI(x + 10.0f, y + 11.0f, 30.0f, 30.0f,
                                 0.78f, 0.74f, 0.54f, 0.55f);
            ui->DrawTextElement(SurvivalItemGlyph(itemTemplateId), x + 19.0f, y + 17.0f, 13.0f,
                                0.08f, 0.09f, 0.07f, 0.96f);
            ui->DrawTextElement(SurvivalItemName(itemTemplateId), x + 52.0f, y + 10.0f, 13.0f,
                                0.88f, 0.86f, 0.72f, 0.96f);

            std::wstringstream qty;
            qty << L"x" << quantity;
            ui->DrawTextElement(qty.str(), x + 52.0f, y + 28.0f, 12.0f,
                                0.60f, 0.74f, 0.58f, 0.94f);
        }

        void DrawContainerRow(Homec::Renderer::DX11Renderer* renderer,
                              UISystem* ui,
                              float x, float y,
                              float w,
                              uint32_t itemTemplateId,
                              uint32_t quantity)
        {
            const UIColor accent = SurvivalItemAccent(itemTemplateId);
            renderer->DrawFilledRectUI(x, y, w, 22.0f, 0.045f, 0.055f, 0.057f, 0.84f);
            renderer->DrawFilledRectUI(x, y, 3.0f, 22.0f, accent.R, accent.G, accent.B, 0.86f);

            std::wstringstream text;
            text << SurvivalItemName(itemTemplateId) << L" x" << quantity;
            ui->DrawTextElement(text.str(), x + 10.0f, y + 4.0f, 12.0f,
                                0.76f, 0.83f, 0.82f, 0.95f);
        }
    }

    InventoryPanel::~InventoryPanel()
    {
        delete m_Panel;
    }

    void InventoryPanel::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                                    int viewportW, int viewportH)
    {
        m_Renderer  = renderer;
        m_UI        = ui;
        m_ViewportW = viewportW;
        m_ViewportH = viewportH;

        BuildUI();
    }

    void InventoryPanel::BuildUI()
    {
        namespace fs = std::filesystem;
        fs::path assets = fs::path(m_Renderer->GetAssetsPath());
        fs::path uiDir  = assets / L"UI";

        std::wstring panelBg = (uiDir / L"Panels" / L"inventory_panel.png").wstring();

        // Panel dimensions: right side, vertically centered.
        const float panelW = 420.0f;
        const float panelH = 660.0f;
        float panelX = static_cast<float>(m_ViewportW) - panelW - 20.0f;
        float panelY = (static_cast<float>(m_ViewportH) - panelH) * 0.5f;

        m_Panel = new UIPanel();
        m_Panel->Initialize(m_Renderer, panelBg);
        m_Panel->SetPosition(panelX, panelY);
        m_Panel->SetSize(panelW, panelH);
        m_Panel->SetTitle(L"Survival Pack");
        m_Panel->SetVisible(false);
    }

    void InventoryPanel::Show()
    {
        m_Visible = true;
        if (m_Panel) m_Panel->SetVisible(true);
    }

    void InventoryPanel::Hide()
    {
        m_Visible = false;
        if (m_Panel) m_Panel->SetVisible(false);
    }

    void InventoryPanel::Toggle()
    {
        if (m_Visible) Hide();
        else           Show();
    }

    void InventoryPanel::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        if (!m_Visible || !m_Panel) return;
        m_Panel->Update(mouseX, mouseY, lButtonDown);
    }

    void InventoryPanel::Draw()
    {
        if (!m_Visible || !m_Renderer || !m_Panel) return;

        m_Panel->Draw(m_Renderer, m_UI);

        // Draw equipment slots as text over the panel
        float px = m_Panel->GetX();
        float py = m_Panel->GetY();
        float pw = m_Panel->GetW();

        const float contentX = px + 20.0f;
        const float contentW = pw - 40.0f;
        float y = py + 58.0f;

        if (m_GameData && m_GameData->IsLoaded())
        {
            const auto& data = m_GameData->GetData();

            DrawSection(m_Renderer, contentX, y, contentW, 118.0f,
                        { 0.45f, 0.68f, 0.43f, 1.0f });
            m_UI->DrawTextElement(L"Vitals", contentX + 14.0f, y + 10.0f, 15.0f,
                                  0.84f, 0.90f, 0.72f, 0.98f);
            DrawVitalBar(m_Renderer, m_UI, L"Hunger", data.SurvivalVitals.Hunger, 100,
                         contentX + 14.0f, y + 36.0f, contentW - 28.0f,
                         { 0.74f, 0.56f, 0.25f, 1.0f });
            DrawVitalBar(m_Renderer, m_UI, L"Thirst", data.SurvivalVitals.Thirst, 100,
                         contentX + 14.0f, y + 62.0f, contentW - 28.0f,
                         { 0.32f, 0.58f, 0.76f, 1.0f });
            DrawVitalBar(m_Renderer, m_UI, L"Stamina", data.SurvivalVitals.Stamina, 100,
                         contentX + 14.0f, y + 88.0f, contentW - 156.0f,
                         { 0.42f, 0.74f, 0.44f, 1.0f });
            DrawTemperature(m_Renderer, m_UI, data.SurvivalVitals.Temperature,
                            contentX + contentW - 130.0f, y + 82.0f, 116.0f);
            y += 130.0f;

            DrawSection(m_Renderer, contentX, y, contentW, 192.0f,
                        { 0.70f, 0.58f, 0.30f, 1.0f });
            m_UI->DrawTextElement(L"Backpack Materials", contentX + 14.0f, y + 10.0f, 15.0f,
                                  0.88f, 0.84f, 0.66f, 0.98f);

            const auto& survivalItems = data.SurvivalInventory;
            const float cardGap = 8.0f;
            const float cardW = (contentW - 28.0f - cardGap) * 0.5f;
            const float cardH = 50.0f;
            const size_t visibleMaterials = (std::min<size_t>)(survivalItems.size(), 6);
            for (size_t i = 0; i < 6; ++i)
            {
                const float cardX = contentX + 14.0f + static_cast<float>(i % 2) * (cardW + cardGap);
                const float cardY = y + 38.0f + static_cast<float>(i / 2) * (cardH + 8.0f);
                if (i < visibleMaterials)
                {
                    const auto& item = survivalItems[i];
                    DrawMaterialCard(m_Renderer, m_UI, cardX, cardY, cardW, cardH,
                                     item.ItemTemplateId, item.Quantity, true);
                }
                else
                {
                    DrawMaterialCard(m_Renderer, m_UI, cardX, cardY, cardW, cardH,
                                     0, 0, false);
                }
            }

            if (survivalItems.size() > visibleMaterials)
            {
                std::wstringstream more;
                more << L"+" << (survivalItems.size() - visibleMaterials) << L" more";
                m_UI->DrawTextElement(more.str(), contentX + contentW - 78.0f, y + 166.0f, 11.0f,
                                      0.60f, 0.70f, 0.56f, 0.92f);
            }
            y += 204.0f;

            DrawSection(m_Renderer, contentX, y, contentW, 124.0f,
                        { 0.36f, 0.61f, 0.72f, 1.0f });
            float containerY = y + 10.0f;
            const auto& activeContainer = data.ActiveContainer;
            if (activeContainer.WorldObjectId != 0)
            {
                std::wstringstream title;
                title << L"Open Container #" << activeContainer.WorldObjectId;
                m_UI->DrawTextElement(title.str(), contentX + 14.0f, containerY, 15.0f,
                                      0.72f, 0.88f, 0.92f, 0.98f);
                containerY += 28.0f;

                if (activeContainer.Slots.empty())
                {
                    m_UI->DrawTextElement(L"Empty", contentX + 16.0f, containerY + 10.0f, 13.0f,
                                          0.48f, 0.54f, 0.54f, 0.88f);
                }
                else
                {
                    const size_t visibleCount = (std::min<size_t>)(activeContainer.Slots.size(), 3);
                    for (size_t i = 0; i < visibleCount; ++i)
                    {
                        const auto& item = activeContainer.Slots[i];
                        DrawContainerRow(m_Renderer, m_UI, contentX + 14.0f,
                                         containerY + static_cast<float>(i) * 25.0f,
                                         contentW - 28.0f,
                                         item.ItemTemplateId,
                                         item.Quantity);
                    }
                    if (activeContainer.Slots.size() > visibleCount)
                    {
                        std::wstringstream more;
                        more << L"+" << (activeContainer.Slots.size() - visibleCount) << L" more";
                        m_UI->DrawTextElement(more.str(), contentX + contentW - 78.0f, y + 100.0f, 11.0f,
                                              0.58f, 0.70f, 0.72f, 0.92f);
                    }
                }
            }
            else
            {
                m_UI->DrawTextElement(L"No container open", contentX + 14.0f, containerY, 15.0f,
                                      0.62f, 0.70f, 0.70f, 0.92f);
            }
            y += 136.0f;

            int totalWeaponDmg = 0;
            int totalDefense = 0;
            size_t equippedCount = 0;
            for (const auto& item : data.Equipment)
            {
                totalWeaponDmg += item.WeaponDamage;
                totalDefense += item.Defense;
                if (item.ItemId != 0)
                    ++equippedCount;
            }

            DrawSection(m_Renderer, contentX, y, contentW, 74.0f,
                        { 0.55f, 0.48f, 0.34f, 1.0f });
            m_UI->DrawTextElement(L"Gear Summary", contentX + 14.0f, y + 10.0f, 14.0f,
                                  0.82f, 0.78f, 0.62f, 0.96f);

            std::wstringstream gear;
            gear << L"Equipped " << equippedCount << L"/" << EQUIP_SLOT_COUNT
                 << L"   ATK " << totalWeaponDmg
                 << L"   DEF " << totalDefense;
            m_UI->DrawTextElement(gear.str(), contentX + 14.0f, y + 34.0f, 13.0f,
                                  0.86f, 0.84f, 0.70f, 0.94f);

            std::wstringstream hp;
            hp << L"HP " << data.Combat.CurrentHP << L"/" << data.Combat.TotalHP;
            m_UI->DrawTextElement(hp.str(), contentX + contentW - 94.0f, y + 34.0f, 13.0f,
                                  0.68f, 0.80f, 0.64f, 0.94f);
        }
        else
        {
            // Fallback: no data loaded
            m_UI->DrawTextElement(L"No character data loaded.", contentX, y, 16.0f,
                                  0.6f, 0.6f, 0.6f);
        }
    }
}
