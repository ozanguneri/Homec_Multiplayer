#include "Homec/Engine/GameUIManager.h"
#include "Homec/Engine/InventoryPanel.h"
#include "Homec/Engine/LootBoxPanel.h"
#include "Homec/Engine/StatsPanel.h"
#include "Homec/Engine/Input.h"

namespace Homec::Engine
{
    GameUIManager::~GameUIManager()
    {
        delete m_Inventory;
        delete m_LootBox;
        delete m_Stats;
    }

    void GameUIManager::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                                   int viewportW, int viewportH)
    {
        m_Inventory = new InventoryPanel();
        m_Inventory->Initialize(renderer, ui, viewportW, viewportH);

        m_LootBox = new LootBoxPanel();
        m_LootBox->Initialize(renderer, ui, viewportW, viewportH);

        m_Stats = new StatsPanel();
        m_Stats->Initialize(renderer, ui, viewportW, viewportH);
    }

    void GameUIManager::SetGameData(GameDataManager* gd)
    {
        if (m_Inventory) m_Inventory->SetGameData(gd);
        if (m_Stats)     m_Stats->SetGameData(gd);
    }

    void GameUIManager::SetNetwork(NetworkClient* net)
    {
        if (m_Stats) m_Stats->SetNetwork(net);
        if (m_LootBox) m_LootBox->SetNetwork(net);
    }

    void GameUIManager::HandleInput(bool allowHotkeys)
    {
        if (!allowHotkeys)
        {
            m_IKeyWasDown = Input::IsKeyDown('I');
            m_UKeyWasDown = Input::IsKeyDown('U');
            return;
        }

        // I key — toggle Inventory
        bool iDown = Input::IsHotkeyEnabled('I') && Input::IsKeyDown('I');
        if (iDown && !m_IKeyWasDown)
        {
            if (m_Inventory) m_Inventory->Toggle();
        }
        m_IKeyWasDown = iDown;

        // U key — toggle Stats
        bool uDown = Input::IsHotkeyEnabled('U') && Input::IsKeyDown('U');
        if (uDown && !m_UKeyWasDown)
        {
            if (m_Stats) m_Stats->Toggle();
        }
        m_UKeyWasDown = uDown;
    }

    void GameUIManager::Update(float mouseX, float mouseY, bool lButtonDown)
    {
        if (m_Inventory) m_Inventory->Update(mouseX, mouseY, lButtonDown);
        if (m_LootBox)   m_LootBox->Update(mouseX, mouseY, lButtonDown);
        if (m_Stats)     m_Stats->Update(mouseX, mouseY, lButtonDown);
    }

    void GameUIManager::Draw()
    {
        if (m_Inventory) m_Inventory->Draw();
        if (m_LootBox)   m_LootBox->Draw();
        if (m_Stats)     m_Stats->Draw();
    }

    bool GameUIManager::IsAnyPanelOpen() const
    {
        return (m_Inventory && m_Inventory->IsVisible()) ||
               (m_LootBox && m_LootBox->IsVisible()) ||
               (m_Stats && m_Stats->IsVisible());
    }
}
