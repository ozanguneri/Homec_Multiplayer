#include "AnimationEditorApp.h"

#include "imgui.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"

#include <chrono>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace Homec::Animation
{
    namespace
    {
        AnimationEditorApp* g_app = nullptr;

        LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
        {
            if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
            {
                return true;
            }

            switch (msg)
            {
            case WM_SIZE:
                if (g_app && wParam != SIZE_MINIMIZED)
                {
                    g_app->OnResize(static_cast<unsigned int>(LOWORD(lParam)), static_cast<unsigned int>(HIWORD(lParam)));
                }
                return 0;
            case WM_DESTROY:
                PostQuitMessage(0);
                return 0;
            default:
                return DefWindowProcW(hWnd, msg, wParam, lParam);
            }
        }
    }

    AnimationEditorApp::~AnimationEditorApp()
    {
        if (m_initialized)
        {
            ImGui_ImplDX11_Shutdown();
            ImGui_ImplWin32_Shutdown();
            ImGui::DestroyContext();
        }
        CleanupDevice();
        if (m_window)
        {
            DestroyWindow(m_window);
        }
        UnregisterClassW(L"HomecAnimationEditor", GetModuleHandleW(nullptr));
    }

    bool AnimationEditorApp::Initialize(HINSTANCE instance, int showCommand)
    {
        g_app = this;
        if (!CreateAppWindow(instance, showCommand) || !CreateDevice())
        {
            return false;
        }

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        ImGui::StyleColorsDark();
        ImGui_ImplWin32_Init(m_window);
        ImGui_ImplDX11_Init(m_device.Get(), m_context.Get());
        m_editorLayer.InitializeD3D(m_device.Get(), m_context.Get());
        m_initialized = true;
        return true;
    }

    int AnimationEditorApp::Run()
    {
        MSG msg{};
        auto previous = std::chrono::steady_clock::now();
        while (msg.message != WM_QUIT)
        {
            if (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
                continue;
            }

            const auto now = std::chrono::steady_clock::now();
            const float deltaSeconds = std::chrono::duration<float>(now - previous).count();
            previous = now;

            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            m_editorLayer.Draw(deltaSeconds);

            ImGui::Render();
            const float clearColor[4] = { 0.08f, 0.09f, 0.11f, 1.0f };
            m_context->OMSetRenderTargets(1, m_renderTargetView.GetAddressOf(), nullptr);
            m_context->ClearRenderTargetView(m_renderTargetView.Get(), clearColor);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            m_swapChain->Present(1, 0);
        }
        return static_cast<int>(msg.wParam);
    }

    void AnimationEditorApp::OnResize(unsigned int width, unsigned int height)
    {
        if (!m_swapChain || width == 0 || height == 0)
        {
            return;
        }
        CleanupRenderTarget();
        m_swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
        CreateRenderTarget();
    }

    bool AnimationEditorApp::CreateAppWindow(HINSTANCE instance, int showCommand)
    {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_CLASSDC;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = L"HomecAnimationEditor";
        RegisterClassExW(&wc);

        m_window = CreateWindowW(wc.lpszClassName, L"Homec.Animation", WS_OVERLAPPEDWINDOW, 100, 100, 1600, 900, nullptr, nullptr, wc.hInstance, nullptr);
        if (!m_window)
        {
            return false;
        }
        ShowWindow(m_window, showCommand);
        UpdateWindow(m_window);
        return true;
    }

    bool AnimationEditorApp::CreateDevice()
    {
        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferCount = 2;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow = m_window;
        sd.SampleDesc.Count = 1;
        sd.Windowed = TRUE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

        const D3D_FEATURE_LEVEL featureLevels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
        D3D_FEATURE_LEVEL featureLevel{};
        HRESULT hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            0,
            featureLevels,
            2,
            D3D11_SDK_VERSION,
            &sd,
            m_swapChain.GetAddressOf(),
            m_device.GetAddressOf(),
            &featureLevel,
            m_context.GetAddressOf());

        if (FAILED(hr))
        {
            return false;
        }
        CreateRenderTarget();
        return true;
    }

    void AnimationEditorApp::CleanupDevice()
    {
        CleanupRenderTarget();
        m_swapChain.Reset();
        m_context.Reset();
        m_device.Reset();
    }

    void AnimationEditorApp::CreateRenderTarget()
    {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
        m_swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf()));
        m_device->CreateRenderTargetView(backBuffer.Get(), nullptr, m_renderTargetView.GetAddressOf());
    }

    void AnimationEditorApp::CleanupRenderTarget()
    {
        m_renderTargetView.Reset();
    }
}
