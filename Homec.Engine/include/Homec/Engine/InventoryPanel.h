#pragma once
#include "Export.h"
#include <string>
#include <vector>

struct ID2D1Bitmap;
namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;
    class UIPanel;
    class GameDataManager;

    class HOMEC_ENGINE_API InventoryPanel
    {
    public:
        InventoryPanel() = default;
        ~InventoryPanel();

        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH);

        void Show();
        void Hide();
        void Toggle();
        bool IsVisible() const { return m_Visible; }

        void SetGameData(GameDataManager* gd) { m_GameData = gd; }

        void Update(float mouseX, float mouseY, bool lButtonDown);
        void Draw();

    private:
        void BuildUI();

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem*         m_UI        = nullptr;
        UIPanel*          m_Panel     = nullptr;
        GameDataManager*  m_GameData  = nullptr;

        int  m_ViewportW = 1600;
        int  m_ViewportH = 900;
        bool m_Visible   = false;
    };
}
