#pragma once

#include <array>
#include <string_view>

namespace Homec::Engine
{
    class EngineRuntimeConfig
    {
    public:
        static constexpr int DefaultViewportWidth = 1600;
        static constexpr int DefaultViewportHeight = 900;

        static constexpr float DefaultCanvasWidth = 1920.0f;
        static constexpr float DefaultCanvasHeight = 1080.0f;

        static constexpr int SkillPageCount = 8;

        static constexpr float DefaultMinimapWorldLeft = -300.0f;
        static constexpr float DefaultMinimapWorldTop = -300.0f;
        static constexpr float DefaultMinimapWorldWidth = 600.0f;
        static constexpr float DefaultMinimapWorldHeight = 600.0f;
        static constexpr float DefaultMinimapWorldSpan = 160.0f;

        static constexpr std::array<std::string_view, 3> MinimapFallbackTextures = {
            "Maps/HomeTown/HomeTown Colormap only 1025.png",
            "Maps/JapaneseTest/colormap.png",
            "Maps/HomeTown/colormap.png"
        };
    };
}
