#pragma once

#include "Export.h"
#include <d2d1.h>
#include <DirectXMath.h>
#include <map>
#include <string>
#include <vector>

#include <Homec/UI/GameUILayoutConfig.h>

namespace Homec::Renderer
{
    class DX11Renderer;
}

namespace Homec::Engine
{
    class UISystem;

    class HOMEC_ENGINE_API GameUILayoutRuntime
    {
    public:
        GameUILayoutRuntime() = default;
        ~GameUILayoutRuntime();

        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui, int viewportW, int viewportH);
        void Shutdown();

        bool LoadLayout(const std::string& jsonPath);
        void ReloadLayout();
        void SetViewport(int viewportW, int viewportH);

        void HandleInput();
        void Draw();
        void SetMinimapPlayerWorld(const DirectX::XMFLOAT3& position, float yawRadians = 0.0f);
        void SetMinimapMap(const std::string& mapName, const std::string& mapDirPath);

        bool IsScreenVisible(const std::string& screenId) const;
        void ShowScreen(const std::string& screenId);
        void HideScreen(const std::string& screenId);
        void ToggleScreen(const std::string& screenId);

    private:
        void DrawScreen(const Homec::UI::GameUIScreen& screen);
        void DrawElement(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void DrawSkillTray(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void DrawMinimap(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void HandleMouseClick();
        bool HandleSkillBarClick(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        bool HandleElementClick(const Homec::UI::GameUIElement& element);
        void ChangeSkillPageFromControl(const Homec::UI::GameUIElement& element, int delta);
        void SetSkillPageForAllBars(int pageIndex);
        int GetSkillActivePage(const Homec::UI::GameUIElement& element) const;
        ID2D1Bitmap* GetBitmap(const std::string& texture);
        std::wstring ResolveTexturePath(const std::string& texture) const;
        int KeyToVirtualKey(const std::string& key) const;
        std::wstring ToWide(const std::string& value) const;

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem* m_UI = nullptr;
        int m_ViewportW = 1600;
        int m_ViewportH = 900;

        std::string m_LayoutPath;
        Homec::UI::GameUILayout m_Layout;
        std::map<std::string, bool> m_ScreenVisibility;
        std::map<int, bool> m_KeyWasDown;
        std::map<std::wstring, ID2D1Bitmap*> m_BitmapCache;
        std::map<std::string, int> m_SkillActivePage;
        DirectX::XMFLOAT3 m_MinimapPlayerWorld = { 0.0f, 0.0f, 0.0f };
        float m_MinimapPlayerYaw = 0.0f;
        bool m_HasMinimapPlayerWorld = false;
        std::string m_MinimapMapName;
        std::string m_MinimapTexture;
        float m_MinimapWorldLeft = -300.0f;
        float m_MinimapWorldTop = -300.0f;
        float m_MinimapWorldWidth = 600.0f;
        float m_MinimapWorldHeight = 600.0f;
        bool m_HasMinimapWorldBounds = false;
    };
}
