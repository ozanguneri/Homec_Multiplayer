#pragma once
#include "UIElement.h"
#include <string>
#include <vector>
#include <memory>

struct ID2D1Bitmap;

namespace Homec::Engine
{
    class HOMEC_ENGINE_API UIPanel : public UIElement
    {
    public:
        UIPanel() = default;
        ~UIPanel() override;

        void Initialize(Homec::Renderer::DX11Renderer* renderer,
                        const std::wstring& backgroundPath);

        void SetTitle(const std::wstring& title) { m_Title = title; }

        // Child elements are drawn relative to the panel (not owned, just referenced)
        void AddChild(UIElement* child) { m_Children.push_back(child); }
        void ClearChildren() { m_Children.clear(); }
        void SetBackgroundOpacity(float a) { m_BgOpacity = a; }

        void Update(float mouseX, float mouseY, bool lButtonDown) override;
        void Draw(Homec::Renderer::DX11Renderer* renderer, UISystem* ui) override;

    private:
        ID2D1Bitmap* m_Background = nullptr;
        float m_BgOpacity = 1.0f;
        std::wstring m_Title;
        std::vector<UIElement*> m_Children;
    };
}
