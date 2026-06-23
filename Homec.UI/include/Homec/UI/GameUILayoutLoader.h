#pragma once
#include "GameUILayoutConfig.h"
#include <string>

namespace Homec::UI
{
    class GameUILayoutLoader
    {
    public:
        static GameUILayout Load(const std::string& jsonPath);
        static void Save(const std::string& jsonPath, const GameUILayout& layout);
    };
}
