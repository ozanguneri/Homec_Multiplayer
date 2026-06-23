#include "Homec/Engine/MonsterSpawner.h"

#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/Input.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/ColliderComponent.h"
#include "Homec/Engine/RigidbodyComponent.h"
#include "Homec/Engine/AnimatorComponent.h"
#include "Homec/Engine/MonsterAIController.h"

#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"

#include <Windows.h>
#include <DirectXMath.h>
#include <string>
#include <atomic>

using namespace DirectX;
using namespace Homec::Engine;
using Homec::Renderer::Model;
using Homec::Renderer::DX11Renderer;

namespace
{
    // Per-process spawn counter for unique entity names.
    std::atomic<int> g_GolemCounter{ 0 };

    Model* LoadVolcanicGolemModel(DX11Renderer* renderer)
    {
        if (!renderer) return nullptr;

        std::wstring assetsW = renderer->GetAssetsPath();
        std::string  assets(assetsW.begin(), assetsW.end());
        std::string  base = assets + "/Monsters/Volcanic_Golem/";

        Model* model = new Model();
        if (!model->LoadFromFile(base + "T-Pose.fbx", renderer->GetDevice()))
        {
            OutputDebugStringA("[MonsterSpawner] T-Pose.fbx yuklenemedi\n");
            delete model;
            return nullptr;
        }

        // Load all clips. Names below are the ones we feed to AnimatorComponent.
        model->LoadAnimFromFile(base + "idle.fbx",     "idle");
        model->LoadAnimFromFile(base + "walking.fbx",  "walk");
        model->LoadAnimFromFile(base + "attack_1.fbx", "attack_1");
        model->LoadAnimFromFile(base + "attack_2.fbx", "attack_2");
        model->LoadAnimFromFile(base + "death.fbx",    "death");

        model->SetActiveClip("idle");
        return model;
    }
}

Entity* MonsterSpawner::SpawnVolcanicGolem(Scene* scene,
                                           DX11Renderer* renderer,
                                           const XMFLOAT3& position,
                                           Entity* player)
{
    if (!scene || !renderer)
    {
        OutputDebugStringA("[MonsterSpawner] scene/renderer null\n");
        return nullptr;
    }

    Model* model = LoadVolcanicGolemModel(renderer);
    if (!model) return nullptr;

    int idx = g_GolemCounter.fetch_add(1);
    auto* ent = new Entity("Volcanic_Golem_" + std::to_string(idx), "Monster");

    // --- Transform ---
    auto* tf = ent->AddComponent<TransformComponent>();
    tf->Position = position;
    tf->Scale    = { 0.02f, 0.02f, 0.02f }; // matches existing monster scale

    // --- Render ---
    auto* rc = ent->AddComponent<RenderComponent>();
    rc->SetModel(model);

    // --- Animator (owns the model so it gets cleaned up with the entity) ---
    auto* anim = ent->AddComponent<AnimatorComponent>();
    anim->SetModel(model);
    anim->SetOwnsModel(true);
    anim->RegisterClip(MonsterAnimState::Idle,   "idle",     /*loop*/ true);
    anim->RegisterClip(MonsterAnimState::Walk,   "walk",     /*loop*/ true);
    anim->RegisterClip(MonsterAnimState::Attack, "attack_1", /*loop*/ false);
    anim->RegisterClip(MonsterAnimState::Attack, "attack_2", /*loop*/ false);
    anim->RegisterClip(MonsterAnimState::Death,  "death",    /*loop*/ false);
    anim->Play(MonsterAnimState::Idle);

    // --- Collider (capsule) ---
    auto* col = ent->AddComponent<ColliderComponent>();
    col->Shape          = ColliderShape::Capsule;
    col->CapsuleRadius  = 0.6f;
    col->CapsuleHeight  = 2.2f;
    col->CenterOffset   = { 0.0f, 1.1f, 0.0f };
    col->BlocksMovement = true;
    col->LayerMask      = CollisionLayer::Environment;

    // --- Rigidbody ---
    auto* rb = ent->AddComponent<RigidbodyComponent>();
    rb->Mass       = 80.0f;
    rb->UseGravity = true;
    rb->IsStatic   = false;

    // --- AI ---
    auto* ai = ent->AddComponent<MonsterAIController>();
    ai->SetTarget(player);
    ai->MaxHP           = 100;
    ai->HP              = 100;
    ai->AttackDamage    = 15;
    ai->DetectionRange  = 15.0f;
    ai->AttackRange     = 2.0f;
    ai->PatrolRadius    = 8.0f;
    ai->MoveSpeed       = 3.0f;
    ai->RotationLerp    = 8.0f;
    ai->AttackCooldown  = 1.5f;
    ai->IdleDuration    = 2.0f;
    ai->GroundY         = position.y;

    scene->AddEntity(ent);

    OutputDebugStringA(("[MonsterSpawner] Volcanic_Golem spawn idx=" +
                        std::to_string(idx) + "\n").c_str());
    return ent;
}

void MonsterSpawner::HandleAdminSpawnHotkey(Scene* scene,
                                            DX11Renderer* renderer,
                                            Entity* player,
                                            int  virtualKey,
                                            bool requireShift)
{
    static bool s_KeyWasDown = false;

    bool down = Input::IsKeyDown(virtualKey);
    bool shiftOk = !requireShift ||
                   Input::IsKeyDown(VK_LSHIFT) ||
                   Input::IsKeyDown(VK_RSHIFT);

    bool justPressed = down && !s_KeyWasDown && shiftOk;
    s_KeyWasDown = down;

    if (!justPressed) return;
    if (!scene || !renderer) return;

    // Spawn near player (or at origin if no player set).
    XMFLOAT3 pos = { 0, 0, 0 };
    if (player)
    {
        if (auto* tf = player->GetComponent<TransformComponent>())
        {
            // 4 units in front of player (assumes +Z forward).
            XMFLOAT3 fwd = tf->Forward();
            pos = {
                tf->Position.x + fwd.x * 4.0f,
                tf->Position.y,
                tf->Position.z + fwd.z * 4.0f
            };
        }
    }
    SpawnVolcanicGolem(scene, renderer, pos, player);
}
