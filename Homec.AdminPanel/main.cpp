#include <Windows.h>
#include <string>
#include <sstream>
#include <vector>
#include <filesystem>
#include <algorithm>

#include "Homec/Engine/HomecEngine.h"
#include "Homec/Engine/Input.h"

using namespace Homec::Engine;
namespace fs = std::filesystem;

namespace
{
    // Available exported map folders (scanned from <assets>/Maps/*/map.json).
    std::vector<std::string> g_MapNames;
    int                      g_CurrentMap = -1;

    void DbgF(const char* fmt, ...)
    {
        char buf[512];
        va_list args; va_start(args, fmt);
        vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        OutputDebugStringA(buf);
        OutputDebugStringA("\n");
    }

    // F-key edge detection (Input.h only exposes F5 globally)
    struct EdgeKey { int vk; bool prev = false; bool JustPressed() {
        bool now = (GetAsyncKeyState(vk) & 0x8000) != 0;
        bool fired = now && !prev; prev = now; return fired; } };

    EdgeKey g_F3{ VK_F3 }, g_F4{ VK_F4 };

    // Mirrors MapManager::FindAssetsPath: walk up looking for Homec.Renderer/assets.
    fs::path FindAssetsPath()
    {
        fs::path dir = fs::current_path();
        for (int i = 0; i < 8; ++i)
        {
            fs::path cand = dir / "Homec.Renderer" / "assets";
            if (fs::exists(cand) && fs::is_directory(cand)) return cand;
            if (!dir.has_parent_path()) break;
            dir = dir.parent_path();
        }
        return fs::current_path().parent_path() / "Homec.Renderer" / "assets";
    }

    void ScanExportedMaps()
    {
        g_MapNames.clear();
        fs::path mapsDir = FindAssetsPath() / "Maps";
        if (!fs::exists(mapsDir)) return;
        std::error_code ec;
        for (auto& entry : fs::directory_iterator(mapsDir, ec))
        {
            if (!entry.is_directory()) continue;
            if (!fs::exists(entry.path() / "map.json")) continue;
            g_MapNames.push_back(entry.path().filename().string());
        }
        std::sort(g_MapNames.begin(), g_MapNames.end());
    }

    void UpdateTitle(HWND hwnd)
    {
        std::wstringstream ss;
        ss << L"Homec Admin Panel | ";
        if (g_CurrentMap >= 0 && g_CurrentMap < (int)g_MapNames.size())
        {
            const auto& n = g_MapNames[g_CurrentMap];
            ss << L"Map: " << std::wstring(n.begin(), n.end())
               << L" (" << (g_CurrentMap + 1) << L"/" << (int)g_MapNames.size() << L")";
        }
        else
        {
            ss << L"<no map>";
        }
        ss << L" | F3=Next map  F4=List";
        SetWindowTextW(hwnd, ss.str().c_str());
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
    WNDCLASSEX wc = {
        sizeof(WNDCLASSEX), CS_CLASSDC, WndProc, 0L, 0L,
        GetModuleHandle(NULL), NULL, NULL, NULL, NULL,
        L"HomecAdminPanel", NULL
    };
    RegisterClassEx(&wc);

    HWND hwnd = CreateWindow(
        wc.lpszClassName,
        L"Homec Admin Panel - Offline",
        WS_OVERLAPPEDWINDOW,
        200, 200, 1600, 900,
        nullptr, nullptr, wc.hInstance, nullptr
    );

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    HomecEngine engine;
    if (!engine.Initialize(hwnd, 1600, 900, true))
        return -1;

    // ---- Load an exported map folder via MapManager (full Scene/Terrain/water/walkmask) ----
    ScanExportedMaps();
    if (g_MapNames.empty())
    {
        DbgF("[AdminPanel] No exported maps found under <assets>/Maps/. "
             "Use the Terrain Editor to export a map folder first.");
    }
    else
    {
        // Prefer 'HomeTown' if present, otherwise the first non-CharSelect map.
        int pick = -1;
        for (size_t i = 0; i < g_MapNames.size(); ++i)
            if (g_MapNames[i] == "HomeTown") { pick = (int)i; break; }
        if (pick < 0)
            for (size_t i = 0; i < g_MapNames.size(); ++i)
                if (g_MapNames[i] != "CharSelect") { pick = (int)i; break; }
        if (pick < 0) pick = 0;

        if (engine.ChangeMap(g_MapNames[pick]))
        {
            g_CurrentMap = pick;
            DbgF("[AdminPanel] Loaded map '%s'", g_MapNames[pick].c_str());
        }
        else
        {
            DbgF("[AdminPanel] ChangeMap('%s') failed", g_MapNames[pick].c_str());
        }
    }
    UpdateTitle(hwnd);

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
            QueryPerformanceCounter(&now);
            float deltaTime = float(now.QuadPart - prev.QuadPart) / freq.QuadPart;
            prev = now;

            // ---- Map cycling hotkeys ----
            if (Input::IsWindowFocused())
            {
                if (g_F3.JustPressed() && !g_MapNames.empty())
                {
                    int next = (g_CurrentMap + 1) % (int)g_MapNames.size();
                    if (engine.ChangeMap(g_MapNames[next]))
                    {
                        g_CurrentMap = next;
                        DbgF("[AdminPanel] Loaded map '%s'", g_MapNames[next].c_str());
                        UpdateTitle(hwnd);
                    }
                }
                if (g_F4.JustPressed())
                {
                    ScanExportedMaps();
                    DbgF("[AdminPanel] Available exported maps (%zu):", g_MapNames.size());
                    for (size_t i = 0; i < g_MapNames.size(); ++i)
                        DbgF("    [%zu] %s%s", i, g_MapNames[i].c_str(),
                             (int)i == g_CurrentMap ? "  <current>" : "");
                }
            }

            engine.Update(deltaTime);
        }
    }

    engine.Shutdown();
    UnregisterClass(wc.lpszClassName, wc.hInstance);
    return 0;
}
