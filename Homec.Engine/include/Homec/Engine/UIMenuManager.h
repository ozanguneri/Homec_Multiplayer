#pragma once
#include "Export.h"
#include "UIElement.h"
#include <vector>
#include <memory>
#include <string>

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;

    class HOMEC_ENGINE_API UIMenuManager
    {
    public:
        UIMenuManager() = default;
        ~UIMenuManager() = default;

        UIMenuManager(const UIMenuManager&) = delete;
        UIMenuManager& operator=(const UIMenuManager&) = delete;
        UIMenuManager(UIMenuManager&&) = default;
        UIMenuManager& operator=(UIMenuManager&&) = default;

        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH);

        // Add a root-level element (UIMenuManager takes ownership)
        void AddElement(std::unique_ptr<UIElement> element);

        // Remove all elements
        void Clear();

        void Update(float mouseX, float mouseY, bool lButtonDown);
        void Draw();

        // Draw a full-screen semi-transparent overlay behind the menu
        void DrawOverlay(float alpha = 0.65f);

        int GetViewportW() const { return m_ViewportW; }
        int GetViewportH() const { return m_ViewportH; }
        Homec::Renderer::DX11Renderer* GetRenderer() const { return m_Renderer; }
        UISystem* GetUISystem() const { return m_UI; }

    private:
        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem* m_UI = nullptr;
        int m_ViewportW = 1600;
        int m_ViewportH = 900;
        std::vector<std::unique_ptr<UIElement>> m_Elements;
    };
}
