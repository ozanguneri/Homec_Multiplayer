#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/Input.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <sstream>
#include <iomanip>

using namespace Homec::Engine;

void UISystem::Begin()
{
    if (m_Renderer)
        m_Renderer->BeginUI();
}

void UISystem::End()
{
    if (m_Renderer)
    {
        if (m_CursorBitmap && Input::IsWindowFocused())
        {
            float cx = static_cast<float>(Input::MouseScreenX);
            float cy = static_cast<float>(Input::MouseScreenY);
            m_Renderer->DrawBitmapUI(m_CursorBitmap, cx, cy, 32.0f, 32.0f);
        }
        m_Renderer->EndUI();
    }
}

void UISystem::DrawTextElement(const std::wstring& text, float x, float y,
                        float fontSize, float r, float g, float b, float a)
{
    if (m_Renderer)
        m_Renderer->DrawTextUI(text, x, y, fontSize, r, g, b, a);
}

void UISystem::DrawFPS(float deltaTime, float x, float y)
{
    if (deltaTime <= 0.0f) return;

    float fps = 1.0f / deltaTime;
    std::wstringstream ss;
    ss << L"FPS: " << std::fixed << std::setprecision(0) << fps;

    DrawTextElement(ss.str(), x, y, 20.0f, 1.0f, 1.0f, 0.0f);
}

void UISystem::DrawCoordinates(float posX, float posY, float posZ, float x, float y)
{
    std::wstringstream ss;
    ss << std::fixed << std::setprecision(2);
    ss << L"X: " << posX << L"  Y: " << posY << L"  Z: " << posZ;
    DrawTextElement(ss.str(), x, y, 18.0f, 0.8f, 1.0f, 0.8f);
}

void UISystem::DrawProgressBar(float x, float y, float width, float height,
                               float fillPercent,
                               float fgR, float fgG, float fgB,
                               float bgR, float bgG, float bgB)
{
    if (!m_Renderer) return;

    if (fillPercent < 0.0f) fillPercent = 0.0f;
    if (fillPercent > 1.0f) fillPercent = 1.0f;

    // Arka plan
    m_Renderer->DrawFilledRectUI(x, y, width, height, bgR, bgG, bgB, 0.8f);

    // Doluluk
    float fillWidth = width * fillPercent;
    if (fillWidth > 0.0f)
        m_Renderer->DrawFilledRectUI(x, y, fillWidth, height, fgR, fgG, fgB, 1.0f);

    // Cerceve
    m_Renderer->DrawRectUI(x, y, width, height, 1.0f, 1.0f, 1.0f, 0.5f);
}

void UISystem::DrawHealthBar(const std::wstring& label,
                             float x, float y, float width, float height,
                             float currentHP, float maxHP)
{
    if (maxHP <= 0.0f) return;

    float pct = currentHP / maxHP;

    // Renge gore: yesil > sari > kirmizi
    float r = (pct < 0.5f) ? 1.0f : (1.0f - pct) * 2.0f;
    float g = (pct > 0.5f) ? 1.0f : pct * 2.0f;

    DrawProgressBar(x, y + 20.0f, width, height, pct, r, g, 0.0f);

    // Label
    std::wstringstream ss;
    ss << label << L"  " << static_cast<int>(currentHP) << L" / " << static_cast<int>(maxHP);
    DrawTextElement(ss.str(), x, y, 16.0f, 1.0f, 1.0f, 1.0f);
}
