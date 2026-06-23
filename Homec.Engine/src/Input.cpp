#include "Homec/Engine/Input.h"
#include <unordered_map>

namespace Homec::Engine
{
    namespace
    {
        std::unordered_map<int, bool> g_HotkeyEnabled;
    }

    HWND Input::OwnerWindow     = nullptr;
    int Input::MouseDeltaX  = 0;
    int Input::MouseDeltaY  = 0;
    int Input::MouseScreenX = 0;
    int Input::MouseScreenY = 0;
    int Input::ScrollDelta  = 0;
    int Input::RenderWidth  = 0;
    int Input::RenderHeight = 0;
    int Input::WindowWidth  = 0;
    int Input::WindowHeight = 0;

    wchar_t Input::CharBuffer[MAX_CHAR_BUFFER] = {};
    int     Input::CharBufferCount = 0;
    bool    Input::EnterJustPressed     = false;
    bool    Input::EscJustPressed       = false;
    bool    Input::BackspaceJustPressed = false;
    bool    Input::TabJustPressed       = false;
    bool    Input::ConsoleToggleJustPressed = false;
    bool    Input::ConsoleOpen          = false;
    bool    Input::LoginScreenActive    = false;
    bool    Input::MouseLButtonJustPressed = false;
    bool    Input::CtrlVJustPressed     = false;
    bool    Input::CtrlCJustPressed     = false;
    bool    Input::F5JustPressed        = false;
    bool    Input::SuppressNextChar     = false;

    void Input::AddScrollDelta(int d) { ScrollDelta += d; }

    void Input::SetHotkeyEnabled(int key, bool enabled)
    {
        g_HotkeyEnabled[key] = enabled;
    }

    bool Input::IsHotkeyEnabled(int key)
    {
        auto it = g_HotkeyEnabled.find(key);
        return it == g_HotkeyEnabled.end() ? true : it->second;
    }

    void Input::PushChar(wchar_t ch)
    {
        if (CharBufferCount < MAX_CHAR_BUFFER)
            CharBuffer[CharBufferCount++] = ch;
    }

    void Input::ClearFrameKeys()
    {
        EnterJustPressed     = false;
        EscJustPressed       = false;
        BackspaceJustPressed = false;
        TabJustPressed       = false;
        ConsoleToggleJustPressed = false;
        CharBufferCount      = 0;
        MouseLButtonJustPressed = false;
        CtrlVJustPressed     = false;
        CtrlCJustPressed     = false;
        F5JustPressed        = false;
    }
}
