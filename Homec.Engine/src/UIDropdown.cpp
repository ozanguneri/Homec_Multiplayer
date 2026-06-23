#include "Homec/Engine/UIDropdown.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <algorithm>

namespace Homec::Engine
{
    const std::wstring UIDropdown::s_Empty;

    void UIDropdown::SetSelectedIndex(int idx)
    {
        if (idx >= 0 && idx < static_cast<int>(m_Options.size()))
            m_SelectedIndex = idx;
    }

    const std::wstring& UIDropdown::GetSelectedText() const
    {
        if (m_SelectedIndex >= 0 && m_SelectedIndex < static_cast<int>(m_Options.size()))
            return m_Options[m_SelectedIndex];
        return s_Empty;
    }

    void UIDropdown::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        if (!m_Visible) return;

        float boxX = GetBoxX();
        float boxW = GetBoxW();
        float boxH = m_H;
        float boxY = m_Y;

        bool inBox = mouseX >= boxX && mouseX <= boxX + boxW &&
                     mouseY >= boxY && mouseY <= boxY + boxH;

        if (m_Open)
        {
            // Check if mouse is over any option
            float itemH = GetItemH();
            float listY = boxY + boxH;
            int count = static_cast<int>(m_Options.size());
            m_HoverIdx = -1;

            for (int i = 0; i < count; i++)
            {
                float iy = listY + i * itemH;
                if (mouseX >= boxX && mouseX <= boxX + boxW &&
                    mouseY >= iy && mouseY <= iy + itemH)
                {
                    m_HoverIdx = i;
                    break;
                }
            }

            if (lButtonDown && !m_WasDown)
            {
                if (m_HoverIdx >= 0)
                {
                    m_SelectedIndex = m_HoverIdx;
                    m_Open = false;
                    if (m_OnChange) m_OnChange(m_SelectedIndex);
                }
                else if (!inBox)
                {
                    m_Open = false;
                }
            }
        }
        else
        {
            if (lButtonDown && !m_WasDown && inBox)
            {
                m_Open = true;
            }
        }

        m_WasDown = lButtonDown;
    }

    void UIDropdown::Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui)
    {
        if (!m_Visible || !renderer || !ui) return;

        // Label on the left
        if (!m_Label.empty())
            ui->DrawTextElement(m_Label, m_X, m_Y + (m_H - m_FontSize) * 0.5f,
                                m_FontSize, m_LabelR, m_LabelG, m_LabelB, m_LabelA);

        // Dropdown box (closed state)
        float boxX = GetBoxX();
        float boxW = GetBoxW();
        float boxH = m_H;
        float boxY = m_Y;

        renderer->DrawFilledRectUI(boxX, boxY, boxW, boxH, m_BoxR, m_BoxG, m_BoxB, m_BoxA);
        renderer->DrawRectUI(boxX, boxY, boxW, boxH, 0.50f, 0.42f, 0.25f, 0.7f);

        // Selected text
        if (m_SelectedIndex >= 0 && m_SelectedIndex < static_cast<int>(m_Options.size()))
        {
            ui->DrawTextElement(m_Options[m_SelectedIndex],
                                boxX + 8.0f, boxY + (boxH - m_FontSize) * 0.5f,
                                m_FontSize, m_LabelR, m_LabelG, m_LabelB, m_LabelA);
        }

        // Arrow indicator
        float arrowX = boxX + boxW - 18.0f;
        float arrowY = boxY + (boxH - m_FontSize) * 0.5f;
        ui->DrawTextElement(m_Open ? L"\x25B2" : L"\x25BC",
                            arrowX, arrowY, m_FontSize,
                            0.7f, 0.65f, 0.50f, 1.0f);

        // Debug
        if (m_DebugDraw)
        {
            renderer->DrawRectUI(boxX, boxY, boxW, boxH, 0.0f, 1.0f, 0.4f, 0.8f);
            renderer->DrawRectUI(m_X, m_Y, m_W, m_H, 0.0f, 0.5f, 1.0f, 0.4f);
        }
    }

    void UIDropdown::DrawOverlay(Homec::Renderer::DX11Renderer* renderer, UISystem* ui)
    {
        if (!m_Visible || !m_Open || !renderer || !ui) return;

        float boxX = GetBoxX();
        float boxW = GetBoxW();
        float boxH = m_H;
        float boxY = m_Y;

        float itemH = GetItemH();
        float listY = boxY + boxH;
        int count = static_cast<int>(m_Options.size());
        float listH = count * itemH;

        // Background
        renderer->DrawFilledRectUI(boxX, listY, boxW, listH,
                                   0.08f, 0.06f, 0.04f, 0.95f);
        renderer->DrawRectUI(boxX, listY, boxW, listH,
                             0.50f, 0.42f, 0.25f, 0.7f);

        // Items
        for (int i = 0; i < count; i++)
        {
            float iy = listY + i * itemH;

            // Highlight
            if (i == m_HoverIdx)
                renderer->DrawFilledRectUI(boxX, iy, boxW, itemH, m_HlR, m_HlG, m_HlB, m_HlA);

            // Selected marker
            if (i == m_SelectedIndex)
                renderer->DrawFilledRectUI(boxX, iy, 3.0f, itemH,
                                           0.75f, 0.55f, 0.15f, 1.0f);

            ui->DrawTextElement(m_Options[i],
                                boxX + 10.0f, iy + (itemH - m_FontSize) * 0.5f,
                                m_FontSize, m_LabelR, m_LabelG, m_LabelB, m_LabelA);
        }
    }
}
