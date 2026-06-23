#pragma once
#include "UILayoutConfig.h"
#include <string>

namespace Homec::UI
{
    class UILayoutLoader
    {
    public:
        static PauseMenuLayout    LoadPauseMenu(const std::string& jsonPath);
        static SettingsMenuLayout LoadSettingsMenu(const std::string& jsonPath);

        static void SavePauseMenu(const std::string& jsonPath, const PauseMenuLayout& layout);
        static void SaveSettingsMenu(const std::string& jsonPath, const SettingsMenuLayout& layout);

    private:
        static UIColor ParseColor(const void* jsonNode, const UIColor& def = { 1.f, 1.f, 1.f, 1.f });
    };
}
