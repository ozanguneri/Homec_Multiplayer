#include "Homec/Engine/UIMenuManager.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"

namespace Homec::Engine
{
    void UIMenuManager::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                                   int viewportW, int viewportH)
    {
        m_Renderer  = renderer;
        m_UI        = ui;
        m_ViewportW = viewportW;
        m_ViewportH = viewportH;
    }

    void UIMenuManager::AddElement(std::unique_ptr<UIElement> element)
    {
        m_Elements.push_back(std::move(element));
    }

    void UIMenuManager::Clear()
    {
        m_Elements.clear();
    }

    void UIMenuManager::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        for (auto& elem : m_Elements)
        {
            if (elem && elem->IsVisible())
                elem->Update(mouseX, mouseY, lButtonDown);
        }
    }

    void UIMenuManager::Draw()
    {
        if (!m_Renderer) return;
        for (auto& elem : m_Elements)
        {
            if (elem && elem->IsVisible())
                elem->Draw(m_Renderer, m_UI);
        }
    }

    void UIMenuManager::DrawOverlay(float alpha)
    {
        if (!m_Renderer) return;
        m_Renderer->DrawFilledRectUI(0.0f, 0.0f,
            static_cast<float>(m_ViewportW),
            static_cast<float>(m_ViewportH),
            0.0f, 0.0f, 0.0f, alpha);
    }
}
