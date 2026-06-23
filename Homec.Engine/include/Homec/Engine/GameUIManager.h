#pragma once
#include "Export.h"

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;
    class InventoryPanel;
    class StatsPanel;
    class GameDataManager;
    class NetworkClient;

    class HOMEC_ENGINE_API GameUIManager
    {
    public:
        GameUIManager() = default;
        ~GameUIManager();

        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH);

        void SetGameData(GameDataManager* gd);
        void SetNetwork(NetworkClient* net);

        // Call every frame — handles I/U key toggles
        void HandleInput();

        void Update(float mouseX, float mouseY, bool lButtonDown);
        void Draw();

        bool IsAnyPanelOpen() const;

        InventoryPanel* GetInventoryPanel() const { return m_Inventory; }
        StatsPanel*     GetStatsPanel()     const { return m_Stats; }

    private:
        InventoryPanel* m_Inventory = nullptr;
        StatsPanel*     m_Stats     = nullptr;

        bool m_IKeyWasDown = false;
        bool m_UKeyWasDown = false;
    };
}
