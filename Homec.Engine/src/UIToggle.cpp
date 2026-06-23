#include "Homec/Engine/UIToggle.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"

namespace Homec::Engine
{
    void UIToggle::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        if (!m_Visible) return;

        // Toggle box area (right side of label)
        float boxX = m_X + m_W * 0.42f;
        float boxW = 40.0f;
        float boxH = 22.0f;
        float boxY = m_Y + (m_H - boxH) * 0.5f;

        bool inBox = mouseX >= boxX && mouseX <= boxX + boxW &&
                     mouseY >= boxY && mouseY <= boxY + boxH;

        if (lButtonDown && !m_WasDown && inBox)
        {
            m_Checked = !m_Checked;
            if (m_OnChange) m_OnChange(m_Checked);
        }

        m_WasDown = lButtonDown;
    }

    void UIToggle::Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui)
    {
        if (!m_Visible || !renderer || !ui) return;

        // Label on the left
        if (!m_Label.empty())
            ui->DrawTextElement(m_Label, m_X, m_Y + (m_H - m_FontSize) * 0.5f,
                                m_FontSize, m_LabelR, m_LabelG, m_LabelB, m_LabelA);

        // Toggle box
        float boxX = m_X + m_W * 0.42f;
        float boxW = 40.0f;
        float boxH = 22.0f;
        float boxY = m_Y + (m_H - boxH) * 0.5f;

        if (m_Checked)
        {
            // ON background
            renderer->DrawFilledRectUI(boxX, boxY, boxW, boxH, m_OnR, m_OnG, m_OnB, 0.9f);
            // Thumb on right
            float thumbW = boxW * 0.45f;
            renderer->DrawFilledRectUI(boxX + boxW - thumbW - 2.0f, boxY + 2.0f,
                                       thumbW, boxH - 4.0f,
                                       0.95f, 0.95f, 0.90f, 1.0f);
        }
        else
        {
            // OFF background
            renderer->DrawFilledRectUI(boxX, boxY, boxW, boxH, m_OffR, m_OffG, m_OffB, 0.9f);
            // Thumb on left
            float thumbW = boxW * 0.45f;
            renderer->DrawFilledRectUI(boxX + 2.0f, boxY + 2.0f,
                                       thumbW, boxH - 4.0f,
                                       0.65f, 0.60f, 0.55f, 1.0f);
        }

        // Border
        renderer->DrawRectUI(boxX, boxY, boxW, boxH, 0.50f, 0.42f, 0.25f, 0.8f);

        // Status text
        const wchar_t* statusText = m_Checked ? L"ON" : L"OFF";
        float textX = boxX + boxW + 8.0f;
        ui->DrawTextElement(statusText, textX, m_Y + (m_H - m_FontSize) * 0.5f,
                            m_FontSize,
                            m_Checked ? 0.4f : 0.6f,
                            m_Checked ? 0.9f : 0.5f,
                            m_Checked ? 0.4f : 0.5f,
                            1.0f);

        // Debug
        if (m_DebugDraw)
        {
            renderer->DrawRectUI(boxX, boxY, boxW, boxH, 0.0f, 1.0f, 0.4f, 0.8f);
            renderer->DrawRectUI(m_X, m_Y, m_W, m_H, 0.0f, 0.5f, 1.0f, 0.4f);
        }
    }
}
