#include "Homec/Engine/UIPanel.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <algorithm>
#include <cmath>
#include <d2d1.h>

namespace Homec::Engine
{
    UIPanel::~UIPanel()
    {
        if (m_Background) { m_Background->Release(); m_Background = nullptr; }
    }

    void UIPanel::Initialize(Homec::Renderer::DX11Renderer* renderer,
                             const std::wstring& backgroundPath)
    {
        if (!renderer) return;
        m_Background = renderer->LoadBitmapUI(backgroundPath);
    }

    void UIPanel::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        if (!m_Visible) return;
        for (auto* child : m_Children)
        {
            if (child && child->IsVisible())
                child->Update(mouseX, mouseY, lButtonDown);
        }
    }

    void UIPanel::Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui)
    {
        if (!renderer || !m_Visible) return;

        // Pikselle hizalanmis panel kutusu - kenar yumusamasini onler.
        const float px = std::roundf(m_X);
        const float py = std::roundf(m_Y);
        const float pw = std::roundf(m_X + m_W) - px;
        const float ph = std::roundf(m_Y + m_H) - py;

        // Background texture
        if (m_Background && m_BgOpacity > 0.0f)
        {
            renderer->DrawBitmapUI(m_Background, px, py, pw, ph, m_BgOpacity);
        }
        else
        {
            // Fallback: koyu lacivert panel + yumusak ic golge + altin cerceve.
            // Onceki cok karanlik kahve ton (0.07,0.04,0.01) yazilarda kontrast eksikligine yol aciyordu.
            renderer->DrawFilledRectUI(px, py, pw, ph,
                                       0.06f, 0.07f, 0.10f, 0.92f);
            // Hafif ic vurgu
            renderer->DrawFilledRectUI(px + 1.0f, py + 1.0f, pw - 2.0f, 2.0f,
                                       1.0f, 1.0f, 1.0f, 0.06f);
            // Altin cift cerceve daha okunabilir bir kontur olusturur.
            renderer->DrawRectUI(px,        py,        pw,        ph,
                                 0.62f, 0.48f, 0.10f, 1.0f);
            renderer->DrawRectUI(px + 1.0f, py + 1.0f, pw - 2.0f, ph - 2.0f,
                                 0.95f, 0.78f, 0.30f, 0.55f);
        }

        // Title
        if (ui && !m_Title.empty())
        {
            constexpr float kTitleSize = 22.0f;

            // MSDF/DWrite uzerinden gercek metin genisligini olc -> tam ortalama.
            const float titleW = ui->MeasureTextWidth(m_Title, kTitleSize);

            // UIRenderer/MSDF tarafinda zaten outline+shadow uygulaniyor;
            // burada manuel ek golge cizmek halo/cift kontur olusturup yaziyi flu yapiyordu.
            const float tx = std::roundf(px + (pw - titleW) * 0.5f);
            const float ty = std::roundf(py + 18.0f);
            ui->DrawTextElement(m_Title, tx, ty, kTitleSize,
                                0.97f, 0.86f, 0.48f, 1.0f);
        }

        // Draw children
        for (auto* child : m_Children)
        {
            if (child && child->IsVisible())
                child->Draw(renderer, ui);
        }
    }
}
