#include "Homec/Engine/LootBoxPanel.h"
#include "Homec/Engine/NetworkClient.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"

#include <algorithm>
#include <sstream>

namespace Homec::Engine
{
    void LootBoxPanel::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                                  int viewportW, int viewportH)
    {
        m_Renderer = renderer;
        m_UI = ui;
        m_ViewportW = viewportW;
        m_ViewportH = viewportH;
    }

    void LootBoxPanel::Open(uint32_t lootBoxEntityId,
                            const std::array<LootBoxUISlot, 6>& slots,
                            uint32_t remainingLifetimeMs)
    {
        m_LootBoxEntityId = lootBoxEntityId;
        m_Slots = slots;
        m_RemainingLifetimeMs = remainingLifetimeMs;
        m_Visible = true;
    }

    void LootBoxPanel::ApplySlotUpdate(uint32_t lootBoxEntityId, const LootBoxUISlot& slot)
    {
        if (lootBoxEntityId != m_LootBoxEntityId || slot.SlotIndex >= m_Slots.size())
            return;
        m_Slots[slot.SlotIndex] = slot;
    }

    void LootBoxPanel::CloseIfEntity(uint32_t lootBoxEntityId)
    {
        if (lootBoxEntityId == m_LootBoxEntityId)
            Hide();
    }

    void LootBoxPanel::Hide()
    {
        m_Visible = false;
        m_LootBoxEntityId = 0;
        m_MouseWasDown = false;
    }

    std::wstring LootBoxPanel::RarityLabel(uint8_t rarity)
    {
        switch (rarity)
        {
        case 1: return L"Common";
        case 2: return L"Uncommon";
        case 3: return L"Rare";
        case 4: return L"Epic";
        case 5: return L"Legendary";
        default: return L"";
        }
    }

    void LootBoxPanel::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        if (!m_Visible)
        {
            m_MouseWasDown = lButtonDown;
            return;
        }

        const bool clicked = lButtonDown && !m_MouseWasDown;
        m_MouseWasDown = lButtonDown;
        if (!clicked || !m_Network || !m_Network->IsConnected())
            return;

        const float panelW = 420.0f;
        const float panelH = 300.0f;
        const float panelX = (static_cast<float>(m_ViewportW) - panelW) * 0.5f;
        const float panelY = (static_cast<float>(m_ViewportH) - panelH) * 0.55f;
        const float slotW = 120.0f;
        const float slotH = 72.0f;
        const float gap = 12.0f;
        const float startX = panelX + 24.0f;
        const float startY = panelY + 62.0f;

        for (int i = 0; i < 6; ++i)
        {
            const int col = i % 3;
            const int row = i / 3;
            const float x = startX + col * (slotW + gap);
            const float y = startY + row * (slotH + gap);
            if (mouseX >= x && mouseX <= x + slotW && mouseY >= y && mouseY <= y + slotH)
            {
                if (m_Slots[i].ItemTemplateId != 0 && !m_Slots[i].IsClaimed)
                    m_Network->SendClaimLootBoxSlot(m_LootBoxEntityId, static_cast<uint8_t>(i));
                return;
            }
        }

        const float takeAllX = panelX + panelW - 136.0f;
        const float takeAllY = panelY + panelH - 52.0f;
        if (mouseX >= takeAllX && mouseX <= takeAllX + 112.0f &&
            mouseY >= takeAllY && mouseY <= takeAllY + 32.0f)
        {
            m_Network->SendClaimAllLootBox(m_LootBoxEntityId);
            return;
        }

        const float closeX = panelX + panelW - 36.0f;
        const float closeY = panelY + 14.0f;
        if (mouseX >= closeX && mouseX <= closeX + 22.0f &&
            mouseY >= closeY && mouseY <= closeY + 22.0f)
            Hide();
    }

    void LootBoxPanel::Draw()
    {
        if (!m_Visible || !m_Renderer || !m_UI)
            return;

        const float panelW = 420.0f;
        const float panelH = 300.0f;
        const float panelX = (static_cast<float>(m_ViewportW) - panelW) * 0.5f;
        const float panelY = (static_cast<float>(m_ViewportH) - panelH) * 0.55f;

        m_Renderer->DrawFilledRectUI(panelX, panelY, panelW, panelH, 0.05f, 0.06f, 0.08f, 0.94f);
        m_Renderer->DrawRectUI(panelX, panelY, panelW, panelH, 0.72f, 0.56f, 0.18f, 1.0f);
        m_Renderer->DrawRectUI(panelX + 1.0f, panelY + 1.0f, panelW - 2.0f, panelH - 2.0f,
                               0.95f, 0.78f, 0.35f, 0.45f);
        m_UI->DrawTextElement(L"Loot Box", panelX + 24.0f, panelY + 20.0f, 22.0f,
                              0.96f, 0.84f, 0.46f, 1.0f);
        m_UI->DrawTextElement(L"x", panelX + panelW - 31.0f, panelY + 12.0f, 20.0f,
                              0.8f, 0.72f, 0.55f, 1.0f);

        const uint32_t seconds = (m_RemainingLifetimeMs + 999u) / 1000u;
        std::wstring ttl = L"Expires in " + std::to_wstring(seconds) + L"s";
        m_UI->DrawTextElement(ttl, panelX + 250.0f, panelY + 24.0f, 14.0f,
                              0.7f, 0.76f, 0.84f, 1.0f);

        const float slotW = 120.0f;
        const float slotH = 72.0f;
        const float gap = 12.0f;
        const float startX = panelX + 24.0f;
        const float startY = panelY + 62.0f;

        for (int i = 0; i < 6; ++i)
        {
            const int col = i % 3;
            const int row = i / 3;
            const float x = startX + col * (slotW + gap);
            const float y = startY + row * (slotH + gap);
            const auto& slot = m_Slots[i];
            const bool filled = slot.ItemTemplateId != 0 && !slot.IsClaimed;

            m_Renderer->DrawFilledRectUI(x, y, slotW, slotH,
                                         filled ? 0.10f : 0.035f,
                                         filled ? 0.095f : 0.04f,
                                         filled ? 0.07f : 0.05f,
                                         0.92f);
            m_Renderer->DrawRectUI(x, y, slotW, slotH,
                                   filled ? 0.65f : 0.22f,
                                   filled ? 0.48f : 0.24f,
                                   filled ? 0.16f : 0.28f,
                                   0.9f);

            if (!filled)
            {
                m_UI->DrawTextElement(L"Empty", x + 38.0f, y + 25.0f, 14.0f,
                                      0.44f, 0.48f, 0.54f, 1.0f);
                continue;
            }

            m_Renderer->DrawFilledRectUI(x + 8.0f, y + 10.0f, 36.0f, 36.0f,
                                         0.18f, 0.17f, 0.12f, 1.0f);
            m_Renderer->DrawRectUI(x + 8.0f, y + 10.0f, 36.0f, 36.0f,
                                   0.78f, 0.62f, 0.22f, 1.0f);

            std::wstring name = L"Item #" + std::to_wstring(slot.ItemTemplateId);
            std::wstring qty = L"x" + std::to_wstring(slot.Quantity);
            m_UI->DrawTextElement(name, x + 52.0f, y + 10.0f, 13.0f,
                                  0.92f, 0.88f, 0.74f, 1.0f);
            m_UI->DrawTextElement(qty, x + 52.0f, y + 29.0f, 13.0f,
                                  0.76f, 0.82f, 0.88f, 1.0f);

            const std::wstring rarity = RarityLabel(slot.Rarity);
            if (!rarity.empty())
                m_UI->DrawTextElement(rarity, x + 10.0f, y + 52.0f, 12.0f,
                                      0.58f, 0.74f, 0.95f, 1.0f);
        }

        const float takeAllX = panelX + panelW - 136.0f;
        const float takeAllY = panelY + panelH - 52.0f;
        m_Renderer->DrawFilledRectUI(takeAllX, takeAllY, 112.0f, 32.0f,
                                     0.18f, 0.13f, 0.04f, 0.96f);
        m_Renderer->DrawRectUI(takeAllX, takeAllY, 112.0f, 32.0f,
                               0.76f, 0.58f, 0.18f, 1.0f);
        m_UI->DrawTextElement(L"Take All", takeAllX + 23.0f, takeAllY + 7.0f, 15.0f,
                              0.98f, 0.88f, 0.56f, 1.0f);
    }
}
