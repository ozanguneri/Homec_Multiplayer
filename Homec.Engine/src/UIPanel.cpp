#include "Homec/Engine/UIPanel.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"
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

        // Background texture
        if (m_Background && m_BgOpacity > 0.0f)
            renderer->DrawBitmapUI(m_Background, m_X, m_Y, m_W, m_H, m_BgOpacity);
        else
        {
            // Fallback: dark panel with gold border
            renderer->DrawFilledRectUI(m_X, m_Y, m_W, m_H,
                                       0.07f, 0.04f, 0.01f, 0.95f);
            renderer->DrawRectUI(m_X, m_Y, m_W, m_H,
                                 0.62f, 0.48f, 0.10f, 1.0f);
        }

        // Title
        if (ui && !m_Title.empty())
        {
            float titleW = m_Title.size() * 12.0f;
            float tx = m_X + (m_W - titleW) * 0.5f;
            float ty = m_Y + 18.0f;
            // Shadow
            ui->DrawTextElement(m_Title, tx + 1.0f, ty + 1.0f, 22.0f,
                                0.0f, 0.0f, 0.0f, 0.6f);
            // Gold text
            ui->DrawTextElement(m_Title, tx, ty, 22.0f,
                                0.95f, 0.85f, 0.45f, 1.0f);
        }

        // Draw children
        for (auto* child : m_Children)
        {
            if (child && child->IsVisible())
                child->Draw(renderer, ui);
        }
    }
}
