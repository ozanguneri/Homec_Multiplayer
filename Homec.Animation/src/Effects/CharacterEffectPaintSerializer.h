#pragma once

#include "Effects/CharacterEffectPaintData.h"

#include <string>
#include <vector>

namespace Homec::Animation::Effects
{
    bool SaveCharacterEffectPaintConfig(const CharacterEffectPaintConfig& config, const std::string& path, std::string* errorMessage = nullptr);
    bool LoadCharacterEffectPaintConfig(const std::string& path, CharacterEffectPaintConfig& outConfig, std::string* errorMessage = nullptr);
    std::vector<CharacterEffectPaintSummary> ListCharacterEffectPaintConfigs(const std::string& folder);
}
