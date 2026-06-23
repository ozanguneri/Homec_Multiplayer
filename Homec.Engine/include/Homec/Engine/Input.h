#pragma once
#include <Windows.h>
#include "Export.h"

namespace Homec::Engine
{
    class HOMEC_ENGINE_API Input
    {
    public:
        // Pencere handle'i � sadece bu pencere aktifken input okunur
        static HWND OwnerWindow;

        static bool IsKeyDown(int key)
        {
            if (OwnerWindow && GetForegroundWindow() != OwnerWindow)
                return false;
            return (GetAsyncKeyState(key) & 0x8000) != 0;
        }

        static bool IsWindowFocused()
        {
            return !OwnerWindow || GetForegroundWindow() == OwnerWindow;
        }
        static void SetHotkeyEnabled(int key, bool enabled);
        static bool IsHotkeyEnabled(int key);


        static int MouseDeltaX;
        static int MouseDeltaY;
        static int MouseScreenX;
        static int MouseScreenY;
        static int ScrollDelta;

        // Render ��z�n�rl��� (sabit) ve ger�ek pencere boyutu (WM_SIZE'dan g�ncellenir)
        static int RenderWidth;
        static int RenderHeight;
        static int WindowWidth;
        static int WindowHeight;

        static void AddScrollDelta(int d);

        // Konsol text input sistemi
        static constexpr int MAX_CHAR_BUFFER = 32;
        static wchar_t CharBuffer[MAX_CHAR_BUFFER];
        static int     CharBufferCount;
        static bool    EnterJustPressed;
        static bool    EscJustPressed;
        static bool    BackspaceJustPressed;
        static bool    TabJustPressed;
        static bool    ConsoleToggleJustPressed;
        static bool    ConsoleOpen;
        static bool    LoginScreenActive;
        static bool    MouseLButtonJustPressed;
        static bool    CtrlVJustPressed;
        static bool    CtrlCJustPressed;
        static bool    F5JustPressed;
        static bool    SuppressNextChar;

        static void PushChar(wchar_t ch);
        static void ClearFrameKeys();

        static void UpdateMouseDelta(HWND hwnd)
        {
            // Pencere fokusta degilse delta'yi sifirla
            if (hwnd && GetForegroundWindow() != hwnd)
            {
                MouseDeltaX = 0;
                MouseDeltaY = 0;
                return;
            }

            POINT pos;
            GetCursorPos(&pos);
            ScreenToClient(hwnd, &pos);

            // Pencere boyutu render cozunurlugunden farkliysa (tam ekran, yeniden boyut)
            // fare koordinatlarini render uzayina olcekle
            int scaledX = pos.x;
            int scaledY = pos.y;
            if (WindowWidth > 0 && WindowHeight > 0 && RenderWidth > 0 && RenderHeight > 0)
            {
                scaledX = (int)((float)pos.x * RenderWidth  / WindowWidth);
                scaledY = (int)((float)pos.y * RenderHeight / WindowHeight);
            }

            MouseScreenX = scaledX;
            MouseScreenY = scaledY;

            static bool first = true;
            static int lastX = 0, lastY = 0;

            if (first)
            {
                lastX = scaledX;
                lastY = scaledY;
                first = false;
            }

            MouseDeltaX = scaledX - lastX;
            MouseDeltaY = scaledY - lastY;

            lastX = scaledX;
            lastY = scaledY;
        }
    };
}
