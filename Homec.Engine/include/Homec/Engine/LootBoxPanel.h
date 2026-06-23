#pragma once

#include "Export.h"

#include <array>
#include <cstdint>
#include <string>

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;
    class NetworkClient;

    struct LootBoxUISlot
    {
        uint8_t SlotIndex = 0;
        uint32_t ItemTemplateId = 0;
        uint16_t Quantity = 0;
        uint8_t Rarity = 0;
        bool IsClaimed = false;
    };

    class HOMEC_ENGINE_API LootBoxPanel
    {
    public:
        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH);
        void SetNetwork(NetworkClient* network) { m_Network = network; }

        void Open(uint32_t lootBoxEntityId,
                  const std::array<LootBoxUISlot, 6>& slots,
                  uint32_t remainingLifetimeMs);
        void ApplySlotUpdate(uint32_t lootBoxEntityId, const LootBoxUISlot& slot);
        void CloseIfEntity(uint32_t lootBoxEntityId);
        void Hide();

        bool IsVisible() const { return m_Visible; }

        void Update(float mouseX, float mouseY, bool lButtonDown);
        void Draw();

    private:
        static std::wstring RarityLabel(uint8_t rarity);

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem* m_UI = nullptr;
        NetworkClient* m_Network = nullptr;

        int m_ViewportW = 1600;
        int m_ViewportH = 900;
        bool m_Visible = false;
        bool m_MouseWasDown = false;
        uint32_t m_LootBoxEntityId = 0;
        uint32_t m_RemainingLifetimeMs = 0;
        std::array<LootBoxUISlot, 6> m_Slots{};
    };
}
