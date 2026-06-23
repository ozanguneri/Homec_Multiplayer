#include "Homec/Engine/CombatLog.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"

#include <algorithm>

using namespace Homec::Engine;

CombatLog::CombatLog() = default;
CombatLog::~CombatLog() = default;

void CombatLog::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                           int viewportW, int viewportH)
{
    m_Renderer  = renderer;
    m_UI        = ui;
    m_ViewportW = viewportW;
    m_ViewportH = viewportH;

    // Bottom-right position with some margin
    m_PanelW = 350.0f;
    m_PanelH = 200.0f;
    m_PanelX = (float)viewportW - m_PanelW - 10.0f;
    m_PanelY = (float)viewportH - m_PanelH - 10.0f;
}

void CombatLog::AddMessage(const std::wstring& text, float r, float g, float b)
{
    CombatLogEntry entry;
    entry.Text = text;
    entry.R = r;
    entry.G = g;
    entry.B = b;
    m_Entries.push_back(entry);

    if (m_Entries.size() > MAX_ENTRIES)
        m_Entries.pop_front();

    // Auto-scroll to bottom
    int totalLines = static_cast<int>(m_Entries.size());
    int visibleLines = static_cast<int>(m_PanelH / m_LineHeight);
    m_ScrollOffset = (std::max)(0, totalLines - visibleLines);
}

void CombatLog::Update(int scrollDelta)
{
    if (scrollDelta == 0) return;

    int totalLines = static_cast<int>(m_Entries.size());
    int visibleLines = static_cast<int>(m_PanelH / m_LineHeight);
    int maxScroll = (std::max)(0, totalLines - visibleLines);

    m_ScrollOffset -= scrollDelta;
    m_ScrollOffset = (std::max)(0, (std::min)(m_ScrollOffset, maxScroll));
}

void CombatLog::Draw()
{
    if (!m_Renderer || !m_UI) return;

    // Semi-transparent background
    m_Renderer->DrawFilledRectUI(m_PanelX, m_PanelY, m_PanelW, m_PanelH,
                                 0.0f, 0.0f, 0.0f, 0.55f);
    // Gold border
    m_Renderer->DrawRectUI(m_PanelX, m_PanelY, m_PanelW, m_PanelH,
                           0.8f, 0.7f, 0.2f, 0.8f);

    // Title
    m_UI->DrawTextElement(L"Combat Log", m_PanelX + 8.0f, m_PanelY + 2.0f,
                          14.0f, 0.9f, 0.8f, 0.3f);

    // Draw entries (clipped to panel area)
    float textStartY = m_PanelY + 22.0f;
    float textAreaH  = m_PanelH - 26.0f;
    int visibleLines = static_cast<int>(textAreaH / m_LineHeight);

    int startIdx = m_ScrollOffset;
    int endIdx   = (std::min)(startIdx + visibleLines, static_cast<int>(m_Entries.size()));

    for (int i = startIdx; i < endIdx; i++)
    {
        float y = textStartY + (float)(i - startIdx) * m_LineHeight;
        if (y + m_LineHeight > m_PanelY + m_PanelH) break;

        const auto& entry = m_Entries[i];
        m_UI->DrawTextElement(entry.Text, m_PanelX + 8.0f, y,
                              13.0f, entry.R, entry.G, entry.B);
    }

    // Scroll indicator
    int totalLines = static_cast<int>(m_Entries.size());
    if (totalLines > visibleLines)
    {
        float barH = m_PanelH - 26.0f;
        float thumbH = (std::max)(20.0f, barH * (float)visibleLines / (float)totalLines);
        int maxScroll = totalLines - visibleLines;
        float thumbY = textStartY + (barH - thumbH) * ((float)m_ScrollOffset / (float)maxScroll);
        float barX = m_PanelX + m_PanelW - 8.0f;

        m_Renderer->DrawFilledRectUI(barX, textStartY, 4.0f, barH, 0.2f, 0.2f, 0.2f, 0.4f);
        m_Renderer->DrawFilledRectUI(barX, thumbY, 4.0f, thumbH, 0.7f, 0.6f, 0.2f, 0.7f);
    }
}
