#pragma once

namespace Homec::Animation::Import
{
    struct ImportSettings
    {
        float unitScale = 1.0f;
        bool convertToLeftHanded = false;
        bool flipUVs = true;
        bool applyPreRotation = true;
        float globalScale = 1.0f;
    };
}
