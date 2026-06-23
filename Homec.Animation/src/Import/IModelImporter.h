#pragma once

#include "../Animation/AnimationClip.h"
#include "../Utils/Logger.h"
#include "ImportSettings.h"

#include <memory>
#include <string>

namespace Homec::Animation::Import
{
    class IModelImporter
    {
    public:
        virtual ~IModelImporter() = default;
        virtual bool CanImport(const std::string& path) const = 0;
        virtual bool ImportFile(const std::string& path, const ImportSettings& settings, AnimationProject& outProject, Logger& logger) = 0;
    };

    std::unique_ptr<IModelImporter> CreateDefaultImporter();
}
