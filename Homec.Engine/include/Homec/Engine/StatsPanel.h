#pragma once
#include "Export.h"
#include <string>
#include <functional>

struct ID2D1Bitmap;
namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;
    class UIPanel;
    class UIButton;
    class GameDataManager;
    class NetworkClient;

    class HOMEC_ENGINE_API StatsPanel
    {
    public:
        StatsPanel() = default;
        ~StatsPanel();

        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH);

        void Show();
        void Hide();
        void Toggle();
        bool IsVisible() const { return m_Visible; }

        void SetGameData(GameDataManager* gd)   { m_GameData = gd; }
        void SetNetwork(NetworkClient* net)      { m_Network = net; }

        void Update(float mouseX, float mouseY, bool lButtonDown);
        void Draw();

    private:
        void BuildUI();
        void OnAllocateStat(uint8_t statType);

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem*         m_UI        = nullptr;
        UIPanel*          m_Panel     = nullptr;
        GameDataManager*  m_GameData  = nullptr;
        NetworkClient*    m_Network   = nullptr;

        // Stat increase buttons (STR=0, DEX=1, INT=2, HP=3, MP=4)
        static constexpr int STAT_BUTTON_COUNT = 5;
        UIButton* m_StatButtons[STAT_BUTTON_COUNT] = {};

        int  m_ViewportW = 1600;
        int  m_ViewportH = 900;
        bool m_Visible   = false;
    };
}
