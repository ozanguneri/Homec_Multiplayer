#pragma once

#include "Homec/GameServer/Game/WorldObjectRegistry.h"

#include <cstddef>
#include <string>
#include <vector>

namespace Homec::GameServer::Game
{
    struct WorldObjectPersistenceResult
    {
        bool Success = false;
        std::string Error;
        size_t AffectedRows = 0;
    };

    struct WorldObjectLoadResult
    {
        bool Success = false;
        std::string Error;
        std::vector<WorldObject> Objects;
    };
}
