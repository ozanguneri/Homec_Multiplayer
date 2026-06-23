#pragma once
//
// MonsterSpawner
// --------------
// Convenience factory that builds a fully-wired Volcanic_Golem entity
// (Transform + Render + Animator + Collider + Rigidbody + AI) and adds it
// to the given Scene. Optionally bound to the H key for admin-style spawning.
//
#include <DirectXMath.h>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer { class DX11Renderer; class Model; }

namespace Homec::Engine
{
    class Entity;
    class Scene;

    class HOMEC_ENGINE_API MonsterSpawner
    {
    public:
        // Spawns a Volcanic_Golem at `position`, sets `player` as the AI
        // target, and adds the entity to `scene`. Returns the entity (owned
        // by the scene) or nullptr on failure.
        static Entity* SpawnVolcanicGolem(Scene* scene,
                                          Homec::Renderer::DX11Renderer* renderer,
                                          const DirectX::XMFLOAT3& position,
                                          Entity* player);

        // Edge-detected admin hotkey. Call once per frame from anywhere with
        // input access (e.g. inside HomecEngine::Update). Spawns a golem near
        // the player when the configured key is pressed.
        //
        // Default: Shift+M. Sade 'M' MonsterEditor tarafindan, sade 'H' ise
        // VegetationEditor / CharSelect admin paneli tarafindan kullanildigi
        // icin Shift birlesimi seciliyor. Override edilebilir.
        static void HandleAdminSpawnHotkey(Scene* scene,
                                           Homec::Renderer::DX11Renderer* renderer,
                                           Entity* player,
                                           int  virtualKey   = 'M',
                                           bool requireShift = true);
    };
}
