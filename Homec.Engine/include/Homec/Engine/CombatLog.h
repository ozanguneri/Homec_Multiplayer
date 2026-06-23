#pragma once

#include <string>
#include <deque>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;

    struct CombatLogEntry
    {
        std::wstring Text;
        float R = 1.0f, G = 1.0f, B = 1.0f;
    };

    class HOMEC_ENGINE_API CombatLog
    {
    public:
        CombatLog();
        ~CombatLog();

        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH);

        void AddMessage(const std::wstring& text, float r = 1.0f, float g = 1.0f, float b = 1.0f);
        void Update(int scrollDelta);
        void Draw();
        const std::deque<CombatLogEntry>& GetEntries() const { return m_Entries; }

    private:
        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem*                      m_UI       = nullptr;

        int m_ViewportW = 0;
        int m_ViewportH = 0;

        // Panel rectangle (bottom-right)
        float m_PanelX = 0.0f;
        float m_PanelY = 0.0f;
        float m_PanelW = 350.0f;
        float m_PanelH = 200.0f;

        std::deque<CombatLogEntry> m_Entries;
        static constexpr size_t MAX_ENTRIES = 100;

        int m_ScrollOffset = 0;
        float m_LineHeight = 18.0f;
    };
}
