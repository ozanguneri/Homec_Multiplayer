#include "Homec/Engine/UISlider.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace Homec::Engine
{
    void UISlider::SetValue(float val)
    {
        if (val < m_Min) val = m_Min;
        if (val > m_Max) val = m_Max;
        m_Value = val;
    }

    float UISlider::ValueToNorm() const
    {
        if (m_Max <= m_Min) return 0.0f;
        return (m_Value - m_Min) / (m_Max - m_Min);
    }

    void UISlider::NormToValue(float norm)
    {
        if (norm < 0.0f) norm = 0.0f;
        if (norm > 1.0f) norm = 1.0f;
        float newVal = m_Min + norm * (m_Max - m_Min);

        // Snap to 2 decimal places
        newVal = std::roundf(newVal * 100.0f) / 100.0f;

        if (newVal != m_Value)
        {
            m_Value = newVal;
            if (m_OnChange) m_OnChange(m_Value);
        }
    }

    float UISlider::GetTrackX() const
    {
        // Label takes ~40% of width, track takes the rest
        return m_X + m_W * 0.42f;
    }

    float UISlider::GetTrackW() const
    {
        return m_W * 0.50f;
    }

    void UISlider::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        if (!m_Visible) return;

        float trackX = GetTrackX();
        float trackW = GetTrackW();
        float trackH = 10.0f;
        float trackY = m_Y + (m_H - trackH) * 0.5f;

        // Expanded hit area for easier interaction
        float hitPadY = 8.0f;
        bool inTrackArea = mouseX >= trackX && mouseX <= trackX + trackW &&
                           mouseY >= trackY - hitPadY && mouseY <= trackY + trackH + hitPadY;

        if (lButtonDown)
        {
            if (m_Dragging || inTrackArea)
            {
                m_Dragging = true;
                float norm = (mouseX - trackX) / trackW;
                NormToValue(norm);
            }
        }
        else
        {
            m_Dragging = false;
        }
    }

    void UISlider::Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui)
    {
        if (!m_Visible || !renderer || !ui) return;

        float trackX = GetTrackX();
        float trackW = GetTrackW();
        float trackH = 10.0f;
        float trackY = m_Y + (m_H - trackH) * 0.5f;

        // Label on the left
        if (!m_Label.empty())
            ui->DrawTextElement(m_Label, m_X, m_Y + (m_H - m_FontSize) * 0.5f,
                                m_FontSize, m_LabelR, m_LabelG, m_LabelB, m_LabelA);

        // Track background
        renderer->DrawFilledRectUI(trackX, trackY, trackW, trackH,
                                   m_TrackR, m_TrackG, m_TrackB, m_TrackA);

        // Filled portion
        float norm = ValueToNorm();
        float fillW = trackW * norm;
        if (fillW > 0.5f)
            renderer->DrawFilledRectUI(trackX, trackY, fillW, trackH,
                                       m_FillR, m_FillG, m_FillB, m_FillA);

        // Thumb
        float thumbW = 14.0f;
        float thumbH = 20.0f;
        float thumbX = trackX + fillW - thumbW * 0.5f;
        float thumbY = trackY + (trackH - thumbH) * 0.5f;
        renderer->DrawFilledRectUI(thumbX, thumbY, thumbW, thumbH,
                                   m_ThumbR, m_ThumbG, m_ThumbB, m_ThumbA);

        // Value text on the right
        int displayVal = static_cast<int>(std::roundf(norm * 100.0f));
        std::wstring valStr = std::to_wstring(displayVal) + L"%";
        float valX = trackX + trackW + 8.0f;
        ui->DrawTextElement(valStr, valX, m_Y + (m_H - m_FontSize) * 0.5f,
                            m_FontSize, m_LabelR, m_LabelG, m_LabelB, m_LabelA);

        // Debug hit-area
        if (m_DebugDraw)
        {
            renderer->DrawRectUI(trackX, trackY - 8.0f, trackW, trackH + 16.0f,
                                 0.0f, 1.0f, 0.4f, 0.6f);
            renderer->DrawRectUI(m_X, m_Y, m_W, m_H,
                                 0.0f, 0.5f, 1.0f, 0.4f);
        }
    }
}
