#include <Windows.h>
#include <timeapi.h>
#include <chrono>
#include <thread>
#pragma comment(lib, "Winmm.lib")
#include "Homec/Engine/HomecEngine.h"
#include "Homec/Engine/Input.h"
#include "Homec/Renderer/DX11Renderer.h"

using namespace Homec::Engine;

namespace
{
    void EnableHighDpiMode()
    {
        // Per-Monitor V2 DPI awareness: pencere DPI'a gore olceklenir, sistem
        // bitmap olceklemesi devre disi kalir ve UI keskin gorunur.
        // Windows 10 1703+ icin SetProcessDpiAwarenessContext kullan, yoksa fallback.
        HMODULE user32 = ::GetModuleHandleW(L"user32.dll");
        if (user32)
        {
            using SetCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
            auto setCtx = reinterpret_cast<SetCtxFn>(
                ::GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
            if (setCtx && setCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
                return;
        }
        ::SetProcessDPIAware();
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_LBUTTONDOWN:
        Input::MouseLButtonJustPressed = true;
        return 0;

    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED)
        {
            Input::WindowWidth  = LOWORD(lParam);
            Input::WindowHeight = HIWORD(lParam);
        }
        return 0;

    case WM_MOUSEWHEEL:
        Input::AddScrollDelta(GET_WHEEL_DELTA_WPARAM(wParam));
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT)
        {
            SetCursor(NULL);
            return TRUE;
        }
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    case WM_KEYDOWN:
        if (wParam == 'V' && (GetKeyState(VK_CONTROL) & 0x8000))
        {
            Input::CtrlVJustPressed = true;
            return 0;
        }
        if (wParam == 'C' && (GetKeyState(VK_CONTROL) & 0x8000))
        {
            Input::CtrlCJustPressed = true;
            return 0;
        }
        if (wParam == VK_RETURN)
        {
            Input::EnterJustPressed = true;
            return 0;
        }
        if (wParam == VK_ESCAPE)
        {
            Input::EscJustPressed = true;
            return 0;
        }
        if (wParam == VK_BACK)
        {
            Input::BackspaceJustPressed = true;
            return 0;
        }
        if (wParam == VK_TAB)
        {
            Input::TabJustPressed = true;
            return 0;
        }
        if (wParam == VK_F5)
        {
            Input::F5JustPressed = true;
            return 0;
        }
        break;

    case WM_CHAR:
        if (Input::SuppressNextChar)
        {
            Input::SuppressNextChar = false;
            return 0;
        }

        // Yazilabilir karakterler (space ve ustu)
        if (wParam >= 32)
        {
            Input::PushChar(static_cast<wchar_t>(wParam));
            return 0;
        }
        break;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow)
{
    EnableHighDpiMode();

    // Win32 window class register
    WNDCLASSEX wc = {
        sizeof(WNDCLASSEX), CS_CLASSDC, WndProc, 0L, 0L,
        GetModuleHandle(NULL), NULL, NULL, NULL, NULL,
        L"HomecGameWindow", NULL
    };
    RegisterClassEx(&wc);

    MONITORINFO monitorInfo = { sizeof(monitorInfo) };
    GetMonitorInfo(MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &monitorInfo);

    // Hedef cozunurluk 1920x1080; ancak monitor daha kucukse pencere ekran disina
    // tasmasin (aksi halde pencere sag/sol'a kayar) — monitor boyutuna clamp.
    const int monW = monitorInfo.rcMonitor.right  - monitorInfo.rcMonitor.left;
    const int monH = monitorInfo.rcMonitor.bottom - monitorInfo.rcMonitor.top;
    const int targetW = 1920;
    const int targetH = 1080;
    const int windowWidth  = (monW < targetW) ? monW : targetW;
    const int windowHeight = (monH < targetH) ? monH : targetH;
    const int windowX = monitorInfo.rcMonitor.left + (monW - windowWidth)  / 2;
    const int windowY = monitorInfo.rcMonitor.top  + (monH - windowHeight) / 2;

    // Create borderless fullscreen window before the first ShowWindow call.
    HWND hwnd = CreateWindowEx(
        WS_EX_APPWINDOW,
        wc.lpszClassName,
        L"Homec Engine - FPS Camera",
        WS_POPUP,
        windowX, windowY, windowWidth, windowHeight,
        nullptr, nullptr, wc.hInstance, nullptr
    );

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    // Engine başlat
    HomecEngine engine;
    if (!engine.Initialize(hwnd, windowWidth, windowHeight))
        return -1;

    // HARD FPS cap: MaxFPS=144 host loop limiter ile garanti edilir.
    // VSync kapali — Present SyncInterval=0 olunca monitör 240Hz olsa bile
    // GPU'yu cap'leyen tek mekanizma soft limiter olur.
    if (auto* renderer = engine.GetRenderer())
    {
        renderer->SetVSync(false);
        renderer->SetMaxFPS(144);
    }

    // Game loop
    MSG msg = {};
    LARGE_INTEGER freq, prev, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);

    // Windows default timer çözünürlüğü 15.6ms; 1ms'ye çekerek sleep_for'un
    // erken/geç uyanma sapmasını minimize ediyoruz. Shutdown'da EndPeriod.
    timeBeginPeriod(1);

    auto nextFrameTime = std::chrono::steady_clock::now();

    while (msg.message != WM_QUIT)
    {
        // Tüm bekleyen mesajları drain et (frame'i geç cap'lememek için burada bloklanmamak önemli)
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT) break;
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        if (msg.message == WM_QUIT) break;

        // ---- HARD FPS limiter (renderer'dan okunur, runtime'da degisebilir) ----
        // VSync'ten bağımsız: monitör 240Hz olsa bile maxFps aşılmaz.
        // maxFps <= 0 ise limiter devre dışı.
        int maxFps = 0;
        if (auto* r = engine.GetRenderer()) maxFps = r->GetMaxFPS();

        if (maxFps > 0)
        {
            const auto frameDuration =
                std::chrono::nanoseconds(static_cast<long long>(1e9 / maxFps));
            auto nowTp = std::chrono::steady_clock::now();
            if (nowTp < nextFrameTime)
            {
                auto remaining = nextFrameTime - nowTp;
                // Buyuk kisim: OS sleep (timeBeginPeriod(1) ile ~1ms hassasiyet)
                // Son 2ms: pure spin — yield() OS'a geçer ve geciktirebilir
                if (remaining > std::chrono::milliseconds(2))
                    std::this_thread::sleep_for(remaining - std::chrono::milliseconds(2));
                while (std::chrono::steady_clock::now() < nextFrameTime) { /* spin */ }
            }
            nextFrameTime += frameDuration;
            // Alt-tab / uzun donma sonrasi burst engelle (max 1 frame back-log)
            auto nowAfter = std::chrono::steady_clock::now();
            if (nextFrameTime < nowAfter)
                nextFrameTime = nowAfter;
        }
        else
        {
            nextFrameTime = std::chrono::steady_clock::now();
        }

        // DeltaTime hesapla
        QueryPerformanceCounter(&now);
        float deltaTime = float(now.QuadPart - prev.QuadPart) / freq.QuadPart;
        if (deltaTime > 0.1f) deltaTime = 0.1f; // max 100ms: yuklemeden sonra buyuk sıcrama onlenir
        prev = now;

        engine.Update(deltaTime);
    }

    timeEndPeriod(1);
    engine.Shutdown();
    UnregisterClass(wc.lpszClassName, wc.hInstance);
    return 0;
}
