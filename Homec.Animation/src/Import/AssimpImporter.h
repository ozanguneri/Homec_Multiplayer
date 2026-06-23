#pragma once

#include "IModelImporter.h"

namespace Homec::Animation::Import
{
    class AssimpImporter final : public IModelImporter
    {
    public:
        bool CanImport(const std::string& path) const override;
        bool ImportFile(const std::string& path, const ImportSettings& settings, AnimationProject& outProject, Logger& logger) override;
    };
}
