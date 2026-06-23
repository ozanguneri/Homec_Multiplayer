#pragma once

#include "EditorLayer.h"

#include <d3d11.h>
#include <wrl/client.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace Homec::Animation
{
    class AnimationEditorApp
    {
    public:
        AnimationEditorApp() = default;
        ~AnimationEditorApp();

        bool Initialize(HINSTANCE instance, int showCommand);
        int Run();
        void OnResize(unsigned int width, unsigned int height);

    private:
        bool CreateDevice();
        void CleanupDevice();
        void CreateRenderTarget();
        void CleanupRenderTarget();
        bool CreateAppWindow(HINSTANCE instance, int showCommand);

        HWND m_window = nullptr;
        Microsoft::WRL::ComPtr<ID3D11Device> m_device;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
        Microsoft::WRL::ComPtr<IDXGISwapChain> m_swapChain;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_renderTargetView;
        Editor::EditorLayer m_editorLayer;
        bool m_initialized = false;
    };
}
