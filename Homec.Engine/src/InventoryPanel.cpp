#include "Homec/Engine/InventoryPanel.h"
#include "Homec/Engine/UIPanel.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/GameDataManager.h"
#include "Homec/Engine/CharacterData.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <filesystem>
#include <sstream>

namespace Homec::Engine
{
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

        // Panel dimensions — screen-relative: right side, vertically centered
        const float panelW = 380.0f;
        const float panelH = 500.0f;
        float panelX = static_cast<float>(m_ViewportW) - panelW - 20.0f;
        float panelY = (static_cast<float>(m_ViewportH) - panelH) * 0.5f;

        m_Panel = new UIPanel();
        m_Panel->Initialize(m_Renderer, panelBg);
        m_Panel->SetPosition(panelX, panelY);
        m_Panel->SetSize(panelW, panelH);
        m_Panel->SetTitle(L"Inventory");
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

        float slotStartY = py + 60.0f;
        float slotX = px + 20.0f;
        float lineH = 36.0f;

        if (m_GameData && m_GameData->IsLoaded())
        {
            const auto& data = m_GameData->GetData();

            for (int i = 0; i < EQUIP_SLOT_COUNT; ++i)
            {
                float y = slotStartY + i * lineH;

                // Slot background
                m_Renderer->DrawFilledRectUI(slotX, y, pw - 40.0f, lineH - 4.0f,
                                             0.05f, 0.03f, 0.01f, 0.6f);
                m_Renderer->DrawRectUI(slotX, y, pw - 40.0f, lineH - 4.0f,
                                       0.4f, 0.32f, 0.10f, 0.8f);

                // Slot label
                m_UI->DrawTextElement(EquipmentSlotName(static_cast<EquipmentSlot>(i)), slotX + 8.0f, y + 6.0f, 14.0f,
                                      0.7f, 0.6f, 0.4f);

                // Check if equipped
                bool equipped = false;
                for (const auto& item : data.Equipment)
                {
                    if (item.SlotType == static_cast<uint8_t>(i))
                    {
                        equipped = true;
                        std::wstringstream ss;
                        if (!item.ItemName.empty())
                            ss << std::wstring(item.ItemName.begin(), item.ItemName.end()) << L"  ";
                        ss << L"ATK:" << item.WeaponDamage << L"  DEF:" << item.Defense;
                        m_UI->DrawTextElement(ss.str(), slotX + 90.0f, y + 6.0f, 14.0f,
                                              0.9f, 0.85f, 0.65f);
                        break;
                    }
                }

                if (!equipped)
                {
                    m_UI->DrawTextElement(L"- Empty -", slotX + 90.0f, y + 6.0f, 14.0f,
                                          0.5f, 0.5f, 0.5f);
                }
            }

            // Equipment summary
            float summaryY = slotStartY + EQUIP_SLOT_COUNT * lineH + 10.0f;
            int totalWeaponDmg = 0;
            int totalDefense = 0;
            for (const auto& item : data.Equipment)
            {
                totalWeaponDmg += item.WeaponDamage;
                totalDefense   += item.Defense;
            }

            std::wstringstream ss;
            ss << L"Total Equipment  ATK: " << totalWeaponDmg << L"  DEF: " << totalDefense;
            m_Renderer->DrawFilledRectUI(slotX, summaryY, pw - 40.0f, 28.0f,
                                         0.08f, 0.06f, 0.02f, 0.7f);
            m_UI->DrawTextElement(ss.str(), slotX + 8.0f, summaryY + 5.0f, 15.0f,
                                  0.95f, 0.85f, 0.45f);
        }
        else
        {
            // Fallback: no data loaded
            m_UI->DrawTextElement(L"No character data loaded.", slotX, slotStartY, 16.0f,
                                  0.6f, 0.6f, 0.6f);
        }
    }
}
