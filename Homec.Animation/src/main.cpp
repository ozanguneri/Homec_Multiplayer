#include "AnimationEditorApp.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int showCommand)
{
    Homec::Animation::AnimationEditorApp app;
    if (!app.Initialize(instance, showCommand))
    {
        MessageBoxW(nullptr, L"Failed to initialize Homec.Animation.", L"Homec.Animation", MB_ICONERROR | MB_OK);
        return 1;
    }
    return app.Run();
}
