#include "Homec/GameServer/Game/WorldObjectTemplateCatalog.h"

#include <array>

namespace Homec::GameServer::Game
{
    namespace
    {
        constexpr std::array<WorldObjectTemplateDefinition, 5> Templates = {{
            { 1, "tree",       WorldObjectType::Resource,       100, false, true,  false, { kSurvivalItemWood,  "wood",  2, 4 }, {} },
            { 2, "rock",       WorldObjectType::Resource,       150, false, true,  false, { kSurvivalItemStone, "stone", 2, 5 }, {} },
            { 3, "bush",       WorldObjectType::Resource,        50, false, true,  false, { kSurvivalItemFiber, "fiber", 1, 2 }, {} },
            { 4, "foundation", WorldObjectType::PlacedBuilding, 250, true,  false, true,  {}, {{
                { kSurvivalItemWood,  "wood", 10 },
                { kSurvivalItemStone, "stone", 4 },
                {}
            }} },
            { 5, "chest",      WorldObjectType::Container,      150, true,  false, true,  {}, {{
                { kSurvivalItemWood, "wood", 8 },
                {},
                {}
            }} },
        }};
    }

    const WorldObjectTemplateDefinition* FindWorldObjectTemplate(uint32_t templateId)
    {
        for (const auto& entry : Templates)
        {
            if (entry.TemplateId == templateId)
                return &entry;
        }

        return nullptr;
    }
}
