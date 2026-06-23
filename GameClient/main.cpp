#include <Windows.h>
#include "Homec/Engine/HomecEngine.h"
#include "Homec/Engine/Input.h"

using namespace Homec::Engine;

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
    // Win32 window class register
    WNDCLASSEX wc = {
        sizeof(WNDCLASSEX), CS_CLASSDC, WndProc, 0L, 0L,
        GetModuleHandle(NULL), NULL, NULL, NULL, NULL,
        L"HomecGameWindow", NULL
    };
    RegisterClassEx(&wc);

    MONITORINFO monitorInfo = { sizeof(monitorInfo) };
    GetMonitorInfo(MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &monitorInfo);

    const int windowX = monitorInfo.rcMonitor.left;
    const int windowY = monitorInfo.rcMonitor.top;
    const int windowWidth = monitorInfo.rcMonitor.right - monitorInfo.rcMonitor.left;
    const int windowHeight = monitorInfo.rcMonitor.bottom - monitorInfo.rcMonitor.top;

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

    // Game loop
    MSG msg = {};
    LARGE_INTEGER freq, prev, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);

    while (msg.message != WM_QUIT)
    {
        if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        else
        {
            // DeltaTime hesapla
            QueryPerformanceCounter(&now);
            float deltaTime = float(now.QuadPart - prev.QuadPart) / freq.QuadPart;
            if (deltaTime > 0.1f) deltaTime = 0.1f; // max 100ms: yuklemeden sonra buyuk sıcrama onlenir
            prev = now;

            engine.Update(deltaTime);
        }
    }

    engine.Shutdown();
    UnregisterClass(wc.lpszClassName, wc.hInstance);
    return 0;
}
