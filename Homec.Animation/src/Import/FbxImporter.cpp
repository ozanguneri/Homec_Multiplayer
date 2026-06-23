#include "FbxImporter.h"

namespace Homec::Animation::Import
{
    bool FbxImporter::CanImport(const std::string&) const
    {
        return false;
    }

    bool FbxImporter::ImportFile(const std::string&, const ImportSettings&, AnimationProject&, Logger& logger)
    {
        logger.Warning("Autodesk FBX SDK importer is not compiled in. Falling back to Assimp.");
        return false;
    }
}
