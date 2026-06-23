#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/Input.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/UI/MSDFTextRenderer.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <sstream>
#include <iomanip>

using namespace Homec::Engine;

namespace
{
    struct UITextColor
    {
        float r = 1.0f;
        float g = 1.0f;
        float b = 1.0f;
        float a = 1.0f;
    };

    bool IsNearBlack(float r, float g, float b)
    {
        return r <= 0.08f && g <= 0.08f && b <= 0.08f;
    }

    bool IsLikelyLegacyShadowPass(float r, float g, float b, float a)
    {
        return IsNearBlack(r, g, b) && a <= 0.92f;
    }

    bool ShouldUseGoldFill(float r, float g, float b)
    {
        const float maxChannel = (std::max)(r, (std::max)(g, b));
        const float minChannel = (std::min)(r, (std::min)(g, b));
        const float spread = maxChannel - minChannel;
        const float brightness = (r + g + b) / 3.0f;

        const bool neutralBright = brightness >= 0.60f && spread <= 0.18f;
        const bool warmUiText = r >= 0.72f && g >= 0.62f && b <= 0.82f && r >= g && g >= b * 0.88f;
        return neutralBright || warmUiText;
    }

    UITextColor ResolvePreferredFillColor(float r, float g, float b, float a)
    {
        if (ShouldUseGoldFill(r, g, b))
            return { 0.95f, 0.85f, 0.65f, a };

        return { r, g, b, a };
    }

    float ChooseOutlineThickness(float fontSize)
    {
        if (fontSize <= 11.0f) return 0.20f;
        if (fontSize <= 14.0f) return 0.24f;
        if (fontSize <= 20.0f) return 0.30f;
        if (fontSize <= 34.0f) return 0.36f;
        return 0.40f;
    }

    float ChooseShadowOffset(float fontSize)
    {
        if (fontSize <= 12.0f) return 1.0f;
        if (fontSize <= 28.0f) return 2.0f;
        return 3.0f;
    }

    Homec::Renderer::MSDFTextStyle BuildDefaultTextStyle(float fontSize,
                                                         float r,
                                                         float g,
                                                         float b,
                                                         float a)
    {
        using namespace Homec::Renderer;

        const UITextColor fill = ResolvePreferredFillColor(r, g, b, a);

        MSDFTextStyle style;
        style.fillColor = { fill.r, fill.g, fill.b, fill.a };
        style.outlineColor = { 0.0f, 0.0f, 0.0f, (std::min)(0.85f, 0.55f + a * 0.30f) };
        style.outlineThickness = ChooseOutlineThickness(fontSize);
        style.shadowColor = { 0.0f, 0.0f, 0.0f, (std::min)(0.60f, 0.35f + a * 0.25f) };
        const float shadowOffset = ChooseShadowOffset(fontSize);
        style.shadowOffset = { shadowOffset, shadowOffset };
        style.shadowSoftness = 2.0f;
        style.softness = 0.75f;
        return style;
    }
}

void UISystem::SetRenderer(Homec::Renderer::DX11Renderer* renderer)
{
    if (m_Renderer == renderer)
        return;

    m_Renderer = renderer;
    m_TriedInitMSDFFont = false;
    m_DefaultMSDFFontReady = false;
    TryInitializeDefaultMSDFFont();
}

void UISystem::TryInitializeDefaultMSDFFont()
{
    if (!m_Renderer || m_TriedInitMSDFFont)
        return;

    m_TriedInitMSDFFont = true;
    if (m_Renderer->HasActiveMSDFFontUI())
    {
        m_DefaultMSDFFontReady = true;
        return;
    }

    namespace fs = std::filesystem;
    const fs::path assets = fs::path(m_Renderer->GetAssetsPath());
    const fs::path candidates[] = {
        assets / "UI" / "Fonts" / "ui-msdf.json",
        assets / "UI" / "Fonts" / "default-msdf.json",
        assets / "Fonts" / "ui-msdf.json",
        assets / "Fonts" / "default-msdf.json"
    };

    for (const fs::path& metricsPath : candidates)
    {
        if (!fs::exists(metricsPath))
            continue;

        fs::path atlasPath = metricsPath;
        atlasPath.replace_extension(L".png");
        if (!fs::exists(atlasPath))
            continue;

        if (m_Renderer->LoadMSDFFontUI("default-ui-msdf", metricsPath.wstring(), atlasPath.wstring()) &&
            m_Renderer->SetActiveMSDFFontUI("default-ui-msdf"))
        {
            m_DefaultMSDFFontReady = true;
            return;
        }
    }
}

void UISystem::Begin()
{
    TryInitializeDefaultMSDFFont();

    if (m_Renderer)
        m_Renderer->BeginUI();
}

void UISystem::End()
{
    if (m_Renderer)
    {
        if (m_CursorBitmap && Input::IsWindowFocused())
        {
            ::SetCursor(nullptr);
            constexpr float cursorDrawSize = 48.0f;
            constexpr float cursorHotspotX = 9.75f;
            constexpr float cursorHotspotY = 7.5f;
            float cx = static_cast<float>(Input::MouseScreenX) - cursorHotspotX;
            float cy = static_cast<float>(Input::MouseScreenY) - cursorHotspotY;
            m_Renderer->DrawBitmapUI(m_CursorBitmap, cx, cy, cursorDrawSize, cursorDrawSize);
        }
        m_Renderer->EndUI();
    }
}

void UISystem::DrawTextElement(const std::wstring& text, float x, float y,
                        float fontSize, float r, float g, float b, float a)
{
    if (!m_Renderer)
        return;

    TryInitializeDefaultMSDFFont();
    const UITextColor fill = ResolvePreferredFillColor(r, g, b, a);

    if (m_Renderer->HasActiveMSDFFontUI() && !IsLikelyLegacyShadowPass(r, g, b, a))
    {
        const Homec::Renderer::MSDFTextStyle style = BuildDefaultTextStyle(fontSize, r, g, b, a);
        const Homec::Renderer::MSDFFont* activeFont = m_Renderer->GetActiveMSDFFontUI();
        const float designSize = activeFont ? (std::max)(activeFont->GetDesignSize(), 1.0f) : 32.0f;
        const float scale = fontSize / designSize;
        m_Renderer->DrawTextMSDFUI(text, x, y, (std::max)(scale, 0.1f), style);
        return;
    }

    m_Renderer->DrawTextUI(text, x, y, fontSize, fill.r, fill.g, fill.b, fill.a);
}

float UISystem::MeasureTextWidth(const std::wstring& text, float fontSize) const
{
    if (text.empty() || fontSize <= 0.0f)
        return 0.0f;

    if (m_Renderer && m_Renderer->HasActiveMSDFFontUI())
    {
        if (const auto* font = m_Renderer->GetActiveMSDFFontUI())
        {
            const float design = (std::max)(font->GetDesignSize(), 1.0f);
            const float scale = fontSize / design;
            // MSDFFont per-glyph metric'lere dogrudan erisim sunmuyor;
            // ortalama glyph genisligi ~0.55 em ile yaklasik olcu.
            // (Tam dogru olcum icin MSDFTextRenderer::MeasureTextWidth kullanilabilir,
            //  ama bu fonksiyon UIRenderer uzerinden expose degil; tahmin yeterli.)
            return static_cast<float>(text.size()) * fontSize * 0.55f * (scale > 0.0f ? 1.0f : 1.0f);
        }
    }

    // DWrite fallback yolu: Consolas monospace ~0.55 em.
    return static_cast<float>(text.size()) * fontSize * 0.55f;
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
