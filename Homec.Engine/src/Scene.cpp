#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/CameraComponent.h"
#include "Homec/Engine/DistanceVisibilityManager.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Mesh.h"
#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/Material.h"
#include "Homec/Renderer/Terrain.h"
#include "Homec/Renderer/Light.h"
#include "Homec/Engine/LightComponent.h"
#include "Homec/Engine/ColliderComponent.h"
#include "Homec/Engine/RigidbodyComponent.h"
#include "Homec/Engine/AnimationComponent.h"
#include "Homec/Engine/AnimatorComponent.h"
#include "Homec/Engine/CharacterAnimatorComponent.h"
#include "Homec/Engine/MountAttachmentComponent.h"
#include "Homec/Engine/WeaponAttachmentComponent.h"
#include "Homec/Engine/WeaponFlameComponent.h"
#include "Homec/Engine/ModularCharacterComponent.h"
#include "Homec/Engine/AudioSystem.h"
#include "Homec/Engine/AudioComponent.h"
#include "Homec/Engine/CollisionManager.h"
#include "Homec/Engine/PlayerController.h"
#include "Homec/Engine/MonsterAIController.h"
#include "Homec/Engine/EngineRuntimeConfig.h"
#include <fstream>
#include "Homec/Engine/Input.h"
#include <Windows.h>
#include <algorithm>
#include <filesystem>
#include <cmath>
#include <cstdio>
#include <utility>
#include <unordered_map>

using namespace DirectX;
using namespace Homec::Engine;
using namespace Homec::Renderer;

// ---------------------------------------------------------------------------
// Frustum culling helpers
// ---------------------------------------------------------------------------
struct FrustumPlanes { XMFLOAT4 P[6]; };

static void ExtractFrustum(const XMMATRIX& vp, FrustumPlanes& f)
{
    XMFLOAT4X4 m;
    XMStoreFloat4x4(&m, vp);

    // Left, Right, Bottom, Top, Near, Far
    f.P[0] = { m._14 + m._11, m._24 + m._21, m._34 + m._31, m._44 + m._41 };
    f.P[1] = { m._14 - m._11, m._24 - m._21, m._34 - m._31, m._44 - m._41 };
    f.P[2] = { m._14 + m._12, m._24 + m._22, m._34 + m._32, m._44 + m._42 };
    f.P[3] = { m._14 - m._12, m._24 - m._22, m._34 - m._32, m._44 - m._42 };
    f.P[4] = { m._13,         m._23,          m._33,          m._43          };
    f.P[5] = { m._14 - m._13, m._24 - m._23, m._34 - m._33, m._44 - m._43 };

    for (int i = 0; i < 6; i++)
    {
        float len = sqrtf(f.P[i].x * f.P[i].x + f.P[i].y * f.P[i].y + f.P[i].z * f.P[i].z);
        if (len > 1e-8f)
        {
            float inv = 1.0f / len;
            f.P[i].x *= inv;  f.P[i].y *= inv;
            f.P[i].z *= inv;  f.P[i].w *= inv;
        }
    }
}

static bool SphereInFrustum(const FrustumPlanes& f, const XMFLOAT3& center, float radius)
{
    for (int i = 0; i < 6; i++)
    {
        float d = f.P[i].x * center.x + f.P[i].y * center.y +
                  f.P[i].z * center.z + f.P[i].w;
        if (d < -radius) return false;
    }
    return true;
}

static float GetEffectiveViewDistance(const RenderComponent& renderable,
                                      float globalViewDistance,
                                      const DistanceVisibilityManager* visibilityMgr)
{
    if (visibilityMgr && visibilityMgr->IsEnabled())
        return visibilityMgr->GetSettings().DistanceFor(renderable.GetCategory());

    RenderDistanceSettings defaults;
    return (std::max)(globalViewDistance, defaults.DistanceFor(renderable.GetCategory()));
}

static float StableEntityDrawSample(const Entity& entity)
{
    uint32_t hash = 2166136261u;
    for (unsigned char ch : entity.Name)
    {
        hash ^= ch;
        hash *= 16777619u;
    }
    return static_cast<float>(hash & 0xFFFFu) / 65535.0f;
}

static float GetLODBiasedDistance(float distanceXZ, float lodBias)
{
    if (lodBias <= 0.001f)
        return distanceXZ;

    const float clampedBias = std::clamp(lodBias, 0.0f, 2.0f);
    return distanceXZ * (1.0f + clampedBias * 0.5f);
}

static bool ShouldDrawForGrassDensity(const Entity& entity,
                                      const RenderComponent& renderable,
                                      float grassDensityMul)
{
    if (renderable.GetCategory() != RenderCategory::Grass)
        return true;
    if (grassDensityMul >= 0.999f)
        return true;
    if (grassDensityMul <= 0.001f)
        return false;

    return StableEntityDrawSample(entity) <= grassDensityMul;
}

static bool EntityNeedsFrameUpdate(Entity* entity)
{
    if (!entity)
        return false;

    if (entity->GetComponent<PlayerController>() ||
        entity->GetComponent<MonsterAIController>() ||
        entity->GetComponent<AnimationComponent>() ||
        entity->GetComponent<AnimatorComponent>() ||
        entity->GetComponent<CharacterAnimatorComponent>() ||
        entity->GetComponent<ModularCharacterComponent>() ||
        entity->GetComponent<MountAttachmentComponent>() ||
        entity->GetComponent<WeaponFlameComponent>())
    {
        return true;
    }

    if (auto* rb = entity->GetComponent<RigidbodyComponent>())
        return !rb->IsStatic;

    if (auto* renderable = entity->GetComponent<RenderComponent>())
    {
        auto* model = renderable->GetModel();
        if (model && model->HasSkinning())
            return true;
    }

    return false;
}

static bool IsActorAnimationLODTarget(const Entity& entity,
                                      const RenderComponent& renderable,
                                      const ModularCharacterComponent* modular)
{
    if (entity.Tag == "Player")
        return false;

    if (entity.Tag == "Monster" || entity.Tag == "Citizen" || entity.Tag == "Animal" || entity.Tag == "Npc" || entity.Tag == "RemotePlayer")
        return true;

    const RenderCategory category = renderable.GetCategory();
    if (category == RenderCategory::Npc ||
        category == RenderCategory::Citizen ||
        category == RenderCategory::Player)
    {
        return true;
    }

    return modular != nullptr;
}

static bool ShouldSkipFrustumCull(const RenderComponent& renderable)
{
    // Large architectural assets often have pivots/bounds centers that do not
    // represent the currently visible wall segment well. Distance culling is
    // still applied, but skipping frustum culling prevents angle-dependent
    // pop-out when the player stands close to a castle or long wall piece.
    return renderable.GetCategory() == RenderCategory::Building;
}

static float GetVisibilityDistanceXZ(const RenderComponent& renderable,
                                     const TransformComponent& transform,
                                     const XMFLOAT3& cameraPos)
{
    const XMFLOAT3 visCenter = renderable.GetVisibilityCenterWorld(transform);
    const float edx = visCenter.x - cameraPos.x;
    const float edz = visCenter.z - cameraPos.z;
    return sqrtf(edx * edx + edz * edz) - renderable.GetVisibilityRadiusXZ(transform);
}

static float GetShadowExtentCap(int shadowMapSize)
{
    if (shadowMapSize >= 4096)
        return 260.0f;
    if (shadowMapSize >= 2048)
        return 220.0f;
    return 180.0f;
}

static float GetShadowCasterMaxDistance(RenderCategory category, float shadowExtent)
{
    float categoryDistance = shadowExtent;
    switch (category)
    {
    case RenderCategory::Building:  categoryDistance = 240.0f; break;
    case RenderCategory::Tree:      categoryDistance = 175.0f; break;
    case RenderCategory::Bush:      categoryDistance = 95.0f;  break;
    case RenderCategory::Rock:      categoryDistance = 150.0f; break;
    case RenderCategory::SmallProp: categoryDistance = 105.0f; break;
    case RenderCategory::Grass:     categoryDistance = 45.0f;  break;
    case RenderCategory::Generic:   categoryDistance = 130.0f; break;
    case RenderCategory::Terrain:   return shadowExtent;
    default:                        categoryDistance = 120.0f; break;
    }
    return (std::min)(categoryDistance, shadowExtent);
}

static bool ShouldRenderShadowCaster(const RenderComponent& renderable,
                                     const TransformComponent& transform,
                                     float distanceXZ,
                                     float shadowExtent)
{
    if (renderable.GetTerrain())
        return true;

    const RenderCategory category = renderable.GetCategory();
    if (distanceXZ > GetShadowCasterMaxDistance(category, shadowExtent))
        return false;

    const float radiusXZ = renderable.GetVisibilityRadiusXZ(transform);
    if (radiusXZ < 0.75f && distanceXZ > 35.0f)
        return false;
    if (radiusXZ < 1.75f && distanceXZ > 70.0f)
        return false;

    return true;
}

static bool PassesViewCulling(const RenderComponent& renderable,
                              const TransformComponent& transform,
                              const FrustumPlanes& frustum,
                              const XMFLOAT3& cameraPos,
                              float globalViewDistance,
                              const DistanceVisibilityManager* visibilityMgr,
                              bool honorFrustumSkip)
{
    if (renderable.GetTerrain())
        return true;

    const XMFLOAT3 visCenter = renderable.GetVisibilityCenterWorld(transform);
    const float radius = renderable.GetVisibilityRadiusWorld(transform);
    const bool skipFrustum = honorFrustumSkip && ShouldSkipFrustumCull(renderable);
    if (!skipFrustum && !SphereInFrustum(frustum, visCenter, radius))
        return false;

    const float dist = GetVisibilityDistanceXZ(renderable, transform, cameraPos);
    const float maxVisibleDist = GetEffectiveViewDistance(renderable, globalViewDistance, visibilityMgr);
    return dist <= maxVisibleDist;
}

// ---------------------------------------------------------------------------
static std::filesystem::path FindAssetsPath()
{
    auto dir = std::filesystem::current_path();
    for (int i = 0; i < 6; i++)
    {
        auto candidate = dir / "Homec.Renderer" / "assets";
        if (std::filesystem::exists(candidate))
            return candidate;
        auto parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }

    wchar_t exePath[MAX_PATH];
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    dir = std::filesystem::path(exePath).parent_path();
    for (int i = 0; i < 6; i++)
    {
        auto candidate = dir / "Homec.Renderer" / "assets";
        if (std::filesystem::exists(candidate))
            return candidate;
        auto parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }

    return std::filesystem::current_path().parent_path() / "Homec.Renderer" / "assets";
}

namespace
{
    void ApplySceneCameraProjection(CameraComponent* camera, int viewportW, int viewportH)
    {
        if (!camera)
            return;

        const float width = static_cast<float>(
            viewportW > 0 ? viewportW : EngineRuntimeConfig::DefaultViewportWidth);
        float height = static_cast<float>(
            viewportH > 0 ? viewportH : EngineRuntimeConfig::DefaultViewportHeight);

        if (height <= 0.0f)
            height = 1.0f;

        camera->SetProjection(width, height);
    }

    std::filesystem::path GetCameraConfigPath()
    {
        return LR"(C:\Projects\Homec\Homec.AdminPanel\camera_settings.txt)";
    }

    float StableNameSeed(const std::string& name)
    {
        uint32_t hash = 2166136261u;
        for (unsigned char ch : name)
        {
            hash ^= ch;
            hash *= 16777619u;
        }
        return static_cast<float>(hash & 0xFFFFu) / 65535.0f;
    }
}

void Scene::Clear()
{
    for (auto* entity : m_Entities)
    {
        if (entity)
        {
            if (m_VisibilityMgr) m_VisibilityMgr->OnEntityRemoved(entity);
            entity->DestroyAllComponents();
            delete entity;
        }
    }
    m_Entities.clear();
    m_CollisionManager.InvalidateCache();
    m_MainCamera = nullptr;
    m_TotalTime  = 0.0f;
    m_HasMoveTarget = false;
    m_MoveBlockedFrames = 0;
    m_MoveTargetIndicatorAlpha = 0.0f;
    m_MoveTargetIndicatorAge = 0.0f;
    InvalidateEntityCache();
}

void Scene::AddEntity(Entity* entity)
{
    if (entity)
    {
        m_Entities.push_back(entity);
        m_EntityCacheDirty = true;
        m_CollisionManager.InvalidateCache();
        InvalidateRenderCache();
    }
}

void Scene::SetMainCamera(CameraComponent* cam)
{
    m_MainCamera = cam;
    ApplySceneCameraProjection(m_MainCamera, m_ViewportW, m_ViewportH);
}

void Scene::SetViewportSize(int w, int h)
{
    if (w <= 0 || h <= 0)
        return;

    m_ViewportW = w;
    m_ViewportH = h;
    ApplySceneCameraProjection(m_MainCamera, m_ViewportW, m_ViewportH);
}

void Scene::SetClickMoveTarget(const XMFLOAT3& target)
{
    m_MoveTarget = target;
    m_HasMoveTarget = true;
    m_MoveBlockedFrames = 0;
    m_MoveTargetIndicatorPos = target;
    m_MoveTargetIndicatorAlpha = 1.0f;
    m_MoveTargetIndicatorAge = 0.0f;
}

bool Scene::TrySetClickMoveTargetFromMouse(const XMFLOAT3& fallbackPlanePos)
{
    if (m_ViewportW <= 0 || m_ViewportH <= 0 || !m_MainCamera)
        return false;

    XMMATRIX invViewProj = XMMatrixInverse(nullptr,
        m_MainCamera->GetView() * m_MainCamera->GetProjection());

    float ndcX =  (2.0f * Input::MouseScreenX / (float)m_ViewportW) - 1.0f;
    float ndcY = -(2.0f * Input::MouseScreenY / (float)m_ViewportH) + 1.0f;

    XMVECTOR rayNear = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invViewProj);
    XMVECTOR rayFar  = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invViewProj);
    XMVECTOR rayDir  = XMVector3Normalize(rayFar - rayNear);

    XMFLOAT3 ro, rd;
    XMStoreFloat3(&ro, rayNear);
    XMStoreFloat3(&rd, rayDir);

    Entity* terrainEntity = m_CachedTerrain;
    auto* terrainRC = terrainEntity ? terrainEntity->GetComponent<RenderComponent>() : nullptr;
    auto* terrainT  = terrainEntity ? terrainEntity->GetComponent<TransformComponent>() : nullptr;
    auto* terrain   = terrainRC ? terrainRC->GetTerrain() : nullptr;

    if (terrain)
    {
        float offX = terrainT ? terrainT->Position.x : 0.0f;
        float offY = terrainT ? terrainT->Position.y : 0.0f;
        float offZ = terrainT ? terrainT->Position.z : 0.0f;

        const int   steps   = 512;
        const float terrainSpanX = (std::max)(1.0f, (terrain->GetWidth() - 1) * terrain->GetWorldScale());
        const float terrainSpanZ = (std::max)(1.0f, (terrain->GetHeight() - 1) * terrain->GetWorldScale());
        const float terrainSpan  = (std::max)(terrainSpanX, terrainSpanZ);
        const float maxDist = (std::max)(terrainSpan * 1.5f, std::fabs(ro.y - offY) + 256.0f);
        const float step    = maxDist / static_cast<float>(steps);

        float prevT = 0.0f;
        float prevDelta = 0.0f;
        bool havePrev = false;
        for (int i = 0; i <= steps; i++)
        {
            const float t  = step * static_cast<float>(i);
            const float wx = ro.x + rd.x * t;
            const float wy = ro.y + rd.y * t;
            const float wz = ro.z + rd.z * t;
            const float ty = terrain->GetHeightAtWorld(wx - offX, wz - offZ) + offY;
            const float delta = wy - ty;

            if (delta <= 0.0f)
            {
                float hitT = t;
                if (havePrev && prevDelta > 0.0f)
                {
                    float lo = prevT;
                    float hi = t;
                    for (int refine = 0; refine < 12; ++refine)
                    {
                        const float mid = (lo + hi) * 0.5f;
                        const float mx = ro.x + rd.x * mid;
                        const float my = ro.y + rd.y * mid;
                        const float mz = ro.z + rd.z * mid;
                        const float mty = terrain->GetHeightAtWorld(mx - offX, mz - offZ) + offY;
                        if (my <= mty)
                            hi = mid;
                        else
                            lo = mid;
                    }
                    hitT = hi;
                }

                const float hitX = ro.x + rd.x * hitT;
                const float hitZ = ro.z + rd.z * hitT;
                const float hitY = terrain->GetHeightAtWorld(hitX - offX, hitZ - offZ) + offY;
                SetClickMoveTarget({ hitX, hitY, hitZ });
                return true;
            }

            prevT = t;
            prevDelta = delta;
            havePrev = true;
        }
    }

    if (fabsf(rd.y) > 0.001f)
    {
        float t = (fallbackPlanePos.y - ro.y) / rd.y;
        if (t > 0.0f)
        {
            SetClickMoveTarget({ ro.x + rd.x * t, fallbackPlanePos.y, ro.z + rd.z * t });
            return true;
        }
    }

    return false;
}

void Scene::DrawMoveTargetIndicator(DX11Renderer& renderer,
                                    const XMMATRIX& viewProj,
                                    bool manageBatch)
{
    if (m_MoveTargetIndicatorAlpha <= 0.01f || m_ViewportW <= 0 || m_ViewportH <= 0)
        return;
    if (manageBatch)
        renderer.BeginUI();
    const XMFLOAT3 gp = {
        m_MoveTargetIndicatorPos.x,
        m_MoveTargetIndicatorPos.y + 0.035f,
        m_MoveTargetIndicatorPos.z
    };
    auto projectWorld = [&](const XMFLOAT3& wp, XMFLOAT2& out) -> bool
    {
        const XMVECTOR clip = XMVector4Transform(XMVectorSet(wp.x, wp.y, wp.z, 1.0f), viewProj);
        const float w = XMVectorGetW(clip);
        if (w <= 0.01f)
            return false;
        out.x = (XMVectorGetX(clip) / w * 0.5f + 0.5f) * static_cast<float>(m_ViewportW);
        out.y = (-XMVectorGetY(clip) / w * 0.5f + 0.5f) * static_cast<float>(m_ViewportH);
        return true;
    };
    auto projectGround = [&](float x, float z, XMFLOAT2& out) -> bool
    {
        return projectWorld(XMFLOAT3{ x, gp.y, z }, out);
    };
    auto drawWorldLine = [&](float x0, float z0, float x1, float z1,
                             float r, float g, float b, float a, float thickness)
    {
        XMFLOAT2 p0{}, p1{};
        if (projectGround(x0, z0, p0) && projectGround(x1, z1, p1))
            renderer.DrawLineUI(p0.x, p0.y, p1.x, p1.y, r, g, b, a, thickness);
    };
    auto drawWorldSegment = [&](const XMFLOAT3& p0w, const XMFLOAT3& p1w,
                                float r, float g, float b, float a, float thickness)
    {
        XMFLOAT2 p0{}, p1{};
        if (projectWorld(p0w, p0) && projectWorld(p1w, p1))
            renderer.DrawLineUI(p0.x, p0.y, p1.x, p1.y, r, g, b, a, thickness);
    };
    XMFLOAT2 center{};
    if (!projectGround(gp.x, gp.z, center))
    {
        if (manageBatch)
            renderer.EndUI();
        return;
    }
    const float alpha = m_MoveTargetIndicatorAlpha;
    const float shimmer = 0.5f + 0.5f * sinf(m_TotalTime * 10.0f);
    const float radius = 0.58f + shimmer * 0.04f;
    const float twoPi = 6.28318530718f;
    const float beamHeight = 0.532f + shimmer * 0.07f;
    const float beamBaseY = gp.y + 0.04f;
    constexpr int verticalSegments = 5;
    for (int i = 0; i < verticalSegments; ++i)
    {
        const float t0 = static_cast<float>(i) / static_cast<float>(verticalSegments);
        const float t1 = static_cast<float>(i + 1) / static_cast<float>(verticalSegments);
        const float fade = (1.0f - t0) * (1.0f - t0);
        const float y0 = beamBaseY + beamHeight * t0;
        const float y1 = beamBaseY + beamHeight * t1;
        drawWorldSegment(XMFLOAT3{ gp.x, y0, gp.z }, XMFLOAT3{ gp.x, y1, gp.z },
                         1.0f, 0.72f, 0.10f, alpha * 0.18f * fade, 9.4f - t0 * 2.25f);
        drawWorldSegment(XMFLOAT3{ gp.x, y0, gp.z }, XMFLOAT3{ gp.x, y1, gp.z },
                         1.0f, 0.94f, 0.38f, alpha * 0.42f * fade, 2.05f - t0 * 0.85f);
    }
    const float spiralRot = m_TotalTime * 5.2f;
    constexpr int spiralSegments = 24;
    for (int i = 0; i < spiralSegments; ++i)
    {
        const float t0 = static_cast<float>(i) / static_cast<float>(spiralSegments);
        const float t1 = static_cast<float>(i + 1) / static_cast<float>(spiralSegments);
        const float a0 = spiralRot + t0 * twoPi * 1.75f;
        const float a1 = spiralRot + t1 * twoPi * 1.75f;
        const float r0 = 0.20f * (1.0f - t0 * 0.52f);
        const float r1 = 0.20f * (1.0f - t1 * 0.52f);
        const float fade = (1.0f - t0) * (1.0f - t0);
        drawWorldSegment(XMFLOAT3{ gp.x + cosf(a0) * r0, beamBaseY + beamHeight * t0, gp.z + sinf(a0) * r0 },
                         XMFLOAT3{ gp.x + cosf(a1) * r1, beamBaseY + beamHeight * t1, gp.z + sinf(a1) * r1 },
                         1.0f, 0.80f, 0.14f, alpha * 0.38f * fade, 2.05f);
    }

    const float baseRot = m_TotalTime * 0.70f;
    const float glyphRot = -m_TotalTime * 0.42f;
    const float midRadius = radius * 0.73f;
    const float glyphRadius = radius * 0.46f;
    for (int i = 0; i < 18; ++i)
    {
        const float a0 = baseRot + (static_cast<float>(i) / 18.0f) * twoPi;
        const float a1 = a0 + twoPi / 18.0f * 0.38f;
        drawWorldLine(gp.x + cosf(a0) * radius, gp.z + sinf(a0) * radius,
                      gp.x + cosf(a1) * radius, gp.z + sinf(a1) * radius,
                      1.0f, 0.84f, 0.08f, alpha * 0.68f, 1.35f);
    }
    for (int i = 0; i < 12; ++i)
    {
        const float a0 = -baseRot * 1.25f + (static_cast<float>(i) / 12.0f) * twoPi;
        const float a1 = a0 + twoPi / 12.0f * 0.46f;
        drawWorldLine(gp.x + cosf(a0) * midRadius, gp.z + sinf(a0) * midRadius,
                      gp.x + cosf(a1) * midRadius, gp.z + sinf(a1) * midRadius,
                      1.0f, 0.92f, 0.20f, alpha * 0.36f, 0.9f);
    }
    for (int i = 0; i < 8; ++i)
    {
        const float a = glyphRot + (static_cast<float>(i) / 8.0f) * twoPi;
        const float r0 = radius * 0.56f;
        const float r1 = (i % 2 == 0) ? radius * 0.84f : radius * 0.77f;
        drawWorldLine(gp.x + cosf(a) * r0, gp.z + sinf(a) * r0,
                      gp.x + cosf(a) * r1, gp.z + sinf(a) * r1,
                      1.0f, 0.76f, 0.03f, alpha * 0.50f, (i % 2 == 0) ? 1.15f : 0.85f);
    }
    for (int t = 0; t < 2; ++t)
    {
        const float triOffset = glyphRot + static_cast<float>(t) * twoPi / 6.0f;
        for (int i = 0; i < 3; ++i)
        {
            const float a0 = triOffset + (static_cast<float>(i) / 3.0f) * twoPi;
            const float a1 = triOffset + (static_cast<float>(i + 1) / 3.0f) * twoPi;
            drawWorldLine(gp.x + cosf(a0) * glyphRadius, gp.z + sinf(a0) * glyphRadius,
                          gp.x + cosf(a1) * glyphRadius, gp.z + sinf(a1) * glyphRadius,
                          1.0f, 0.96f, 0.28f, alpha * 0.42f, 0.95f);
        }
    }
    for (int i = 0; i < 4; ++i)
    {
        const float a = baseRot * 0.55f + (static_cast<float>(i) / 4.0f) * twoPi;
        const float wing = 0.24f;
        const float tipR = radius * 0.98f;
        const float baseR = radius * 0.76f;
        const float tx = gp.x + cosf(a) * tipR;
        const float tz = gp.z + sinf(a) * tipR;
        drawWorldLine(tx, tz,
                      gp.x + cosf(a - wing) * baseR, gp.z + sinf(a - wing) * baseR,
                      1.0f, 0.78f, 0.02f, alpha * 0.78f, 1.3f);
        drawWorldLine(tx, tz,
                      gp.x + cosf(a + wing) * baseR, gp.z + sinf(a + wing) * baseR,
                      1.0f, 0.78f, 0.02f, alpha * 0.78f, 1.3f);
    }
    const float dotR = (std::max)(1.35f, radius * 2.4f);
    renderer.DrawFilledEllipseUI(center.x, center.y, dotR, dotR,
        1.0f, 0.88f, 0.12f, alpha * 0.16f);
    if (manageBatch)
        renderer.EndUI();
}

void Scene::RemoveEntity(Entity* entity)
{
    if (!entity) return;

    auto it = std::find(m_Entities.begin(), m_Entities.end(), entity);
    if (it != m_Entities.end())
    {
        if (m_MainCamera && m_MainCamera->GetOwner() == entity)
            m_MainCamera = nullptr;

        if (m_VisibilityMgr) m_VisibilityMgr->OnEntityRemoved(entity);
        (*it)->DestroyAllComponents();
        delete *it;
        m_Entities.erase(it);
        m_EntityCacheDirty = true;
        m_LightCacheEntries.clear();
        m_CollisionManager.InvalidateCache();
        InvalidateRenderCache();
    }
}

Entity* Scene::FindEntityByName(const std::string& name) const
{
    for (auto* entity : m_Entities)
        if (entity && entity->Name == name)
            return entity;
    return nullptr;
}

std::vector<Entity*> Scene::FindEntitiesByTag(const std::string& tag) const
{
    std::vector<Entity*> result;
    for (auto* entity : m_Entities)
        if (entity && entity->Tag == tag)
            result.push_back(entity);
    return result;
}

void Scene::InvalidateEntityCache()
{
    m_CachedPlayer  = nullptr;
    m_CachedTerrain = nullptr;
    m_LightCacheEntries.clear();
    m_EntityCacheDirty = true;
    m_ShadowAnchorInitialized = false;
    InvalidateRenderCache();
    // Yeni harita yuklendiginde orbit mesafesini default'a sifirla,
    // boylece bir onceki haritada zoom-in olduysa yeni karakter gozukmez sorunu olusmaz.
    m_OrbitDist = 30.0f;
    LoadCameraConfig();
}

uint64_t Scene::RenderCellKey(int cellX, int cellZ)
{
    return (static_cast<uint64_t>(static_cast<uint32_t>(cellX)) << 32) |
           static_cast<uint32_t>(cellZ);
}

bool Scene::IsRenderCacheAlwaysVisible(RenderComponent* renderable)
{
    return renderable && renderable->GetTerrain();
}

bool Scene::IsRenderCacheDynamicEntity(Entity* entity, RenderComponent* renderable)
{
    if (!entity || !renderable || renderable->GetTerrain())
        return false;

    if (entity->Tag == "Player" || entity->Tag == "Monster" || entity->Tag == "Citizen" || entity->Tag == "Animal" || entity->Tag == "Npc" ||
        entity->Tag == "Dynamic" || entity->Tag == "Projectile" || entity->Tag == "LootBox")
    {
        return true;
    }

    if (entity->GetComponent<PlayerController>() ||
        entity->GetComponent<MonsterAIController>() ||
        entity->GetComponent<AnimationComponent>() ||
        entity->GetComponent<AnimatorComponent>() ||
        entity->GetComponent<CharacterAnimatorComponent>() ||
        entity->GetComponent<ModularCharacterComponent>() ||
        entity->GetComponent<WeaponAttachmentComponent>() ||
        entity->GetComponent<WeaponFlameComponent>() ||
        entity->GetComponent<MountAttachmentComponent>())
    {
        return true;
    }

    if (auto* rb = entity->GetComponent<RigidbodyComponent>())
        return !rb->IsStatic;

    if (auto* model = renderable->GetModel())
        return model->HasSkinning();

    return false;
}

void Scene::InvalidateRenderCache()
{
    m_RenderCacheDirty = true;
    m_RenderCacheRefreshAccum = 0.0f;
}

void Scene::SetAnimationLODSettings(const AnimationLODSettings& settings)
{
    m_AnimationLODSettings = settings;
    if (m_AnimationLODSettings.NearDistance < 0.0f)
        m_AnimationLODSettings.NearDistance = 0.0f;
    if (m_AnimationLODSettings.MidDistance < m_AnimationLODSettings.NearDistance)
        m_AnimationLODSettings.MidDistance = m_AnimationLODSettings.NearDistance;
    if (m_AnimationLODSettings.FarDistance < m_AnimationLODSettings.MidDistance)
        m_AnimationLODSettings.FarDistance = m_AnimationLODSettings.MidDistance;
    if (m_AnimationLODSettings.MidUpdateInterval < 0.0f)
        m_AnimationLODSettings.MidUpdateInterval = 0.0f;
    if (m_AnimationLODSettings.FarUpdateInterval < m_AnimationLODSettings.MidUpdateInterval)
        m_AnimationLODSettings.FarUpdateInterval = m_AnimationLODSettings.MidUpdateInterval;
    if (m_AnimationLODSettings.MaxAccumulatedDelta < 0.05f)
        m_AnimationLODSettings.MaxAccumulatedDelta = 0.05f;
}

void Scene::RebuildRenderCache()
{
    m_RenderCacheEntries.clear();
    m_RenderDynamicEntries.clear();
    m_RenderAlwaysEntries.clear();
    m_RenderGrid.clear();
    m_RenderQueryScratch.clear();

    m_RenderCacheEntries.reserve(m_Entities.size());

    for (auto* entity : m_Entities)
    {
        if (!entity) continue;

        auto* renderable = entity->GetComponent<RenderComponent>();
        auto* transform = entity->GetComponent<TransformComponent>();
        if (!renderable || !transform) continue;

        RenderCacheEntry entry{};
        entry.EntityPtr = entity;
        entry.Renderable = renderable;
        entry.Transform = transform;
        entry.Modular = entity->GetComponent<ModularCharacterComponent>();
        entry.WeaponAttachment = entity->GetComponent<WeaponAttachmentComponent>();
        entry.WeaponFlame = entity->GetComponent<WeaponFlameComponent>();
        entry.Center = renderable->GetVisibilityCenterWorld(*transform);
        entry.RadiusXZ = renderable->GetVisibilityRadiusXZ(*transform);
        if (!std::isfinite(entry.RadiusXZ) || entry.RadiusXZ < 1.0f)
            entry.RadiusXZ = 1.0f;
        entry.Dynamic = IsRenderCacheDynamicEntity(entity, renderable);
        entry.AlwaysVisible = IsRenderCacheAlwaysVisible(renderable);

        const int entryIndex = static_cast<int>(m_RenderCacheEntries.size());
        m_RenderCacheEntries.push_back(entry);

        if (entry.AlwaysVisible)
        {
            m_RenderAlwaysEntries.push_back(entryIndex);
            continue;
        }

        if (entry.Dynamic)
        {
            m_RenderDynamicEntries.push_back(entryIndex);
            continue;
        }

        const float minX = entry.Center.x - entry.RadiusXZ;
        const float maxX = entry.Center.x + entry.RadiusXZ;
        const float minZ = entry.Center.z - entry.RadiusXZ;
        const float maxZ = entry.Center.z + entry.RadiusXZ;
        const int minCellX = static_cast<int>(floorf(minX / RENDER_GRID_CELL_SIZE));
        const int maxCellX = static_cast<int>(floorf(maxX / RENDER_GRID_CELL_SIZE));
        const int minCellZ = static_cast<int>(floorf(minZ / RENDER_GRID_CELL_SIZE));
        const int maxCellZ = static_cast<int>(floorf(maxZ / RENDER_GRID_CELL_SIZE));

        for (int cellZ = minCellZ; cellZ <= maxCellZ; ++cellZ)
        {
            for (int cellX = minCellX; cellX <= maxCellX; ++cellX)
                m_RenderGrid[RenderCellKey(cellX, cellZ)].Entries.push_back(entryIndex);
        }
    }

    m_RenderQueryMarks.assign(m_RenderCacheEntries.size(), 0);
    m_RenderQueryGeneration = 1;
    m_RenderCacheDirty = false;
}

const std::vector<int>& Scene::QueryRenderEntries(const XMFLOAT3& center,
                                                  float radius,
                                                  bool includeDynamic)
{
    if (m_RenderCacheDirty)
        RebuildRenderCache();

    m_RenderQueryScratch.clear();

    const uint32_t generation = m_RenderQueryGeneration++;
    if (m_RenderQueryGeneration == 0)
    {
        std::fill(m_RenderQueryMarks.begin(), m_RenderQueryMarks.end(), 0);
        m_RenderQueryGeneration = 1;
    }

    auto appendEntry = [&](int entryIndex)
    {
        if (entryIndex < 0 || entryIndex >= static_cast<int>(m_RenderCacheEntries.size()))
            return;

        if (m_RenderQueryMarks[entryIndex] == generation)
            return;

        m_RenderQueryMarks[entryIndex] = generation;
        m_RenderQueryScratch.push_back(entryIndex);
    };

    for (int entryIndex : m_RenderAlwaysEntries)
        appendEntry(entryIndex);

    if (includeDynamic)
    {
        for (int entryIndex : m_RenderDynamicEntries)
            appendEntry(entryIndex);
    }

    const float queryRadius = (std::max)(radius, RENDER_GRID_CELL_SIZE);
    const int minCellX = static_cast<int>(floorf((center.x - queryRadius) / RENDER_GRID_CELL_SIZE));
    const int maxCellX = static_cast<int>(floorf((center.x + queryRadius) / RENDER_GRID_CELL_SIZE));
    const int minCellZ = static_cast<int>(floorf((center.z - queryRadius) / RENDER_GRID_CELL_SIZE));
    const int maxCellZ = static_cast<int>(floorf((center.z + queryRadius) / RENDER_GRID_CELL_SIZE));

    for (int cellZ = minCellZ; cellZ <= maxCellZ; ++cellZ)
    {
        for (int cellX = minCellX; cellX <= maxCellX; ++cellX)
        {
            auto it = m_RenderGrid.find(RenderCellKey(cellX, cellZ));
            if (it == m_RenderGrid.end())
                continue;

            for (int entryIndex : it->second.Entries)
                appendEntry(entryIndex);
        }
    }

    return m_RenderQueryScratch;
}

void Scene::LoadCameraConfig()
{
    float p, lh, hr, od;
    std::ifstream f(GetCameraConfigPath());
    if (f.is_open() && f >> p >> lh >> hr >> od)
    {
        if (m_MainCamera)
        {
            if (auto* camT = m_MainCamera->GetOwner()->GetComponent<TransformComponent>())
            {
                if (std::isfinite(p))
                    camT->Rotation.x = p;
            }
        }
        if (std::isfinite(lh))
            m_CamLookAtHeight = lh;
        if (std::isfinite(hr))
            m_CamHeightRatio = hr;
        if (std::isfinite(od) && od >= 3.0f)
            m_OrbitDist = od;
        // Opsiyonel 5. alan: lateral offset (geriye uyumlu — yoksa 0 kalir)
        float lat;
        if (f >> lat)
        {
            // Legacy config'lerde kaymis goruntuyu ekranda ortaya cekmek icin
            // buyuk lateral offset kaydedilebiliyordu. Bu deger zoom'u artik
            // karakter yerine ekranin sag/altina goturmesin diye sifirliyoruz.
            if (std::isfinite(lat) && fabsf(lat) <= 3.0f)
                m_CamLateralOffset = lat;
            else
                m_CamLateralOffset = 0.0f;
        }
        else
        {
            m_CamLateralOffset = 0.0f;
        }
        // Opsiyonel 6. alan: max orbit distance (K kapaninca yazilan)
        float maxOd;
        if (f >> maxOd && std::isfinite(maxOd) && maxOd >= 3.0f)
            m_CamMaxOrbitDist = maxOd;
        if (m_CamMaxOrbitDist < m_OrbitDist)
            m_CamMaxOrbitDist = m_OrbitDist;
    }
}

void Scene::SaveCameraConfig()
{
    float p = 0.0f;
    if (m_MainCamera)
    {
        if (auto* camT = m_MainCamera->GetOwner()->GetComponent<TransformComponent>())
            p = camT->Rotation.x;
    }
    const auto cameraConfigPath = GetCameraConfigPath();
    std::filesystem::create_directories(cameraConfigPath.parent_path());
    std::ofstream f(cameraConfigPath);
    if (f.is_open())
        f << p << " " << m_CamLookAtHeight << " " << m_CamHeightRatio << " "
          << m_OrbitDist << " " << m_CamLateralOffset << " " << m_CamMaxOrbitDist;
}


void Scene::Update(float deltaTime)
{
    m_LastFrameDeltaTime = std::clamp(deltaTime, 0.0f, 0.25f);
    m_TotalTime += deltaTime;

    if (m_EditorBlocking || m_AdminNavigationOverride)
    {
        m_RenderCacheRefreshAccum += deltaTime;
        if (m_RenderCacheRefreshAccum >= 0.5f)
        {
            m_RenderCacheDirty = true;
            m_CollisionManager.InvalidateCache();
            m_RenderCacheRefreshAccum = 0.0f;
        }
    }
    else
    {
        m_RenderCacheRefreshAccum = 0.0f;
    }

#ifdef _DEBUG
    // ---- Gameplay state telemetry: 1 sn'de bir ----
    // Water reflection/refraction pass'lerinden sonra main camera ve hiz
    // beklenen sinirlarda kaldigini dogrulamak icin minimal log spam.
    m_DebugLogAccum += deltaTime;
    if (m_DebugLogAccum >= 1.0f)
    {
        m_DebugLogAccum = 0.0f;
        char buf[256];
        DirectX::XMFLOAT3 camPos{ 0,0,0 };
        if (m_MainCamera)
        {
            if (auto* camT = m_MainCamera->GetOwner()->GetComponent<TransformComponent>())
                camPos = camT->Position;
        }
        sprintf_s(buf,
            "[Scene] dt=%.4f  runSpeed=20.00  camPos=(%.2f,%.2f,%.2f)  "
            "viewport=%dx%d  orbit=%.2f\n",
            deltaTime, camPos.x, camPos.y, camPos.z,
            m_ViewportW, m_ViewportH, m_OrbitDist);
        OutputDebugStringA(buf);
    }
#endif

    // Rebuild cached pointers when the entity list changes (before entity updates)
    if (m_EntityCacheDirty)
    {
        m_CachedPlayer  = nullptr;
        m_CachedTerrain = nullptr;
        m_LightCacheEntries.clear();
        for (auto* e : m_Entities)
        {
            if (!e) continue;
            if (!m_CachedPlayer  && e->Tag  == "Player")  m_CachedPlayer  = e;
            if (!m_CachedTerrain && e->Name == "Terrain")  m_CachedTerrain = e;

            auto* light = e->GetComponent<LightComponent>();
            auto* transform = e->GetComponent<TransformComponent>();
            if (light && transform)
                m_LightCacheEntries.push_back({ light, transform });
        }
        m_EntityCacheDirty = false;
    }

    // --- Distance-culled entity updates ---
    // Get player position for distance check (from previous-frame cache)
    XMFLOAT3 playerPos = { 0, 0, 0 };
    bool hasPlayer = false;
    if (m_CachedPlayer)
    {
        auto* pt = m_CachedPlayer->GetComponent<TransformComponent>();
        if (pt) { playerPos = pt->Position; hasPlayer = true; }
    }

    for (auto entity : m_Entities)
    {
        if (!entity) continue;

        // Always update essential entities regardless of distance
        if (entity == m_CachedPlayer || entity == m_CachedTerrain ||
            (m_MainCamera && entity == m_MainCamera->GetOwner()))
        {
            entity->Update(deltaTime);
            continue;
        }

        if (!EntityNeedsFrameUpdate(entity))
            continue;

        // Distance cull: skip update for far-away entities
        if (hasPlayer)
        {
            auto* tf = entity->GetComponent<TransformComponent>();
            if (tf)
            {
                float dx = tf->Position.x - playerPos.x;
                float dz = tf->Position.z - playerPos.z;
                if (dx * dx + dz * dz > UPDATE_CULL_DISTANCE_SQ)
                    continue;
            }
        }

        entity->Update(deltaTime);
    }

    // --- Gather colliders for the frame (needed for player movement) ---
    m_CollisionManager.GatherColliders(m_Entities);

    // --- Player hareketi (click-to-move) ---
    Entity* player = m_CachedPlayer;
    const auto* mountAttachment = player ? player->GetComponent<MountAttachmentComponent>() : nullptr;
    const bool playerMounted = mountAttachment && mountAttachment->IsAttached();

    if (player && !m_ConsoleBlocking && !playerMounted)
    {
        auto* pt = player->GetComponent<TransformComponent>();
        auto* playerCtrl = player->GetComponent<PlayerController>();
        if (pt)
        {
            // Player run speed (1 unit = 1 metre kabulu altinda).
            // 20 m/s asset/animasyon TPS'i ile uyumlu calismak uzere ayarlanmistir;
            // degistirilmesi gerekirse animasyon playback rate da yeniden uyarlanmalidir.
            const float speedMul = (playerCtrl && playerCtrl->SpeedMultiplier > 0.0f)
                ? playerCtrl->SpeedMultiplier : 1.0f;
            const float baseMoveSpeed = 20.0f * speedMul;
            const float forwardMoveSpeed = baseMoveSpeed * 0.5f;
            const float backwardMoveSpeed = baseMoveSpeed * 0.15f;
            const float turnSpeed = 2.8f;
            bool moved = false;
            CharacterAnimatorComponent::MovementState animState = CharacterAnimatorComponent::MovementState::Idle;
            const bool adminFlyMode = playerCtrl && playerCtrl->FlyMode;

            if (adminFlyMode)
            {
                m_HasMoveTarget = false;
                m_MoveBlockedFrames = 0;
            }

            bool rightDown      = Input::IsKeyDown(VK_RBUTTON);
            bool rightJustPress = rightDown && !m_RightWasDown;

            // Sag tus basili tutulunca: toplam suruklenme mesafesini takip et
            if (rightDown)
                m_RightDragDist += abs(Input::MouseDeltaX);
            else
                m_RightDragDist = 0;

            const int dragThreshold = 5;

            // Suruklenme varsa: kamera yaw ve pitch'ini don
            if (rightDown && m_RightDragDist > dragThreshold && m_MainCamera)
            {
                auto* camT = m_MainCamera->GetOwner()->GetComponent<TransformComponent>();
                if (camT)
                {
                    camT->Rotation.y += Input::MouseDeltaX * 0.005f;
                    if (m_CameraAdjustMode)
                    {
                        camT->Rotation.x += Input::MouseDeltaY * 0.005f;
                        camT->Rotation.x = camT->Rotation.x < -1.5f ? -1.5f : (camT->Rotation.x > 1.5f ? 1.5f : camT->Rotation.x);
                    }
                }
            }

            // Ilk basilista (suruklenme yoksa): click-to-move hedefini belirle
            if (!adminFlyMode && rightJustPress)
                TrySetClickMoveTargetFromMouse(pt->Position);

            if (!adminFlyMode && m_LeftHoldClickMoveActive && Input::IsKeyDown(VK_LBUTTON))
                TrySetClickMoveTargetFromMouse(pt->Position);

            // Keyboard movement: W/S move along character facing, A/D rotate the character.
            // This is intentionally disabled in FlyMode because admin fly has its own WASD controls below.
            bool keyboardControlled = false;
            if (playerCtrl && !playerCtrl->FlyMode)
            {
                const bool wDown = Input::IsKeyDown('W');
                const bool sDown = Input::IsKeyDown('S');
                const bool aDown = Input::IsKeyDown('A');
                const bool dDown = Input::IsKeyDown('D');

                if (aDown)
                {
                    pt->Rotation.y -= turnSpeed * deltaTime;
                    keyboardControlled = true;
                }
                if (dDown)
                {
                    pt->Rotation.y += turnSpeed * deltaTime;
                    keyboardControlled = true;
                }

                float moveAxis = 0.0f;
                if (wDown) moveAxis += 1.0f;
                if (sDown) moveAxis -= 1.0f;
                if (std::abs(moveAxis) > 0.001f)
                {
                    const float fx = sinf(pt->Rotation.y);
                    const float fz = cosf(pt->Rotation.y);
                    const float moveSpeed = moveAxis < 0.0f ? backwardMoveSpeed : forwardMoveSpeed;
                    moved = playerCtrl->MoveAndSlide({ fx * moveAxis, 0.0f, fz * moveAxis }, moveSpeed, deltaTime, m_CollisionManager);
                    if (moved)
                        animState = moveAxis < 0.0f
                            ? CharacterAnimatorComponent::MovementState::Backward
                            : CharacterAnimatorComponent::MovementState::Forward;
                    keyboardControlled = true;
                }

                if (keyboardControlled)
                {
                    m_HasMoveTarget = false;
                    m_MoveBlockedFrames = 0;
                }
            }

            // Click-to-move hareketi - routed through PlayerController
            if (!adminFlyMode && !keyboardControlled && m_HasMoveTarget)
            {
                float dx = m_MoveTarget.x - pt->Position.x;
                float dz = m_MoveTarget.z - pt->Position.z;
                float distToTarget = sqrtf(dx * dx + dz * dz);
                const float arriveRadius = 0.65f;
                if (distToTarget > arriveRadius)
                {
                    float nx = dx / distToTarget;
                    float nz = dz / distToTarget;
                    float clickMoveSpeed = forwardMoveSpeed;
                    if (deltaTime > 0.0001f)
                    {
                        const float maxStep = distToTarget - arriveRadius;
                        clickMoveSpeed = (std::min)(clickMoveSpeed, maxStep / deltaTime);
                    }
                    if (clickMoveSpeed <= 0.001f)
                    {
                        m_HasMoveTarget = false;
                        m_MoveBlockedFrames = 0;
                        moved = false;
                    }
                    else if (playerCtrl)
                    {
                        moved = playerCtrl->MoveAndSlide({ nx, 0, nz }, clickMoveSpeed, deltaTime, m_CollisionManager);
                    }
                    else
                    {
                        // Fallback: direct collision-aware move via CollisionManager
                        XMFLOAT3 moveVec = { nx * clickMoveSpeed * deltaTime, 0, nz * clickMoveSpeed * deltaTime };
                        auto* col = player->GetComponent<ColliderComponent>();
                        float capH = col ? col->CapsuleHeight : 1.8f;
                        float capR = col ? col->CapsuleRadius : 0.35f;
                        pt->Position = m_CollisionManager.MoveCapsuleWithSliding(
                            pt->Position, moveVec, capH, capR, player);
                        moved = true;
                    }
                    if (moved)
                    {
                        const float ndx = m_MoveTarget.x - pt->Position.x;
                        const float ndz = m_MoveTarget.z - pt->Position.z;
                        const float newDist = sqrtf(ndx * ndx + ndz * ndz);
                        const bool closeEnough = newDist <= arriveRadius;
                        const bool notClosing = newDist >= distToTarget - 0.01f;
                        if (closeEnough || (notClosing && ++m_MoveBlockedFrames >= 4 && newDist <= 1.5f))
                        {
                            m_HasMoveTarget = false;
                            m_MoveBlockedFrames = 0;
                            moved = false;
                        }
                        else
                        {
                            if (!notClosing)
                                m_MoveBlockedFrames = 0;
                            animState = CharacterAnimatorComponent::MovementState::Forward;
                            pt->Rotation.y = atan2f(nx, nz);
                        }
                    }
                    else
                    {
                        m_HasMoveTarget = false;
                        m_MoveBlockedFrames = 0;
                    }
                }
                else
                {
                    m_HasMoveTarget = false;
                    m_MoveBlockedFrames = 0;
                }
            }

            // Animasyon state guncelle
            if (!m_ExternalPlayerAnimationActive)
            {
                if (auto* animator = player->GetComponent<CharacterAnimatorComponent>())
                    animator->SetMovementState(moved ? animState : CharacterAnimatorComponent::MovementState::Idle);
                if (auto* modular = player->GetComponent<ModularCharacterComponent>())
                {
                    ModularCharacterComponent::MovementState modularState = ModularCharacterComponent::MovementState::Idle;
                    if (moved && animState == CharacterAnimatorComponent::MovementState::Forward)
                        modularState = ModularCharacterComponent::MovementState::Forward;
                    else if (moved && animState == CharacterAnimatorComponent::MovementState::Backward)
                        modularState = ModularCharacterComponent::MovementState::Backward;
                    modular->SetMovementState(modularState);
                }
            }

            m_RightWasDown = rightDown;
        }
    }

    // --- PlayerController physics: gravity + ground detection ---
    if (player && !playerMounted)
    {
        auto* playerCtrl = player->GetComponent<PlayerController>();
        if (playerCtrl)
            playerCtrl->UpdatePhysics(deltaTime, m_CollisionManager);
    }

    // --- Admin fly-mode WASD/Space/Ctrl movement (gated by /gamemode 1) ---
    bool allowBlockedAdminFly = false;
    if (player && !playerMounted)
    {
        auto* playerCtrl = player->GetComponent<PlayerController>();
        allowBlockedAdminFly = m_AdminNavigationOverride &&
            playerCtrl && playerCtrl->FlyMode && playerCtrl->TopDownMode;
    }

    if (player && !playerMounted && (!m_ConsoleBlocking || allowBlockedAdminFly))
    {
        auto* pt         = player->GetComponent<TransformComponent>();
        auto* playerCtrl = player->GetComponent<PlayerController>();
        if (pt && playerCtrl && playerCtrl->FlyMode)
        {
            const bool shiftBoost = Input::IsKeyDown(VK_LSHIFT) || Input::IsKeyDown(VK_RSHIFT);
            float flySpeed = shiftBoost ? 60.0f : 25.0f;
            DirectX::XMFLOAT3 d = { 0, 0, 0 };

            if (playerCtrl->TopDownMode)
            {
                const bool arrowPan =
                    Input::IsKeyDown(VK_UP) || Input::IsKeyDown(VK_DOWN) ||
                    Input::IsKeyDown(VK_LEFT) || Input::IsKeyDown(VK_RIGHT);

                // Admin panelde yon tuslari ana gezinti kontrolu oldugu icin
                // WASD'den daha agresif bir pan hizi kullaniyoruz.
                if (arrowPan)
                    flySpeed = shiftBoost ? 140.0f : 70.0f;

                // Screen-relative XZ pan (no yaw). Arrow keys are the primary
                // admin-panel controls; WASD remains as a convenient fallback.
                if (Input::IsKeyDown('W') || Input::IsKeyDown(VK_UP))    d.z += 1.0f;
                if (Input::IsKeyDown('S') || Input::IsKeyDown(VK_DOWN))  d.z -= 1.0f;
                if (Input::IsKeyDown('D') || Input::IsKeyDown(VK_RIGHT)) d.x += 1.0f;
                if (Input::IsKeyDown('A') || Input::IsKeyDown(VK_LEFT))  d.x -= 1.0f;
                if (Input::IsKeyDown(VK_SPACE) || Input::IsKeyDown(VK_PRIOR))
                    playerCtrl->TopDownHeight += 30.0f * deltaTime;
                if (Input::IsKeyDown(VK_LCONTROL) || Input::IsKeyDown(VK_RCONTROL) || Input::IsKeyDown(VK_NEXT))
                    playerCtrl->TopDownHeight -= 30.0f * deltaTime;
                if (playerCtrl->TopDownHeight < 5.0f)   playerCtrl->TopDownHeight = 5.0f;
                if (playerCtrl->TopDownHeight > 500.0f) playerCtrl->TopDownHeight = 500.0f;
            }
            else
            {
                float yaw = 0.0f;
                if (m_MainCamera)
                {
                    if (auto* camT = m_MainCamera->GetOwner()->GetComponent<TransformComponent>())
                        yaw = camT->Rotation.y;
                }
                float fx = sinf(yaw), fz = cosf(yaw);
                float rx = cosf(yaw), rz = -sinf(yaw);
                if (Input::IsKeyDown('W')) { d.x += fx; d.z += fz; }
                if (Input::IsKeyDown('S')) { d.x -= fx; d.z -= fz; }
                if (Input::IsKeyDown('D')) { d.x += rx; d.z += rz; }
                if (Input::IsKeyDown('A')) { d.x -= rx; d.z -= rz; }
                if (Input::IsKeyDown(VK_SPACE))    d.y += 1.0f;
                if (Input::IsKeyDown(VK_LCONTROL)) d.y -= 1.0f;
            }

            float len = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
            if (len > 0.0001f)
            {
                d.x /= len; d.y /= len; d.z /= len;
                pt->Position.x += d.x * flySpeed * deltaTime;
                pt->Position.y += d.y * flySpeed * deltaTime;
                pt->Position.z += d.z * flySpeed * deltaTime;
                m_HasMoveTarget = false; // cancel any pending click-to-move
            }
        }
    }

    // --- Terrain collision: arazi yuzeyine sabitle + sinir kisitlamasi ---
    if (player)
    {
        auto* pt = player->GetComponent<TransformComponent>();
        Entity* terrainEntity = m_CachedTerrain;
        if (pt && terrainEntity)
        {
            auto* rc = terrainEntity->GetComponent<RenderComponent>();
            auto* terrainT = terrainEntity->GetComponent<TransformComponent>();
            if (rc && rc->GetTerrain())
            {
                auto* terrain = rc->GetTerrain();
                float offX = terrainT ? terrainT->Position.x : 0.0f;
                float offY = terrainT ? terrainT->Position.y : 0.0f;
                float offZ = terrainT ? terrainT->Position.z : 0.0f;

                float halfW = (terrain->GetWidth()  - 1) * terrain->GetWorldScale() * 0.5f;
                float halfH = (terrain->GetHeight() - 1) * terrain->GetWorldScale() * 0.5f;
                const float margin = 1.0f;

                float minX = offX - halfW + margin;
                float maxX = offX + halfW - margin;
                float minZ = offZ - halfH + margin;
                float maxZ = offZ + halfH - margin;

                if (pt->Position.x < minX) pt->Position.x = minX;
                if (pt->Position.x > maxX) pt->Position.x = maxX;
                if (pt->Position.z < minZ) pt->Position.z = minZ;
                if (pt->Position.z > maxZ) pt->Position.z = maxZ;

                if (m_HasMoveTarget)
                {
                    if (m_MoveTarget.x < minX || m_MoveTarget.x > maxX ||
                        m_MoveTarget.z < minZ || m_MoveTarget.z > maxZ)
                    {
                        m_MoveTarget.x = m_MoveTarget.x < minX ? minX : (m_MoveTarget.x > maxX ? maxX : m_MoveTarget.x);
                        m_MoveTarget.z = m_MoveTarget.z < minZ ? minZ : (m_MoveTarget.z > maxZ ? maxZ : m_MoveTarget.z);
                    }
                }

                float terrainY = terrain->GetHeightAtWorld(
                    pt->Position.x - offX, pt->Position.z - offZ) + offY;

                auto* playerCtrl = player->GetComponent<PlayerController>();
                bool flyMode = (playerCtrl && playerCtrl->FlyMode);
                auto* playerRender = player->GetComponent<RenderComponent>();
                const bool playerIsHorseModel = playerRender &&
                    playerRender->GetModel() &&
                    playerRender->GetModel()->IsHorseDebugModel();

                if (playerIsHorseModel || (!flyMode && pt->Position.y < terrainY))
                {
                    pt->Position.y = terrainY;
                    if (playerCtrl && playerCtrl->Velocity.y < 0.0f)
                        playerCtrl->Velocity.y = 0.0f;
                    auto* rb = player->GetComponent<RigidbodyComponent>();
                    if (rb) rb->Velocity.y = 0.0f;
                }
            }
        }
    }

    {
        const float markerDelta = m_LastFrameDeltaTime;
        if (m_HasMoveTarget)
        {
            m_MoveTargetIndicatorPos = m_MoveTarget;
            m_MoveTargetIndicatorAlpha = 1.0f;
            m_MoveTargetIndicatorAge = 0.0f;
        }
        else if (m_MoveTargetIndicatorAlpha > 0.0f)
        {
            constexpr float fadeSeconds = 0.35f;
            m_MoveTargetIndicatorAge += markerDelta;
            const float t = std::clamp(m_MoveTargetIndicatorAge / fadeSeconds, 0.0f, 1.0f);
            m_MoveTargetIndicatorAlpha = (1.0f - t) * (1.0f - t);
        }
    }

    // --- Horse locomotion polish: procedural body bob + animation speed sync ---
    // Applied AFTER physics/collision pinning so it stays purely visual.
    {
        // Aday entity'ler: (a) /horse formundaki Player, (b) admin mount preview.
        Entity* horseEntity = nullptr;
        if (player)
        {
            auto* prc = player->GetComponent<RenderComponent>();
            auto* pmodel = prc ? prc->GetModel() : nullptr;
            if (pmodel && pmodel->IsHorseDebugModel())
                horseEntity = player;
        }

        auto applyHorsePolish = [&](Entity* horse, bool isPlayerHorse)
        {
            if (!horse) return;
            auto* tf = horse->GetComponent<TransformComponent>();
            auto* rc = horse->GetComponent<RenderComponent>();
            if (!tf || !rc) return;

            // Hareket hizini gercek dunya pozisyonu degisiminden olc (in-place
            // animasyonun root motion'i olmadigi icin Velocity guvenilir degil).
            float speedXZ = 0.0f;
            if (m_HorseLastPosValid && deltaTime > 1e-5f)
            {
                float dx = tf->Position.x - m_HorseLastPos.x;
                float dz = tf->Position.z - m_HorseLastPos.z;
                speedXZ = sqrtf(dx * dx + dz * dz) / deltaTime;
            }
            m_HorseLastPos = tf->Position;
            m_HorseLastPosValid = true;

            // Smooth so kareler arasi spike'lar (collision slide vs.) bobu
            // titretmesin.
            const float smoothRate = 8.0f;
            float t = deltaTime * smoothRate;
            if (t > 1.0f) t = 1.0f;
            m_HorseSpeedSmoothed += (speedXZ - m_HorseSpeedSmoothed) * t;

            const float maxRunSpeed = (m_HorseMaxRunSpeed > 0.01f) ? m_HorseMaxRunSpeed : 20.0f;
            float speed01 = m_HorseSpeedSmoothed / maxRunSpeed;
            if (speed01 < 0.0f) speed01 = 0.0f;
            if (speed01 > 1.0f) speed01 = 1.0f;

            // Phase ilerle: Procedural bob frekansi animasyon stride hizina
            // bagli (m_HorseRunFrequency * playback orani). Bu sayede govde
            // sallanmasi ile bacak adimlari ayni ritimde olur.
            const float refSpeed = (m_HorseStrideReferenceSpeed > 0.1f)
                ? m_HorseStrideReferenceSpeed : 6.5f;
            float strideRate = (m_HorseSpeedSmoothed > 0.05f)
                ? (m_HorseSpeedSmoothed / refSpeed) : 1.0f;
            m_HorseRunPhase += deltaTime * m_HorseRunFrequency * strideRate;
            // Phase'i [0, 2*PI) araliginda tut: long-running float drift'i
            // sin/cos hassasiyetini bozmasin.
            const float TWO_PI = 6.28318530718f;
            if (m_HorseRunPhase > TWO_PI * 64.0f)
                m_HorseRunPhase -= TWO_PI * 64.0f;

            // Procedural bob (sadece visual transform). DEFAULT KAPALI —
            // mevcut sallanma sorununu engellemek icin once stride matching
            // dogru olsun, sonra cok minimal seviyede acilabilir.
            if (m_HorseBobEnabled)
            {
                const float DEG2RAD = 0.01745329252f;
                float vBob   = sinf(m_HorseRunPhase) * m_HorseVerticalBobAmplitude * speed01;
                float pitchB = sinf(m_HorseRunPhase * 2.0f) * m_HorsePitchBobDegrees * DEG2RAD * speed01;
                float rollB  = sinf(m_HorseRunPhase) * m_HorseRollBobDegrees * DEG2RAD * speed01;
                float leanB  = m_HorseForwardLeanDegrees * DEG2RAD * speed01;
                rc->SetVisualBob(vBob, pitchB + leanB, rollB);
            }
            else
            {
                rc->ClearVisualBob();
            }

            // ---- Speed -> Animation state machine ----
            // Klip secimi:
            //   speed < idleThreshold        -> "idle"
            //   speed < walkSpeedThreshold   -> "walk"
            //   speed < runSpeedThreshold    -> "trot" (varsa) / "walk" / "run"
            //   speed >= runSpeedThreshold   -> "gallop" (varsa) / "run"
            //
            // Playback rate hesaplama:
            //   StrideMatch ON  : animRate = currentSpeed / strideSpeed
            //                     strideSpeed = strideLength / cycleDuration
            //                     (clamp [Min, Max])
            //   StrideMatch OFF : eski clip-band lerp aralig.
            //
            // In-place locomotion: animasyon root translation IGNORE — root
            // motion extraction su an Model katmaninda yok, dolayisiyla zaten
            // dunya hareketi sadece movement sistemi tarafindan saglaniyor.
            // (m_HorseUseAnimationRootMotion=true icin gelecek implementasyon.)
            std::string desiredClip;
            float playback = 1.0f;
            const float curSpeed = m_HorseSpeedSmoothed;

            if (auto* model = rc->GetModel())
            {
                // 1) Klip seciminin ON-DISK siralamasi:
                if (curSpeed < m_HorseIdleSpeedThreshold)
                {
                    desiredClip = "idle";
                    playback = 1.0f;
                }
                else if (curSpeed < m_HorseWalkSpeedThreshold)
                {
                    desiredClip = "walk";
                }
                else if (curSpeed < m_HorseRunSpeedThreshold)
                {
                    // Trot/canter varsa onu, yoksa walk-run blend yerine run.
                    if (model->HasClip("trot"))      desiredClip = "trot";
                    else if (model->HasClip("canter")) desiredClip = "canter";
                    else if (model->HasClip("run"))  desiredClip = "run";
                    else                              desiredClip = "walk";
                }
                else
                {
                    if (model->HasClip("gallop"))    desiredClip = "gallop";
                    else                              desiredClip = "run";
                }

                // 2) Klip yoksa fallback: gallop->run->walk->idle.
                if (!model->HasClip(desiredClip))
                {
                    if (model->HasClip("run"))       desiredClip = "run";
                    else if (model->HasClip("walk")) desiredClip = "walk";
                    else if (model->HasClip("idle")) desiredClip = "idle";
                }

                // 3) Playback rate hesabi.
                const bool isWalkBand = (desiredClip == "walk");
                const bool isRunBand  = (desiredClip == "run" ||
                                          desiredClip == "trot" ||
                                          desiredClip == "canter" ||
                                          desiredClip == "gallop");

                if (m_HorseUseStrideRate && desiredClip != "idle")
                {
                    // Eski tek-referans stride mod (geriye uyumluluk).
                    const float refSpeed = (m_HorseStrideReferenceSpeed > 0.1f)
                        ? m_HorseStrideReferenceSpeed : 12.0f;
                    playback = curSpeed / refSpeed;
                    if (playback < m_HorseMinRunPlayback) playback = m_HorseMinRunPlayback;
                    if (playback > m_HorseMaxRunPlayback) playback = m_HorseMaxRunPlayback;
                }
                else if (m_HorseStrideMatchEnabled && (isWalkBand || isRunBand))
                {
                    // STRIDE MATCHING (asýl çözüm — buz pateni hissini siler).
                    float strideLen, cycleDur, rateMin, rateMax;
                    if (isWalkBand)
                    {
                        strideLen = m_HorseWalkStrideLength;
                        cycleDur  = m_HorseWalkCycleDuration;
                        rateMin   = m_HorseWalkAnimRateMin;
                        rateMax   = m_HorseWalkAnimRateMax;
                    }
                    else
                    {
                        strideLen = m_HorseRunStrideLength;
                        cycleDur  = m_HorseRunCycleDuration;
                        rateMin   = m_HorseRunAnimRateMin;
                        rateMax   = m_HorseRunAnimRateMax;
                    }
                    const float strideSpeed = (cycleDur > 0.01f && strideLen > 0.01f)
                        ? (strideLen / cycleDur) : 5.0f;
                    playback = curSpeed / strideSpeed;
                    if (playback < rateMin) playback = rateMin;
                    if (playback > rateMax) playback = rateMax;
                }
                else if (isWalkBand)
                {
                    const float thr = (m_HorseWalkSpeedThreshold > 0.01f) ? m_HorseWalkSpeedThreshold : 1.0f;
                    float t2 = curSpeed / thr;
                    if (t2 < 0.0f) t2 = 0.0f; if (t2 > 1.0f) t2 = 1.0f;
                    playback = m_HorseWalkAnimRateMin
                        + (m_HorseWalkAnimRateMax - m_HorseWalkAnimRateMin) * t2;
                }
                else if (isRunBand)
                {
                    const float runRange = m_HorseRunSpeed - m_HorseRunSpeedThreshold;
                    float t2 = (runRange > 0.01f)
                        ? (curSpeed - m_HorseRunSpeedThreshold) / runRange : 1.0f;
                    if (t2 < 0.0f) t2 = 0.0f; if (t2 > 1.0f) t2 = 1.0f;
                    playback = m_HorseRunAnimRateMin
                        + (m_HorseRunAnimRateMax - m_HorseRunAnimRateMin) * t2;
                }

                if (!desiredClip.empty() && model->GetActiveClipName() != desiredClip)
                {
                    // NOT: Model katmaninda crossfade yok — klip degisimi
                    // hard switch. Yumusak gecis icin Model'a per-clip blend
                    // weight eklemek gerekir (TODO).
                    model->SetActiveClip(desiredClip);
                }

                playback *= m_HorseAnimSpeedMultiplier;
                model->SetPlaybackSpeed(playback);

                // Debug ozet snapshot.
                m_HorseDbgSelectedAnim = desiredClip;
                m_HorseDbgPlaybackRate = playback;
                float clipDur = model->GetActiveClipDuration();
                float tps     = model->GetActiveClipTPS();
                if (clipDur > 0.01f && tps > 0.01f)
                    m_HorseDbgAnimTimeNorm = fmodf(model->GetAnimTime(), clipDur) / clipDur;
                else
                    m_HorseDbgAnimTimeNorm = 0.0f;
            }

            m_HorseDbgCurrentSpeed = curSpeed;
            m_HorseDbgRootPos      = tf->Position;
            m_HorseDbgVisualOffset = rc->GetVisualYOffset();

            // Eger oyuncu bu atin uzerindeyse: kameraya cok hafif bobbing ekle.
            // Default KAPALI — m_HorseCameraBobEnabled ile acilir.
            if (isPlayerHorse && m_MainCamera && m_HorseCameraBobEnabled)
            {
                float targetBob = sinf(m_HorseRunPhase) * m_HorseCameraBobAmplitude * speed01;
                m_HorseCamBobOffset += (targetBob - m_HorseCamBobOffset) * t;
            }
            else
            {
                m_HorseCamBobOffset += (0.0f - m_HorseCamBobOffset) * t;
            }

            // Rider (binici) bobu: mount uzerine bagli MountAttachment varsa
            // onun render component'ine kucuk bir bob uygula. Collider/transform
            // degismez; sadece gorsel.
            for (auto* e : m_Entities)
            {
                if (!e) continue;
                auto* mac = e->GetComponent<MountAttachmentComponent>();
                if (!mac || !mac->IsAttached()) continue;
                if (mac->GetTarget() != horse) continue;
                auto* riderRc = e->GetComponent<RenderComponent>();
                if (!riderRc) continue;
                if (m_HorseRiderBobEnabled)
                {
                    float riderY = sinf(m_HorseRunPhase) * m_HorseRiderBobAmplitude * speed01;
                    riderRc->SetVisualBob(riderY, 0.0f, 0.0f);
                }
                else
                {
                    riderRc->ClearVisualBob();
                }
            }

            // Debug: terrain Y'sini snapshot al.
            if (m_CachedTerrain)
            {
                if (auto* trc = m_CachedTerrain->GetComponent<RenderComponent>())
                {
                    if (auto* terrain = trc->GetTerrain())
                    {
                        auto* tt = m_CachedTerrain->GetComponent<TransformComponent>();
                        float ox = tt ? tt->Position.x : 0.0f;
                        float oy = tt ? tt->Position.y : 0.0f;
                        float oz = tt ? tt->Position.z : 0.0f;
                        m_HorseDbgTerrainHeight =
                            terrain->GetHeightAtWorld(tf->Position.x - ox, tf->Position.z - oz) + oy;
                    }
                }
            }
        };

        // Polish'i sadece bir at icin uygula; admin preview varsa onu, yoksa
        // /horse formundaki Player'i hedefle.
        Entity* mountTarget = nullptr;
        const bool playerIsRiding = mountAttachment && mountAttachment->IsAttached();
        if (playerIsRiding)
            mountTarget = mountAttachment->GetTarget();

        if (mountTarget)
            applyHorsePolish(mountTarget, true);
        else if (horseEntity)
            applyHorsePolish(horseEntity, true);
        else
        {
            // Aktif at yoksa state'i sifirla (sonraki mount'ta phase patlamasin).
            m_HorseLastPosValid = false;
            m_HorseSpeedSmoothed = 0.0f;
            m_HorseRunPhase = 0.0f;
            m_HorseCamBobOffset = 0.0f;
        }

        // Debug log (1 sn'de bir, EnableHorseDebugLog ile acilir).
        if (m_HorseDebugLogEnabled && (mountTarget || horseEntity))
        {
            m_HorseDebugLogAccum += deltaTime;
            if (m_HorseDebugLogAccum >= 1.0f)
            {
                m_HorseDebugLogAccum = 0.0f;
                char buf[320];
                std::snprintf(buf, sizeof(buf),
                    "[HorseLoco] speed=%.2f anim=%s rate=%.3f tNorm=%.3f "
                    "rootY=%.3f vOff=%.3f terrainY=%.3f bob=%d strideMatch=%d\n",
                    m_HorseDbgCurrentSpeed,
                    m_HorseDbgSelectedAnim.c_str(),
                    m_HorseDbgPlaybackRate,
                    m_HorseDbgAnimTimeNorm,
                    m_HorseDbgRootPos.y,
                    m_HorseDbgVisualOffset,
                    m_HorseDbgTerrainHeight,
                    m_HorseBobEnabled ? 1 : 0,
                    m_HorseStrideMatchEnabled ? 1 : 0);
                OutputDebugStringA(buf);
            }
        }
    }

    // --- 3. sahis kamera: Player'in arkasinda takip (MMO-style) ---
    if (m_MainCamera && player)
    {
        auto* camT  = m_MainCamera->GetOwner()->GetComponent<TransformComponent>();
        auto* playT = player->GetComponent<TransformComponent>();
        auto* pCtrl = player->GetComponent<PlayerController>();
        if (camT && playT && pCtrl && pCtrl->TopDownMode)
        {
            // Top-down (gamemode 2): kamera oyuncunun direkt ustunde, asagi bakar.
            if (Input::ScrollDelta != 0 && !m_EditorBlocking)
            {
                pCtrl->TopDownHeight -= (Input::ScrollDelta / 120.0f) * 6.0f;
                if (pCtrl->TopDownHeight < 5.0f)   pCtrl->TopDownHeight = 5.0f;
                if (pCtrl->TopDownHeight > 500.0f) pCtrl->TopDownHeight = 500.0f;
                Input::ScrollDelta = 0;
            }

            // Kamera yuksekligini yumusat
            if (m_SmoothedCamY <= -9999.0f || fabsf(m_SmoothedCamY - playT->Position.y) > 5.0f)
            {
                m_SmoothedCamY = playT->Position.y;
            }
            else
            {
                float lerpSpeed = 10.0f * deltaTime;
                if (lerpSpeed > 1.0f) lerpSpeed = 1.0f;
                m_SmoothedCamY += (playT->Position.y - m_SmoothedCamY) * lerpSpeed;
            }

            DirectX::XMFLOAT3 lookAt = { playT->Position.x, m_SmoothedCamY, playT->Position.z };
            // Position the camera slightly south of the player so the LookAtLH
            // forward vector is not parallel to world-up (which would yield a
            // singular view matrix). 0.1 unit offset over 80m altitude is
            // visually indistinguishable from a perfect top-down.
            camT->Position = { playT->Position.x, m_SmoothedCamY + pCtrl->TopDownHeight, playT->Position.z - 0.1f };
            m_MainCamera->OrbitCenter    = lookAt;
            m_MainCamera->UseOrbitLookAt = true;
        }
        else if (camT && playT)
        {
            // Zoom: scroll wheel ile mesafe ayari (edit mode disinda max'a clamp)
            if (Input::ScrollDelta != 0 && !m_EditorBlocking && !m_CameraAdjustMode)
            {
                m_OrbitDist -= (Input::ScrollDelta / 120.0f) * 1.6f;
                const float minDist = 3.0f;
                const float maxDist = m_CamMaxOrbitDist;
                m_OrbitDist = m_OrbitDist < minDist ? minDist : (m_OrbitDist > maxDist ? maxDist : m_OrbitDist);
                Input::ScrollDelta = 0;
            }

            // Edge-scroll yaw rotation
            if (m_ViewportW > 0 && !m_EditorBlocking && !m_UIBlocking)
            {
                const int   edgeThreshold = 80;
                const float maxYawSpeed   = 2.0f;

                if (Input::MouseScreenX < edgeThreshold)
                {
                    float t = 1.0f - (float)Input::MouseScreenX / edgeThreshold;
                    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
                    camT->Rotation.y -= maxYawSpeed * t * deltaTime;
                }
                else if (Input::MouseScreenX > m_ViewportW - edgeThreshold)
                {
                    float t = 1.0f - (float)(m_ViewportW - Input::MouseScreenX) / edgeThreshold;
                    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
                    camT->Rotation.y += maxYawSpeed * t * deltaTime;
                }
            }

            float yaw   = camT->Rotation.y;
            float pitch = camT->Rotation.x;

            // F9 tuþu (Camera Edit Mode Toggle)
            if (m_AllowCameraEdit)
            {
                bool cameraEditDown = Input::IsHotkeyEnabled(VK_F9) && Input::IsKeyDown(VK_F9);
                if (cameraEditDown && !m_CamKeyWasDown)
                {
                    m_CameraAdjustMode = !m_CameraAdjustMode;
                    if (!m_CameraAdjustMode)
                    {
                        // K kapaninca: o anki orbit mesafesini yeni MAX zoom yap.
                        // (Min sinir 3'un altina inmesin; aksi halde scroll uzaklastiramazdi.)
                        m_CamMaxOrbitDist = (m_OrbitDist > 3.0f) ? m_OrbitDist : 3.0f;
                        SaveCameraConfig();
                    }
                    OutputDebugStringA(m_CameraAdjustMode
                        ? "[Camera] Edit Mode ON (Up/Down=Pitch, Left/Right=Shoulder Offset, O/L=Height, I/J=Ratio, Scroll=Zoom unlimited)\n"
                        : "[Camera] Edit Mode OFF. Saved. Current orbit -> new MAX zoom.\n");
                }
                m_CamKeyWasDown = cameraEditDown;
            }

            // Edit mode'dayken scroll'u serbest birak (max'i sinirsiz uzaklastirabilsin)
            if (m_CameraAdjustMode && Input::ScrollDelta != 0)
            {
                m_OrbitDist -= (Input::ScrollDelta / 120.0f) * 1.6f;
                if (m_OrbitDist < 3.0f) m_OrbitDist = 3.0f;
                Input::ScrollDelta = 0;
            }

            if (m_CameraAdjustMode)
            {
                float speed = deltaTime * 2.0f;
                if (Input::IsKeyDown(VK_UP))   pitch += speed;
                if (Input::IsKeyDown(VK_DOWN)) pitch -= speed;
                pitch = pitch < -1.5f ? -1.5f : (pitch > 1.5f ? 1.5f : pitch);
                camT->Rotation.x = pitch;

                // Sol/Sag oklar: kamerayi yana kaydir (yaw'a dik mesafe offseti)
                if (Input::IsKeyDown(VK_LEFT))  m_CamLateralOffset -= speed;
                if (Input::IsKeyDown(VK_RIGHT)) m_CamLateralOffset += speed;

                if (Input::IsHotkeyEnabled('O') && Input::IsKeyDown('O')) m_CamLookAtHeight += speed;
                if (Input::IsHotkeyEnabled('L') && Input::IsKeyDown('L')) m_CamLookAtHeight -= speed;
                if (Input::IsHotkeyEnabled('I') && Input::IsKeyDown('I')) m_CamHeightRatio += speed * 0.5f;
                if (Input::IsHotkeyEnabled('J') && Input::IsKeyDown('J')) m_CamHeightRatio -= speed * 0.5f;
            }

            // Look-at: karakterin ust govdesine/basina bak
            float lookAtHeight = m_CamLookAtHeight;
            // Kamera yüksekligi orbit mesafesiyle orantili
            float heightRatio  = m_CamHeightRatio;
            // Effective orbit distance (K-edit profile by default).
            float effOrbitDist = m_OrbitDist;

            // ---- Mount kamera profili ----
            // Player atta ise (binmis veya /horse formunda) kamerayi otomatik
            // olarak geri/yukari kaydir; K-edit profili korunur, atttan inince
            // eski mesafe geri gelir.
            {
                bool playerOnHorse = false;
                if (auto* pmac = player->GetComponent<MountAttachmentComponent>())
                    playerOnHorse = pmac->IsAttached();
                if (!playerOnHorse)
                {
                    auto* prc = player->GetComponent<RenderComponent>();
                    auto* pm = prc ? prc->GetModel() : nullptr;
                    if (pm && pm->IsHorseDebugModel())
                        playerOnHorse = true;
                }

                if (playerOnHorse)
                {
                    // Eski profili sakla (ilk biniþte).
                    if (!m_PreMountSaved)
                    {
                        m_PreMountOrbitDist        = m_OrbitDist;
                        m_PreMountLookAtHeight     = m_CamLookAtHeight;
                        m_PreMountHeightRatio      = m_CamHeightRatio;
                        m_PreMountCamMaxOrbitDist  = m_CamMaxOrbitDist;
                        m_PreMountSaved            = true;
                        // Ata ilk binildiginde mount default mesafesine snap.
                        m_OrbitDist     = m_MountCamOrbitDist;
                        m_CamMaxOrbitDist = (m_MountCamOrbitDist > m_CamMaxOrbitDist)
                            ? m_MountCamOrbitDist : m_CamMaxOrbitDist;
                    }
                    lookAtHeight = m_MountCamLookAtHeight;
                    heightRatio  = m_MountCamHeightRatio;
                    // K-edit aktif degilse minimum'u biraz yukseklet (at govdesine girmesin).
                    if (m_OrbitDist < 5.0f) m_OrbitDist = 5.0f;
                    effOrbitDist = m_OrbitDist;
                    m_MountCameraActive = true;
                }
                else if (m_PreMountSaved)
                {
                    // Atttan inildi -> eski profili geri yukle.
                    m_OrbitDist        = m_PreMountOrbitDist;
                    m_CamMaxOrbitDist  = m_PreMountCamMaxOrbitDist;
                    m_PreMountSaved    = false;
                    m_MountCameraActive = false;
                }
                else
                {
                    m_MountCameraActive = false;
                }
            }
            // Kamera yuksekligini yumusat (sarsilmayi onler)
            if (m_SmoothedCamY <= -9999.0f || fabsf(m_SmoothedCamY - playT->Position.y) > 5.0f)
            {
                m_SmoothedCamY = playT->Position.y;
            }
            else
            {
                float lerpSpeed = 10.0f * deltaTime;
                if (lerpSpeed > 1.0f) lerpSpeed = 1.0f;
                m_SmoothedCamY += (playT->Position.y - m_SmoothedCamY) * lerpSpeed;
            }

            XMFLOAT3 lookAt = {
                playT->Position.x,
                m_SmoothedCamY + lookAtHeight,
                playT->Position.z
            };

            // Lateral offset: sadece kamera pozisyonunu yaw'a dik (right)
            // vektoru yonunde kaydir. Orbit hedefi karakterde kaldigi icin
            // zoom her zaman oyuncuya dogru gider.
            const float rightX =  cosf(yaw);
            const float rightZ = -sinf(yaw);

            // Kamera pozisyonu: yükseklik ve uzaklik orbit mesafeye bagli
            XMFLOAT3 desiredPos;
            desiredPos.x = lookAt.x - sinf(yaw) * cosf(pitch) * effOrbitDist
                + rightX * m_CamLateralOffset;
            desiredPos.z = lookAt.z - cosf(yaw) * cosf(pitch) * effOrbitDist
                + rightZ * m_CamLateralOffset;
            desiredPos.y = lookAt.y + (heightRatio - sinf(pitch)) * effOrbitDist;

            // Horse mount: camera'ya cok hafif vertical bob ekle (visual only).
            desiredPos.y += m_HorseCamBobOffset;

            // Terrain collision: kamera asla arazinin altina inmesin
            Entity* terrainEntity = m_CachedTerrain;
            if (terrainEntity)
            {
                auto* rc = terrainEntity->GetComponent<RenderComponent>();
                auto* terrainT = terrainEntity->GetComponent<TransformComponent>();
                if (rc && rc->GetTerrain())
                {
                    auto* terrain = rc->GetTerrain();
                    float offX = terrainT ? terrainT->Position.x : 0.0f;
                    float offY = terrainT ? terrainT->Position.y : 0.0f;
                    float offZ = terrainT ? terrainT->Position.z : 0.0f;

                    float terrainH = terrain->GetHeightAtWorld(
                        desiredPos.x - offX, desiredPos.z - offZ) + offY;

                    const float terrainBuffer = 0.5f;
                    if (desiredPos.y < terrainH + terrainBuffer)
                        desiredPos.y = terrainH + terrainBuffer;
                }
            }

            camT->Position = desiredPos;

            m_MainCamera->OrbitCenter    = lookAt;
            m_MainCamera->UseOrbitLookAt = true;
        }
    }

    // --- Tick-based physics: throttle ResolveAll to 20 TPS ---
    m_PhysicsAccumulator += deltaTime;
    if (m_PhysicsAccumulator >= PHYSICS_TICK_INTERVAL)
    {
        ResolveCollisions();
        m_PhysicsAccumulator -= PHYSICS_TICK_INTERVAL;
        // Clamp to avoid spiral-of-death if frames are very slow
        if (m_PhysicsAccumulator > PHYSICS_TICK_INTERVAL)
            m_PhysicsAccumulator = 0.0f;
    }
}

void Scene::ResolveCollisions()
{
    m_CollisionManager.ResolveAll();
}

void Scene::Draw(DX11Renderer& renderer,
    const XMMATRIX& view,
    const XMMATRIX& proj)
{
    // Animasyonlari draw pass sayisindan bagimsiz tut.
    // Reflection/refraction/shadow geldikten sonra ayni modeli bir frame'de
    // birden fazla ciziyoruz; update'i burada tek kez yapip tum pass'ler
    // boyunca ayni pozu kullaniyoruz.
    if (m_RenderCacheDirty)
        RebuildRenderCache();

    XMFLOAT3 animationCameraPos = { 0.0f, 0.0f, 0.0f };
    bool hasAnimationCameraPos = false;
    if (m_MainCamera)
    {
        if (auto* camOwner = m_MainCamera->GetOwner())
        {
            if (auto* camT = camOwner->GetComponent<TransformComponent>())
            {
                animationCameraPos = camT->Position;
                hasAnimationCameraPos = true;
            }
        }
    }
    if (!hasAnimationCameraPos && m_CachedPlayer)
    {
        if (auto* playerT = m_CachedPlayer->GetComponent<TransformComponent>())
        {
            animationCameraPos = playerT->Position;
            hasAnimationCameraPos = true;
        }
    }

    const float frameAnimationDelta = m_LastFrameDeltaTime;
    for (int entryIndex : m_RenderDynamicEntries)
    {
        if (entryIndex < 0 || entryIndex >= static_cast<int>(m_RenderCacheEntries.size()))
            continue;

        auto& cacheEntry = m_RenderCacheEntries[entryIndex];
        auto* entity = cacheEntry.EntityPtr;
        auto* renderable = cacheEntry.Renderable;
        if (!entity || !renderable || !cacheEntry.Transform) continue;

        bool advanceAnimation = true;
        if (m_VisibilityMgr && !renderable->GetTerrain())
            advanceAnimation = m_VisibilityMgr->ShouldDraw(entity);

        if (!advanceAnimation)
        {
            cacheEntry.AnimationAccumulatedDelta = 0.0f;
            cacheEntry.AnimationLODPrimed = false;
            continue;
        }

        float animationDelta = frameAnimationDelta;
        if (m_AnimationLODSettings.Enabled &&
            hasAnimationCameraPos &&
            IsActorAnimationLODTarget(*entity, *renderable, cacheEntry.Modular))
        {
            const float distanceXZ = (std::max)(
                0.0f,
                GetVisibilityDistanceXZ(*renderable, *cacheEntry.Transform, animationCameraPos));
            float updateInterval = 0.0f;
            if (distanceXZ > m_AnimationLODSettings.FarDistance)
                updateInterval = -1.0f;
            else if (distanceXZ > m_AnimationLODSettings.MidDistance)
                updateInterval = m_AnimationLODSettings.FarUpdateInterval;
            else if (distanceXZ > m_AnimationLODSettings.NearDistance)
                updateInterval = m_AnimationLODSettings.MidUpdateInterval;

            if (updateInterval < 0.0f)
            {
                cacheEntry.AnimationAccumulatedDelta = 0.0f;
                cacheEntry.AnimationLODPrimed = false;
                continue;
            }

            if (updateInterval > 0.0f)
            {
                cacheEntry.AnimationAccumulatedDelta = (std::min)(
                    cacheEntry.AnimationAccumulatedDelta + frameAnimationDelta,
                    m_AnimationLODSettings.MaxAccumulatedDelta);

                if (cacheEntry.AnimationLODPrimed &&
                    cacheEntry.AnimationAccumulatedDelta < updateInterval)
                {
                    continue;
                }

                animationDelta = cacheEntry.AnimationAccumulatedDelta;
                cacheEntry.AnimationAccumulatedDelta = 0.0f;
                cacheEntry.AnimationLODPrimed = true;
            }
            else
            {
                cacheEntry.AnimationAccumulatedDelta = 0.0f;
                cacheEntry.AnimationLODPrimed = true;
            }
        }
        else
        {
            cacheEntry.AnimationAccumulatedDelta = 0.0f;
            cacheEntry.AnimationLODPrimed = true;
        }

        if (animationDelta <= 0.0f)
            continue;

        renderable->AdvanceAnimation(animationDelta, renderer.GetContext());

        if (auto* modular = cacheEntry.Modular)
            modular->UpdateAnimation(animationDelta, renderer.GetContext());
    }

    bool hidePlayerInTopDown = false;
    if (m_CachedPlayer)
    {
        if (auto* playerCtrl = m_CachedPlayer->GetComponent<PlayerController>())
            hidePlayerInTopDown = playerCtrl->TopDownMode;
    }

    // Per-frame: ýþýklarý topla ve CBLighting oluþtur
    CBLighting lighting{};

    // Directional light (harita verisinden)
    lighting.DirLightDir   = m_DirLightDir;
    lighting.DirLightColor = m_DirLightColor;
    lighting.AmbientColor  = m_AmbientColor;

    // Camera pozisyonu
    if (m_MainCamera)
    {
        auto* camOwner = m_MainCamera->GetOwner();
        if (camOwner)
        {
            auto* camT = camOwner->GetComponent<TransformComponent>();
            if (camT)
                lighting.CameraPos = XMFLOAT4(camT->Position.x, camT->Position.y, camT->Position.z, 1.0f);
        }
    }

    int pointIdx = 0;
    int spotIdx  = 0;

    for (const auto& lightEntry : m_LightCacheEntries)
    {
        auto* light = lightEntry.Light;
        auto* transform = lightEntry.Transform;
        if (!light || !transform) continue;

        if (light->Type == LightType::Point && pointIdx < MAX_POINT_LIGHTS)
        {
            auto& pl = lighting.PointLights[pointIdx++];
            pl.Position  = transform->Position;
            pl.Range     = light->Range;
            pl.Color     = light->Color;
            pl.Intensity = light->Intensity;
        }
        else if (light->Type == LightType::Spot && spotIdx < MAX_SPOT_LIGHTS)
        {
            auto& sl = lighting.SpotLights[spotIdx++];
            sl.Position  = transform->Position;
            sl.Range     = light->Range;
            sl.Direction = light->Direction;
            sl.InnerCos  = cosf(light->InnerAngleDeg * 3.14159265f / 180.0f);
            sl.OuterCos  = cosf(light->OuterAngleDeg * 3.14159265f / 180.0f);
            sl.Color     = light->Color;
        }
    }

    lighting.LightCounts = XMFLOAT4(static_cast<float>(pointIdx), static_cast<float>(spotIdx), 0, 0);

    // --- Shadow mapping: compute orthographic light VP ---
    XMVECTOR lightDir = XMVector3Normalize(XMLoadFloat4(&m_DirLightDir));
    XMFLOAT3 camPos3 = { lighting.CameraPos.x, lighting.CameraPos.y, lighting.CameraPos.z };
    XMFLOAT3 desiredShadowAnchor = camPos3;
    if (m_CachedPlayer)
    {
        if (auto* playerTf = m_CachedPlayer->GetComponent<TransformComponent>())
            desiredShadowAnchor = playerTf->Position;
    }

    // Keep the shadow projection stable around the player by caching a shadow
    // anchor and only recentering when the player has moved far enough. This
    // avoids per-step shadow swimming while still keeping nearby casters
    // inside the shadow frustum.
    // Shadow extent is capped by shadow quality so distant static casters do
    // not flood the depth pass. Main-pass visibility remains category driven;
    // far objects may stay visible without casting long-range shadows.
    const float shadowExtentCap = GetShadowExtentCap(m_ShadowMapSizeSetting);
    float shadowExtent = (std::min)(m_ViewDistance, shadowExtentCap); // half-size of shadow frustum (world units)
    if (shadowExtent < 150.0f) shadowExtent = 150.0f; // alt sinir
    const float shadowRecenterThreshold = (std::max)(25.0f, shadowExtent * 0.35f);
    if (!m_ShadowAnchorInitialized)
    {
        m_ShadowAnchorPos = desiredShadowAnchor;
        m_ShadowAnchorInitialized = true;
    }
    else
    {
        const float dx = desiredShadowAnchor.x - m_ShadowAnchorPos.x;
        const float dz = desiredShadowAnchor.z - m_ShadowAnchorPos.z;
        if (dx * dx + dz * dz > shadowRecenterThreshold * shadowRecenterThreshold)
            m_ShadowAnchorPos = desiredShadowAnchor;
    }
    const XMFLOAT3 shadowAnchorPos = m_ShadowAnchorPos;
    const XMVECTOR shadowAnchorV = XMLoadFloat3(&shadowAnchorPos);

    // Light eye'i frustum diagonal'i kadar geriye al ki tepedeki agaclar clip olmasin.
    float lightBackoff = shadowExtent * 1.7f;
    if (lightBackoff < 250.0f) lightBackoff = 250.0f;
    XMVECTOR lightEye = shadowAnchorV - lightDir * lightBackoff;
    XMVECTOR lightTarget = shadowAnchorV;
    XMVECTOR lightUp = XMVectorSet(0, 1, 0, 0);
    // Avoid degenerate up when light is nearly vertical
    if (fabsf(XMVectorGetY(lightDir)) > 0.99f)
        lightUp = XMVectorSet(0, 0, 1, 0);

    XMMATRIX lightView = XMMatrixLookAtLH(lightEye, lightTarget, lightUp);
    // Stabilize the directional shadow map by snapping the shadow anchor to
    // the shadow-map texel grid in light space. Without this, tiny character
    // movements cause the orthographic projection to slide continuously and the
    // shadow appears to shimmer/change even though the sun direction is fixed.
    const float shadowMapSize = (m_ShadowMapSizeSetting > 0)
        ? static_cast<float>(m_ShadowMapSizeSetting)
        : 1024.0f;
    const float worldUnitsPerTexel = (shadowExtent * 2.0f) / shadowMapSize;
    if (worldUnitsPerTexel > 1e-5f)
    {
        const XMVECTOR anchorLightSpace = XMVector3TransformCoord(shadowAnchorV, lightView);
        const float snappedX = roundf(XMVectorGetX(anchorLightSpace) / worldUnitsPerTexel) * worldUnitsPerTexel;
        const float snappedY = roundf(XMVectorGetY(anchorLightSpace) / worldUnitsPerTexel) * worldUnitsPerTexel;
        const float offsetX = snappedX - XMVectorGetX(anchorLightSpace);
        const float offsetY = snappedY - XMVectorGetY(anchorLightSpace);

        if (fabsf(offsetX) > 1e-6f || fabsf(offsetY) > 1e-6f)
        {
            const XMMATRIX invLightView = XMMatrixInverse(nullptr, lightView);
            const XMVECTOR worldSnapOffset = XMVector3TransformNormal(
                XMVectorSet(offsetX, offsetY, 0.0f, 0.0f),
                invLightView);
            lightEye += worldSnapOffset;
            lightTarget += worldSnapOffset;
            lightView = XMMatrixLookAtLH(lightEye, lightTarget, lightUp);
        }
    }
    // Far plane shadowExtent ile orantili: lightBackoff + shadowExtent kadar derinlik
    float shadowFar = lightBackoff + shadowExtent + 100.0f;
    XMMATRIX lightProj = XMMatrixOrthographicLH(shadowExtent * 2.0f, shadowExtent * 2.0f, 0.5f, shadowFar);
    XMMATRIX lightVP = lightView * lightProj;

    XMStoreFloat4x4(&lighting.LightViewProj, XMMatrixTranspose(lightVP));
    // Bias scales with shadow texel size; 0.0015 keeps acne off at the wider
    // frustum without producing visible peter-panning on character feet.
    lighting.ShadowParams = { 0.0015f, static_cast<float>(m_ShadowMapSizeSetting), 1.0f, 2.0f };

    // Fog data: maps keep fog disabled by leaving FogEnd <= FogStart.
    const float fogEnabled = (m_FogEnd > m_FogStart) ? 1.0f : 0.0f;
    lighting.FogParams = { m_FogStart, m_FogEnd, fogEnabled, fogEnabled };
    lighting.FogColor  = { m_FogColor.x, m_FogColor.y, m_FogColor.z, 0.0f };

    renderer.SetLighting(lighting);

    // ========== SHADOW PASS ==========
    FrustumPlanes shadowFrustum;
    ExtractFrustum(lightVP, shadowFrustum);
    renderer.BeginShadowPass();

    struct ShadowModelBatch
    {
        Model* ModelPtr = nullptr;
        std::vector<XMFLOAT4X4> Worlds;
    };
    std::vector<ShadowModelBatch> shadowModelBatches;
    std::unordered_map<Model*, size_t> shadowBatchLookup;
    auto canInstanceStaticModel = [](const RenderCacheEntry& entry, RenderComponent* renderable, Model* model) -> bool
    {
        if (!renderable || entry.Dynamic || entry.AlwaysVisible || renderable->HasPerInstanceDrawState())
            return false;

        if (!model || model->HasSkinning())
            return false;

        switch (renderable->GetCategory())
        {
        case RenderCategory::Building:
        case RenderCategory::Tree:
        case RenderCategory::Bush:
        case RenderCategory::Rock:
        case RenderCategory::SmallProp:
        case RenderCategory::Grass:
        case RenderCategory::Generic:
            return true;
        default:
            return false;
        }
    };
    auto addShadowBatch = [&](Model* model, const XMMATRIX& world)
    {
        if (!model) return;

        XMFLOAT4X4 stored{};
        XMStoreFloat4x4(&stored, world);

        auto found = shadowBatchLookup.find(model);
        if (found != shadowBatchLookup.end())
        {
            shadowModelBatches[found->second].Worlds.push_back(stored);
            return;
        }

        ShadowModelBatch batch{};
        batch.ModelPtr = model;
        batch.Worlds.push_back(stored);
        shadowBatchLookup.emplace(model, shadowModelBatches.size());
        shadowModelBatches.push_back(std::move(batch));
    };

    const auto& shadowRenderEntries = QueryRenderEntries(shadowAnchorPos, shadowExtent, true);
    for (int entryIndex : shadowRenderEntries)
    {
        const auto& cacheEntry = m_RenderCacheEntries[entryIndex];
        auto* entity = cacheEntry.EntityPtr;
        auto* renderable = cacheEntry.Renderable;
        auto* transform = cacheEntry.Transform;
        if (!entity || !renderable || !transform) continue;
        if (entity == m_CachedPlayer) continue; // player casts no shadow
        if (!ShouldDrawForGrassDensity(*entity, *renderable, m_GrassDensityMul)) continue;
        if (entity->Tag == "Monster" || entity->Tag == "Citizen" || entity->Tag == "Animal" || entity->Tag == "Npc") continue; // animated actors skip shadow pass for editor FPS
        if (m_VisibilityMgr && !renderable->GetTerrain())
        {
            const auto& vs = m_VisibilityMgr->Get(entity);
            if (!vs.ShouldDraw)
                continue;
        }
        if (!PassesViewCulling(*renderable, *transform, shadowFrustum, shadowAnchorPos,
                               shadowExtent, m_VisibilityMgr, false))
        {
            continue;
        }

        const float shadowDistance = GetVisibilityDistanceXZ(*renderable, *transform, shadowAnchorPos);
        if (!ShouldRenderShadowCaster(*renderable, *transform, shadowDistance, shadowExtent))
            continue;

        Model* shadowModel = renderable->GetModelForDistance(GetLODBiasedDistance(shadowDistance, m_LODBias));
        if (canInstanceStaticModel(cacheEntry, renderable, shadowModel))
        {
            addShadowBatch(shadowModel, renderable->GetShadowWorldMatrix(*transform));
            continue;
        }

        renderable->DrawShadow(renderer, lightVP);

        if (auto* modular = cacheEntry.Modular)
            modular->DrawShadowAll(renderer, transform->GetWorldMatrix(), lightVP);

        if (auto* weaponAttachment = cacheEntry.WeaponAttachment)
            weaponAttachment->DrawShadow(renderer, lightVP);
    }

    for (const auto& batch : shadowModelBatches)
    {
        if (!batch.ModelPtr || batch.Worlds.empty()) continue;
        if (batch.Worlds.size() == 1)
            renderer.DrawModelShadow(*batch.ModelPtr, XMLoadFloat4x4(&batch.Worlds[0]), lightVP);
        else
            renderer.DrawModelShadowInstanced(*batch.ModelPtr, batch.Worlds.data(),
                static_cast<unsigned int>(batch.Worlds.size()), lightVP);
    }

    renderer.EndShadowPass();

    // ========== GOKYUZU ==========
    {
        CBSky sky{};
        XMMATRIX vp = view * proj;
        XMMATRIX invVP = XMMatrixInverse(nullptr, vp);
        XMStoreFloat4x4(&sky.InvViewProj, XMMatrixTranspose(invVP));

        // Gunes yonu: lighting yonunun tersi (isik -dir, gunes +dir)
        XMVECTOR sunVec = XMVector3Normalize(XMVectorNegate(XMLoadFloat4(&m_DirLightDir)));
        XMFLOAT3 sunDir3;
        XMStoreFloat3(&sunDir3, sunVec);
        sky.SunDir      = { sunDir3.x, sunDir3.y, sunDir3.z, m_SunSize };
        sky.ZenithColor  = m_SkyZenithColor;
        sky.HorizonColor = m_SkyHorizonColor;
        sky.SunColor     = m_SunColor;
        sky.CloudParams  = { m_CloudDensity, m_CloudSpeed, m_TotalTime, m_CloudScale };
        sky.CloudColor   = { m_CloudColor.x, m_CloudColor.y, m_CloudColor.z, 1.0f };

        renderer.DrawSky(sky);
    }

    // ========== RASTERTEK TUT. 31 — REFLECTION & REFRACTION PASSES ==========
    // Sahnede su tasiyan bir terrain varsa, ana pass'tan once iki ek pass:
    //   1) Refraction RTT: kamera normal, clip plane su seviyesinin USTUNU keser
    //   2) Reflection RTT: kamera y=waterY duzlemine yansitilmis, clip plane
    //      su seviyesinin ALTINI keser
    // Su yokken hicbir is yapilmaz; davranis onceki frame ile birebir ayni.
    {
        // Sahnede ilk water-bearing terrain'i bul.
        float waterY = -1e9f;
        for (auto* entity : m_Entities)
        {
            if (!entity) continue;
            auto* rc = entity->GetComponent<RenderComponent>();
            if (!rc) continue;
            const auto* terr = rc->GetTerrain();
            if (!terr) continue;
            float wy = terr->GetWaterLevel();
            if (wy > -1e6f) { waterY = wy; break; }
        }

        if (waterY > -1e6f)
        {
            // Reflection view: kamera y=waterY duzlemine gore aynalanmis.
            // Camera::GetReflectionViewMatrix Knight Online tarzi yansima icin
            // pos + target Y'yi cevirir, up=(0,-1,0) verir.
            DirectX::XMFLOAT3 camP3 = { lighting.CameraPos.x, lighting.CameraPos.y, lighting.CameraPos.z };
            DirectX::XMFLOAT3 camT3 = camP3;
            // Hedefi view matrisinden cikar: invView'in -Z ekseni forward.
            {
                XMMATRIX invView = XMMatrixInverse(nullptr, view);
                XMVECTOR fwd = XMVector3Normalize(invView.r[2]);
                camT3.x = camP3.x + XMVectorGetX(fwd);
                camT3.y = camP3.y + XMVectorGetY(fwd);
                camT3.z = camP3.z + XMVectorGetZ(fwd);
            }
            XMFLOAT3 reflPos = { camP3.x, 2.0f * waterY - camP3.y, camP3.z };
            XMFLOAT3 reflTar = { camT3.x, 2.0f * waterY - camT3.y, camT3.z };
            XMVECTOR rp = XMLoadFloat3(&reflPos);
            XMVECTOR rt = XMLoadFloat3(&reflTar);
            XMVECTOR ru = XMVectorSet(0, -1, 0, 0);
            XMMATRIX reflectionView = XMMatrixLookAtLH(rp, rt, ru);

            // Su shader'ina reflection view'u ilet (DrawWater ana pass'ta okur).
            renderer.SetReflectionViewMatrix(reflectionView);

            // RTT pass'larinda RenderComponent::Draw'in DrawWater cagirmasini engelle.
            renderer.SetSkipWaterDraw(true);

            // Lambda: bir entity setini verilen view ile cizer.
            // Frustum culling: ana pass ile birebir ayni mantik (terrain'i
            // skip et, model bounds'tan radius hesapla, plane test + view
            // distance test). Her pass icin frustum yeniden ekstre edilir
            // cunku reflection pass mirrored view kullaniyor.
            auto drawAllEntities = [&](const XMMATRIX& v)
            {
                FrustumPlanes passFrustum;
                ExtractFrustum(v * proj, passFrustum);

                const auto& renderEntries = QueryRenderEntries(camPos3, m_ViewDistance, true);
                for (int entryIndex : renderEntries)
                {
                    const auto& cacheEntry = m_RenderCacheEntries[entryIndex];
                    auto* entity = cacheEntry.EntityPtr;
                    auto* renderable = cacheEntry.Renderable;
                    auto* transform = cacheEntry.Transform;
                    if (!entity || !renderable || !transform) continue;
                    if (hidePlayerInTopDown && entity == m_CachedPlayer) continue;
                    if (!ShouldDrawForGrassDensity(*entity, *renderable, m_GrassDensityMul)) continue;

                    if (!PassesViewCulling(*renderable, *transform, passFrustum, camPos3,
                                           m_ViewDistance, m_VisibilityMgr, true))
                    {
                        continue;
                    }

                    bool isPlayer = (entity == m_CachedPlayer);
                    if (isPlayer) renderer.SetNoShadowReceive(true);
                    renderable->Draw(renderer, v, proj);
                    if (auto* modular = cacheEntry.Modular)
                        modular->DrawAll(renderer, transform->GetWorldMatrix(), v, proj);
                    if (isPlayer) renderer.SetNoShadowReceive(false);
                }
            };

            // ---- 1) REFRACTION PASS ----
            // Plane: dot(wp, (0,-1,0,waterY+0.1)) >= 0  =>  wp.y <= waterY+0.1
            renderer.BeginRefractionPass();
            renderer.SetClipPlane({ 0.0f, -1.0f, 0.0f, waterY + 0.1f }, true);
            renderer.PrepareScene();
            drawAllEntities(view);
            renderer.EndRefractionPass();

            // ---- 2) REFLECTION PASS ----
            // Plane: dot(wp, (0,1,0,-waterY)) >= 0  =>  wp.y >= waterY
            renderer.BeginReflectionPass();
            renderer.SetClipPlane({ 0.0f, 1.0f, 0.0f, -waterY }, true);
            renderer.PrepareScene();
            drawAllEntities(reflectionView);
            renderer.EndReflectionPass();

            // Ana pass icin clip plane'i kapat ve skip-water flag'ini bosalt.
            renderer.SetClipPlane({ 0,0,0,0 }, false);
            renderer.SetSkipWaterDraw(false);
        }
    }

    // Set shared pipeline state once before the entity draw loop
    renderer.PrepareScene();

    // Extract frustum planes for culling
    FrustumPlanes frustum;
    ExtractFrustum(view * proj, frustum);

    // Entity'leri ciz (with frustum culling)
    struct ModelInstanceBatch
    {
        Model* ModelPtr = nullptr;
        Material* MaterialPtr = nullptr;
        bool NoCull = false;
        std::vector<XMFLOAT4X4> Worlds;
    };
    std::vector<ModelInstanceBatch> modelBatches;
    struct ModelBatchKey
    {
        Model* ModelPtr = nullptr;
        Material* MaterialPtr = nullptr;
        bool NoCull = false;

        bool operator==(const ModelBatchKey& other) const
        {
            return ModelPtr == other.ModelPtr &&
                   MaterialPtr == other.MaterialPtr &&
                   NoCull == other.NoCull;
        }
    };
    struct ModelBatchKeyHash
    {
        size_t operator()(const ModelBatchKey& key) const
        {
            size_t seed = std::hash<Model*>{}(key.ModelPtr);
            seed ^= std::hash<Material*>{}(key.MaterialPtr) + 0x9e3779b9u + (seed << 6) + (seed >> 2);
            seed ^= std::hash<bool>{}(key.NoCull) + 0x9e3779b9u + (seed << 6) + (seed >> 2);
            return seed;
        }
    };
    std::unordered_map<ModelBatchKey, size_t, ModelBatchKeyHash> modelBatchLookup;
    auto addModelBatch = [&](Model* model, Material* material, bool noCull, const XMMATRIX& world)
    {
        if (!model) return;

        XMFLOAT4X4 stored{};
        XMStoreFloat4x4(&stored, world);

        const ModelBatchKey key{ model, material, noCull };
        auto found = modelBatchLookup.find(key);
        if (found != modelBatchLookup.end())
        {
            modelBatches[found->second].Worlds.push_back(stored);
            return;
        }

        ModelInstanceBatch batch{};
        batch.ModelPtr = model;
        batch.MaterialPtr = material;
        batch.NoCull = noCull;
        batch.Worlds.push_back(stored);
        modelBatchLookup.emplace(key, modelBatches.size());
        modelBatches.push_back(std::move(batch));
    };

    const auto& mainRenderEntries = QueryRenderEntries(camPos3, m_ViewDistance, true);
    for (int entryIndex : mainRenderEntries)
    {
        const auto& cacheEntry = m_RenderCacheEntries[entryIndex];
        auto* entity = cacheEntry.EntityPtr;
        auto* renderable = cacheEntry.Renderable;
        auto* transform = cacheEntry.Transform;
        if (!entity || !renderable || !transform) continue;
        if (hidePlayerInTopDown && entity == m_CachedPlayer) continue;
        if (!ShouldDrawForGrassDensity(*entity, *renderable, m_GrassDensityMul)) continue;

        if (!PassesViewCulling(*renderable, *transform, frustum, camPos3,
                               m_ViewDistance, m_VisibilityMgr, true))
        {
            continue;
        }

        // DistanceVisibilityManager: per-entity fade alpha + draw skip.
        // Manager null veya disabled ise eski davranis (full visible).
        float fadeAlpha = 1.0f;
        if (m_VisibilityMgr && !renderable->GetTerrain())
        {
            const auto& vs = m_VisibilityMgr->Get(entity);
            if (!vs.ShouldDraw)
                continue;
            fadeAlpha = vs.Alpha;
        }

        bool isPlayer = (entity == m_CachedPlayer);
        const float viewDistance = GetVisibilityDistanceXZ(*renderable, *transform, camPos3);
        Model* drawModel = renderable->GetModelForDistance(GetLODBiasedDistance(viewDistance, m_LODBias));
        if (!isPlayer && fadeAlpha >= 0.999f && canInstanceStaticModel(cacheEntry, renderable, drawModel))
        {
            addModelBatch(drawModel, renderable->GetMaterial(), renderable->GetNoCull(),
                renderable->GetDrawWorldMatrix(*transform));
            continue;
        }

        // Player character does not receive shadows
        if (isPlayer) renderer.SetNoShadowReceive(true);

        const bool fading = (fadeAlpha < 0.999f);
        if (fading) renderer.SetEntityFadeAlpha(fadeAlpha);

        renderable->Draw(renderer, view, proj);
        if (auto* modular = cacheEntry.Modular)
            modular->DrawAll(renderer, transform->GetWorldMatrix(), view, proj);

        if (fading) renderer.ClearEntityFadeAlpha();

        if (isPlayer) renderer.SetNoShadowReceive(false);
    }

    for (const auto& batch : modelBatches)
    {
        if (!batch.ModelPtr || batch.Worlds.empty()) continue;
        if (batch.Worlds.size() == 1)
            renderer.DrawModel(*batch.ModelPtr, XMLoadFloat4x4(&batch.Worlds[0]), view, proj,
                batch.MaterialPtr, batch.NoCull);
        else
            renderer.DrawModelInstanced(*batch.ModelPtr, batch.Worlds.data(),
                static_cast<unsigned int>(batch.Worlds.size()), view, proj,
                batch.MaterialPtr, batch.NoCull);
    }

    DrawWeaponAttachments(renderer, view, proj, hidePlayerInTopDown);
    DrawWeaponAttachmentDebug(renderer, view * proj, hidePlayerInTopDown);
    DrawWeaponEffects(renderer, view, proj, hidePlayerInTopDown);

    // --- Debug collider visualization ---
    if (m_DebugColliders)
        DrawDebugColliders(renderer, view * proj);
}

// ---------------------------------------------------------------------------
// Debug: project 3D world-space AABB corners to 2D screen and draw wireframe
// ---------------------------------------------------------------------------
static XMFLOAT3 WorldToScreen(const XMFLOAT3& world, const XMMATRIX& viewProj, int vpW, int vpH)
{
    const XMVECTOR pos = XMVectorSet(world.x, world.y, world.z, 1.0f);
    const XMVECTOR clip = XMVector4Transform(pos, viewProj);
    const float w = XMVectorGetW(clip);
    if (w <= 1e-4f)
        return { 0.0f, 0.0f, -1.0f };

    const float invW = 1.0f / w;
    const XMFLOAT3 ndc = {
        XMVectorGetX(clip) * invW,
        XMVectorGetY(clip) * invW,
        XMVectorGetZ(clip) * invW
    };
    return {
        (ndc.x * 0.5f + 0.5f) * (float)vpW,
        (-ndc.y * 0.5f + 0.5f) * (float)vpH,
        ndc.z
    };
}

void Scene::DrawDebugColliders(DX11Renderer& renderer, const XMMATRIX& viewProj)
{
    if (m_ViewportW <= 0 || m_ViewportH <= 0) return;

    renderer.BeginUI();

    constexpr float kDebugColliderDrawDistance = 100.0f;
    constexpr float kDebugColliderDrawDistanceSq =
        kDebugColliderDrawDistance * kDebugColliderDrawDistance;

    const TransformComponent* cameraTransform = nullptr;
    if (m_MainCamera && m_MainCamera->GetOwner())
        cameraTransform = m_MainCamera->GetOwner()->GetComponent<TransformComponent>();

    // 12 edges of a box
    static const int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7}
    };

    auto drawBox = [&](const XMFLOAT3& mn, const XMFLOAT3& mx, float r, float g, float b)
    {
        XMFLOAT3 corners[8] = {
            { mn.x, mn.y, mn.z }, { mx.x, mn.y, mn.z },
            { mx.x, mn.y, mx.z }, { mn.x, mn.y, mx.z },
            { mn.x, mx.y, mn.z }, { mx.x, mx.y, mn.z },
            { mx.x, mx.y, mx.z }, { mn.x, mx.y, mx.z }
        };

        XMFLOAT3 scr[8];
        bool allBehind = true;
        for (int i = 0; i < 8; i++)
        {
            scr[i] = WorldToScreen(corners[i], viewProj, m_ViewportW, m_ViewportH);
            if (scr[i].z > 0.0f && scr[i].z < 1.0f) allBehind = false;
        }
        if (allBehind) return;

        for (auto& e : edges)
        {
            if (scr[e[0]].z <= 0.0f || scr[e[1]].z <= 0.0f) continue;
            renderer.DrawLineUI(scr[e[0]].x, scr[e[0]].y,
                                scr[e[1]].x, scr[e[1]].y,
                                r, g, b, 0.7f, 1.5f);
        }
    };

    auto drawTriangleWireframe = [&](const std::vector<XMFLOAT3>& verts,
                                     const std::vector<uint32_t>& indices,
                                     float r, float g, float b)
    {
        if (verts.empty() || indices.size() < 3)
            return;

        for (size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            const uint32_t ia = indices[i];
            const uint32_t ib = indices[i + 1];
            const uint32_t ic = indices[i + 2];
            if (ia >= verts.size() || ib >= verts.size() || ic >= verts.size())
                continue;

            XMFLOAT3 scr[3] = {
                WorldToScreen(verts[ia], viewProj, m_ViewportW, m_ViewportH),
                WorldToScreen(verts[ib], viewProj, m_ViewportW, m_ViewportH),
                WorldToScreen(verts[ic], viewProj, m_ViewportW, m_ViewportH)
            };

            if (scr[0].z <= 0.0f || scr[1].z <= 0.0f || scr[2].z <= 0.0f)
                continue;

            renderer.DrawLineUI(scr[0].x, scr[0].y, scr[1].x, scr[1].y, r, g, b, 0.8f, 1.5f);
            renderer.DrawLineUI(scr[1].x, scr[1].y, scr[2].x, scr[2].y, r, g, b, 0.8f, 1.5f);
            renderer.DrawLineUI(scr[2].x, scr[2].y, scr[0].x, scr[0].y, r, g, b, 0.8f, 1.5f);
        }
    };

    for (auto* entity : m_Entities)
    {
        if (!entity) continue;
        auto* col = entity->GetComponent<ColliderComponent>();
        if (!col) continue;

        auto* tf = entity->GetComponent<TransformComponent>();
        if (cameraTransform)
        {
            XMFLOAT3 mn, mx;
            col->GetWorldBounds(mn, mx);
            const float centerX = 0.5f * (mn.x + mx.x);
            const float centerZ = 0.5f * (mn.z + mx.z);
            const float dx = centerX - cameraTransform->Position.x;
            const float dz = centerZ - cameraTransform->Position.z;
            if (dx * dx + dz * dz > kDebugColliderDrawDistanceSq)
                continue;
        }

        if (col->IsCompound())
        {
            // Draw each sub-collider with appropriate color
            for (auto& sc : col->SubColliders)
            {
                // Color: green=walkable, red=blocking, blue=trigger
                float r = 1.0f, g = 0.0f, b = 0.0f; // default: red (blocking)
                if (sc.IsWalkable)
                { r = 0.0f; g = 1.0f; b = 0.0f; }   // green
                else if ((sc.LayerMask & CollisionLayer::Trigger) != 0)
                { r = 0.0f; g = 0.4f; b = 1.0f; }   // blue
                else if (!sc.BlocksMovement)
                { r = 1.0f; g = 1.0f; b = 0.0f; }   // yellow (non-blocking, non-walkable)

                if (sc.Shape != ColliderShape::Capsule)
                {
                    std::vector<XMFLOAT3> worldVerts;
                    std::vector<uint32_t> worldIndices;
                    if (sc.GetWorldTriangles(tf, worldVerts, worldIndices))
                    {
                        drawTriangleWireframe(worldVerts, worldIndices, r, g, b);
                        continue;
                    }
                }

                XMFLOAT3 mn, mx;
                sc.GetWorldBounds(tf, mn, mx);
                drawBox(mn, mx, r, g, b);
            }
        }
        else
        {
            // Legacy single shape
            XMFLOAT3 mn, mx;
            col->GetWorldBounds(mn, mx);

            float r = 1.0f, g = 0.0f, b = 0.0f; // default: red (blocking)
            if (col->Shape == ColliderShape::Capsule)
            { r = 0.0f; g = 0.8f; b = 1.0f; }   // cyan
            else if (col->IsWalkable)
            { r = 0.0f; g = 1.0f; b = 0.0f; }   // green
            else if ((col->LayerMask & CollisionLayer::Trigger) != 0)
            { r = 0.0f; g = 0.4f; b = 1.0f; }   // blue

            drawBox(mn, mx, r, g, b);
        }
    }

    renderer.EndUI();
}

void Scene::DrawDebugHorseModels(DX11Renderer& renderer, const XMMATRIX& viewProj)
{
    if (m_ViewportW <= 0 || m_ViewportH <= 0)
        return;

    bool beganUI = false;
    auto ensureUI = [&]()
    {
        if (!beganUI)
        {
            renderer.BeginUI();
            beganUI = true;
        }
    };

    auto transformPoint = [](const XMFLOAT3& local, const XMMATRIX& world) -> XMFLOAT3
    {
        XMVECTOR p = XMVector3TransformCoord(XMLoadFloat3(&local), world);
        XMFLOAT3 out;
        XMStoreFloat3(&out, p);
        return out;
    };

    auto drawCross = [&](const XMFLOAT3& worldPos, float r, float g, float b, float radius)
    {
        XMFLOAT3 screen = WorldToScreen(worldPos, viewProj, m_ViewportW, m_ViewportH);
        if (screen.z <= 0.0f || screen.z >= 1.0f)
            return;

        ensureUI();
        renderer.DrawLineUI(screen.x - radius, screen.y, screen.x + radius, screen.y, r, g, b, 0.95f, 2.0f);
        renderer.DrawLineUI(screen.x, screen.y - radius, screen.x, screen.y + radius, r, g, b, 0.95f, 2.0f);
    };

    auto drawBoneLine = [&](const XMFLOAT3& a, const XMFLOAT3& b, float r, float g, float bl, float alpha, float thickness)
    {
        XMFLOAT3 sa = WorldToScreen(a, viewProj, m_ViewportW, m_ViewportH);
        XMFLOAT3 sb = WorldToScreen(b, viewProj, m_ViewportW, m_ViewportH);
        if (sa.z <= 0.0f || sa.z >= 1.0f || sb.z <= 0.0f || sb.z >= 1.0f)
            return;

        ensureUI();
        renderer.DrawLineUI(sa.x, sa.y, sb.x, sb.y, r, g, bl, alpha, thickness);
    };

    for (auto* entity : m_Entities)
    {
        if (!entity)
            continue;

        auto* render = entity->GetComponent<RenderComponent>();
        auto* transform = entity->GetComponent<TransformComponent>();
        if (!render || !transform)
            continue;

        auto* model = render->GetModel();
        if (!model || !model->IsHorseDebugModel())
            continue;

        XMMATRIX world = transform->GetWorldMatrix();
        if (fabsf(render->GetVisualYOffset()) > 0.0001f)
            world = world * XMMatrixTranslation(0.0f, render->GetVisualYOffset(), 0.0f);

        drawCross(transformPoint({ 0.0f, 0.0f, 0.0f }, world), 1.0f, 0.85f, 0.25f, 7.0f);

        for (int nodeIndex = 0; nodeIndex < static_cast<int>(model->GetNodeCount()); nodeIndex++)
        {
            const int parent = model->GetNodeParent(nodeIndex);
            if (parent < 0)
                continue;

            XMFLOAT3 localPos{};
            XMFLOAT3 localParent{};
            if (!model->GetNodeModelSpacePosition(nodeIndex, localPos) ||
                !model->GetNodeModelSpacePosition(parent, localParent))
                continue;

            drawBoneLine(transformPoint(localParent, world),
                         transformPoint(localPos, world),
                         0.25f, 0.95f, 1.0f, 0.70f, 1.5f);
        }

        for (size_t subMeshIndex = 0; subMeshIndex < model->GetSubMeshCount(); subMeshIndex++)
        {
            SubMeshDebugInfo info;
            if (!model->GetSubMeshDebugInfo(subMeshIndex, info))
                continue;

            const XMFLOAT3 worldOrigin = transformPoint(info.Origin, world);
            if (info.UsesRigidNodeBinding)
                drawCross(worldOrigin, 1.0f, 0.3f, 0.9f, 6.0f);
            else if (info.SkinningApplied)
                drawCross(worldOrigin, 0.25f, 1.0f, 0.45f, 5.0f);
            else
                drawCross(worldOrigin, 1.0f, 0.4f, 0.15f, 4.0f);
        }
    }

    if (beganUI)
        renderer.EndUI();
}

void Scene::DrawWeaponAttachments(DX11Renderer& renderer,
                                  const XMMATRIX& view,
                                  const XMMATRIX& proj,
                                  bool hidePlayerInTopDown)
{
    if (m_RenderCacheDirty)
        RebuildRenderCache();

    for (int entryIndex : m_RenderDynamicEntries)
    {
        if (entryIndex < 0 || entryIndex >= static_cast<int>(m_RenderCacheEntries.size()))
            continue;

        auto* entity = m_RenderCacheEntries[entryIndex].EntityPtr;
        if (!entity)
            continue;
        if (hidePlayerInTopDown && entity == m_CachedPlayer)
            continue;

        auto* weaponAttachment = m_RenderCacheEntries[entryIndex].WeaponAttachment;
        if (!weaponAttachment || !weaponAttachment->HasWeaponModel())
            continue;

        weaponAttachment->Draw(renderer, view, proj);
    }
}

void Scene::DrawWeaponAttachmentDebug(DX11Renderer& renderer,
                                      const XMMATRIX& viewProj,
                                      bool hidePlayerInTopDown)
{
    if (m_ViewportW <= 0 || m_ViewportH <= 0)
        return;

    bool beganUI = false;
    auto ensureUI = [&]()
    {
        if (!beganUI)
        {
            renderer.BeginUI();
            beganUI = true;
        }
    };

    auto transformPoint = [](const XMFLOAT3& local, const XMFLOAT4X4& worldMatrix) -> XMFLOAT3
    {
        const XMMATRIX world = XMLoadFloat4x4(&worldMatrix);
        XMFLOAT3 out;
        XMStoreFloat3(&out, XMVector3TransformCoord(XMLoadFloat3(&local), world));
        return out;
    };

    auto drawMarker = [&](const XMFLOAT3& worldPos, float r, float g, float b, float radius)
    {
        const XMFLOAT3 screen = WorldToScreen(worldPos, viewProj, m_ViewportW, m_ViewportH);
        if (screen.z <= 0.0f || screen.z >= 1.0f)
            return;

        ensureUI();
        renderer.DrawFilledEllipseUI(screen.x, screen.y, radius, radius, r, g, b, 0.85f);
        renderer.DrawLineUI(screen.x - radius - 2.0f, screen.y, screen.x + radius + 2.0f, screen.y, r, g, b, 0.95f, 1.5f);
        renderer.DrawLineUI(screen.x, screen.y - radius - 2.0f, screen.x, screen.y + radius + 2.0f, r, g, b, 0.95f, 1.5f);
    };

    auto drawAxes = [&](const XMFLOAT4X4& worldMatrix, float axisLength)
    {
        const XMFLOAT3 origin = transformPoint({ 0.0f, 0.0f, 0.0f }, worldMatrix);
        const XMFLOAT3 axisX = transformPoint({ axisLength, 0.0f, 0.0f }, worldMatrix);
        const XMFLOAT3 axisY = transformPoint({ 0.0f, axisLength, 0.0f }, worldMatrix);
        const XMFLOAT3 axisZ = transformPoint({ 0.0f, 0.0f, axisLength }, worldMatrix);

        const XMFLOAT3 screenOrigin = WorldToScreen(origin, viewProj, m_ViewportW, m_ViewportH);
        const XMFLOAT3 screenX = WorldToScreen(axisX, viewProj, m_ViewportW, m_ViewportH);
        const XMFLOAT3 screenY = WorldToScreen(axisY, viewProj, m_ViewportW, m_ViewportH);
        const XMFLOAT3 screenZ = WorldToScreen(axisZ, viewProj, m_ViewportW, m_ViewportH);
        if (screenOrigin.z <= 0.0f || screenOrigin.z >= 1.0f)
            return;

        ensureUI();
        if (screenX.z > 0.0f && screenX.z < 1.0f)
            renderer.DrawLineUI(screenOrigin.x, screenOrigin.y, screenX.x, screenX.y, 1.0f, 0.2f, 0.2f, 0.95f, 1.75f);
        if (screenY.z > 0.0f && screenY.z < 1.0f)
            renderer.DrawLineUI(screenOrigin.x, screenOrigin.y, screenY.x, screenY.y, 0.2f, 1.0f, 0.2f, 0.95f, 1.75f);
        if (screenZ.z > 0.0f && screenZ.z < 1.0f)
            renderer.DrawLineUI(screenOrigin.x, screenOrigin.y, screenZ.x, screenZ.y, 0.25f, 0.7f, 1.0f, 0.95f, 1.75f);
    };

    auto matrixTranslation = [](const XMFLOAT4X4& worldMatrix) -> XMFLOAT3
    {
        return { worldMatrix._41, worldMatrix._42, worldMatrix._43 };
    };

    auto drawDebugNode = [&](bool hasNode, const XMFLOAT4X4& worldMatrix, float r, float g, float b, float axisLength, float radius)
    {
        if (!hasNode)
            return;

        drawAxes(worldMatrix, axisLength);
        drawMarker(matrixTranslation(worldMatrix), r, g, b, radius);
    };

    if (m_RenderCacheDirty)
        RebuildRenderCache();

    for (int entryIndex : m_RenderDynamicEntries)
    {
        if (entryIndex < 0 || entryIndex >= static_cast<int>(m_RenderCacheEntries.size()))
            continue;

        auto* entity = m_RenderCacheEntries[entryIndex].EntityPtr;
        if (!entity)
            continue;
        if (hidePlayerInTopDown && entity == m_CachedPlayer)
            continue;

        auto* weaponAttachment = m_RenderCacheEntries[entryIndex].WeaponAttachment;
        if (!weaponAttachment || !weaponAttachment->HasWeaponModel() || !weaponAttachment->IsDebugDrawEnabled())
            continue;

        WeaponAttachmentComponent::DebugInfo debugInfo;
        if (!weaponAttachment->GetDebugInfo(debugInfo))
            continue;

        drawDebugNode(debugInfo.HasCharacterHand, debugInfo.CharacterHandWorld, 1.0f, 0.95f, 0.25f, 0.07f, 3.0f);
        drawDebugNode(debugInfo.HasCharacterSocket, debugInfo.CharacterSocketWorld, 0.3f, 1.0f, 0.4f, 0.08f, 3.5f);
        drawDebugNode(debugInfo.HasWeaponSocket, debugInfo.WeaponSocketWorld, 1.0f, 0.25f, 0.35f, 0.08f, 3.5f);
        drawDebugNode(debugInfo.HasWeaponFxBase, debugInfo.WeaponFxBaseWorld, 1.0f, 0.55f, 0.15f, 0.06f, 2.75f);
        drawDebugNode(debugInfo.HasWeaponFxTip, debugInfo.WeaponFxTipWorld, 0.2f, 0.95f, 1.0f, 0.06f, 2.75f);

        if (debugInfo.HasWeaponFxBase && debugInfo.HasWeaponFxTip)
        {
            const XMFLOAT3 fxBaseScreen = WorldToScreen(matrixTranslation(debugInfo.WeaponFxBaseWorld), viewProj, m_ViewportW, m_ViewportH);
            const XMFLOAT3 fxTipScreen = WorldToScreen(matrixTranslation(debugInfo.WeaponFxTipWorld), viewProj, m_ViewportW, m_ViewportH);
            if (fxBaseScreen.z > 0.0f && fxBaseScreen.z < 1.0f &&
                fxTipScreen.z > 0.0f && fxTipScreen.z < 1.0f)
            {
                ensureUI();
                renderer.DrawLineUI(fxBaseScreen.x, fxBaseScreen.y, fxTipScreen.x, fxTipScreen.y,
                    1.0f, 0.7f, 0.1f, 0.95f, 2.25f);
            }
        }

        if (debugInfo.HasCharacterAttach && debugInfo.HasWeaponSocket && debugInfo.AlignmentError > 0.01f)
        {
            const XMFLOAT3 attachScreen = WorldToScreen(matrixTranslation(debugInfo.CharacterAttachWorld), viewProj, m_ViewportW, m_ViewportH);
            const XMFLOAT3 socketScreen = WorldToScreen(matrixTranslation(debugInfo.WeaponSocketWorld), viewProj, m_ViewportW, m_ViewportH);
            if (attachScreen.z > 0.0f && attachScreen.z < 1.0f &&
                socketScreen.z > 0.0f && socketScreen.z < 1.0f)
            {
                ensureUI();
                renderer.DrawLineUI(attachScreen.x, attachScreen.y, socketScreen.x, socketScreen.y,
                    1.0f, 0.1f, 0.1f, 0.95f, 2.0f);
            }
        }
    }

    if (beganUI)
        renderer.EndUI();
}

void Scene::DrawWeaponEffects(DX11Renderer& renderer,
                             const XMMATRIX& view,
                             const XMMATRIX& proj,
                             bool hidePlayerInTopDown)
{
    std::vector<WeaponEffectRenderInstance> flameInstances;
    flameInstances.reserve(8);

    XMFLOAT3 cameraWorld = { 0.0f, 0.0f, 0.0f };
    if (m_MainCamera)
    {
        if (auto* camOwner = m_MainCamera->GetOwner())
        {
            if (auto* camTransform = camOwner->GetComponent<TransformComponent>())
                cameraWorld = camTransform->Position;
        }
    }

    if (m_RenderCacheDirty)
        RebuildRenderCache();

    for (int entryIndex : m_RenderDynamicEntries)
    {
        if (entryIndex < 0 || entryIndex >= static_cast<int>(m_RenderCacheEntries.size()))
            continue;

        auto* entity = m_RenderCacheEntries[entryIndex].EntityPtr;
        if (!entity)
            continue;
        if (hidePlayerInTopDown && entity == m_CachedPlayer)
            continue;

        auto* flame = m_RenderCacheEntries[entryIndex].WeaponFlame;
        if (!flame || !flame->IsEnabled())
            continue;

        XMFLOAT3 baseWorld{};
        XMFLOAT3 tipWorld{};
        if (!flame->ResolveFlameSegmentWorldPositions(baseWorld, tipWorld))
            continue;

        const auto& settings = flame->Settings();
        const float seed = StableNameSeed(entity->Name);
        const float pulse = 0.98f + 0.02f * sinf(m_TotalTime * 4.6f + seed * 5.1f);
        const float flicker = 0.985f + 0.015f * sinf(m_TotalTime * 8.2f + seed * 8.7f);

        WeaponEffectRenderInstance instance;
        instance.Base = baseWorld;
        instance.Tip = tipWorld;
        instance.EffectKind = static_cast<WeaponEffectKind>(
            std::clamp(settings.EffectKind, 0, 3));
        instance.ColorHot = settings.ColorHot;
        instance.ColorMid = settings.ColorMid;
        instance.ColorSmokeDark = settings.ColorSmokeDark;
        instance.CoreWidth = settings.CoreWidth;
        instance.OuterWidth = settings.OuterWidth;
        instance.FlameHeight = settings.FlameHeight;
        instance.FlameAlpha = settings.FlameAlpha;
        instance.Intensity = settings.Intensity * pulse * flicker;
        instance.FlameLength = settings.FlameLength;
        instance.CoreWidthScale = settings.CoreWidthScale;
        instance.OuterWidthScale = settings.OuterWidthScale;
        instance.CoreBrightness = settings.CoreBrightness;
        instance.OuterBrightness = settings.OuterBrightness;
        instance.OuterLift = settings.OuterLift;
        instance.TipLift = settings.TipLift;
        instance.NoiseStrength = settings.NoiseStrength;
        instance.NoiseScrollSpeed1 = settings.NoiseScrollSpeed1;
        instance.NoiseScrollSpeed2 = settings.NoiseScrollSpeed2;

        if (instance.EffectKind == WeaponEffectKind::Electric)
        {
            if (auto* weaponAttachment = m_RenderCacheEntries[entryIndex].WeaponAttachment)
            {
                WeaponAttachmentComponent::DebugInfo debugInfo;
                if (weaponAttachment->GetDebugInfo(debugInfo))
                {
                    const XMVECTOR bladeFallback = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
                    auto lengthSq = [](XMVECTOR value) -> float
                    {
                        return XMVectorGetX(XMVector3LengthSq(value));
                    };
                    auto safeNormalize = [&](XMVECTOR value, XMVECTOR fallback) -> XMVECTOR
                    {
                        if (lengthSq(value) <= 0.000001f)
                            value = fallback;
                        if (lengthSq(value) <= 0.000001f)
                            value = bladeFallback;
                        return XMVector3Normalize(value);
                    };

                    const XMVECTOR baseV = XMLoadFloat3(&baseWorld);
                    const XMVECTOR tipV = XMLoadFloat3(&tipWorld);
                    const XMVECTOR bladeDirV = safeNormalize(tipV - baseV, bladeFallback);
                    const XMMATRIX weaponWorld = XMLoadFloat4x4(&debugInfo.FinalWeaponWorld);
                    const XMVECTOR swordSide = safeNormalize(
                        XMVector3TransformNormal(XMVectorSet(-1.0f, 0.0f, 0.0f, 0.0f), weaponWorld),
                        XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f));
                    const XMVECTOR swordUp = safeNormalize(
                        XMVector3TransformNormal(XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f), weaponWorld),
                        bladeFallback);
                    const XMVECTOR swordDepth = safeNormalize(
                        XMVector3TransformNormal(XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), weaponWorld),
                        XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f));

                    auto projectOntoBladePlane = [&](XMVECTOR axis, XMVECTOR fallback) -> XMVECTOR
                    {
                        XMVECTOR projected = axis - bladeDirV * XMVector3Dot(axis, bladeDirV);
                        if (lengthSq(projected) <= 0.000001f)
                            projected = fallback - bladeDirV * XMVector3Dot(fallback, bladeDirV);
                        if (lengthSq(projected) <= 0.000001f)
                            projected = XMVector3Cross(bladeDirV, XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f));
                        if (lengthSq(projected) <= 0.000001f)
                            projected = XMVector3Cross(bladeDirV, XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f));
                        return safeNormalize(projected, fallback);
                    };

                    const XMVECTOR emissionSide = projectOntoBladePlane(swordSide + swordDepth * 0.46f, swordUp);
                    const XMVECTOR emissionForward = safeNormalize(
                        bladeDirV * 0.58f + emissionSide * 0.56f + swordDepth * 0.14f,
                        bladeDirV);
                    const XMVECTOR emissionUp = safeNormalize(
                        XMVector3Cross(emissionForward, emissionSide),
                        swordUp);

                    XMStoreFloat3(&instance.EffectUp, emissionUp);
                    XMStoreFloat3(&instance.EffectForward, emissionForward);
                    XMStoreFloat3(&instance.EffectSide, emissionSide);
                }
            }
        }

        flameInstances.push_back(instance);
    }

    if (!flameInstances.empty())
        renderer.DrawWeaponEffects(flameInstances, view, proj, cameraWorld, m_TotalTime);
}

void Scene::LoadDefaultScene(ID3D11Device* device, ID3D11DeviceContext* context)
{
    auto assetsPath = FindAssetsPath();

    // ? Ses yükleme
    std::wstring testTonePath = (assetsPath / L"Sounds" / L"test_tone.wav").wstring();
    AudioSystem::LoadSound("test_tone", testTonePath);

    std::wstring bgmPath = (assetsPath / L"Sounds" / L"test.mp3").wstring();
    AudioSystem::LoadSound("bgm", bgmPath);

    // ? Cube entity — kendi Material'ý ile
    Entity* cube = new Entity("Cube", "Static");

    auto* transform = cube->AddComponent<TransformComponent>();
    transform->Position = { -3.0f, 0.0f, 0.0f };

    auto* mesh = new Mesh();
    mesh->InitializeCube(device);

    auto* cubeMaterial = new Material();
    std::wstring cubeTexPath = (assetsPath / L"Textures" / L"test.png").wstring();
    cubeMaterial->LoadTexture(cubeTexPath, device, context);

    auto* renderable = cube->AddComponent<RenderComponent>();
    renderable->SetMesh(mesh);
    renderable->SetMaterial(cubeMaterial);

    // Küp statik collider
    auto* cubeCollider = cube->AddComponent<ColliderComponent>();
    cubeCollider->HalfExtents = { 1.0f, 1.0f, 1.0f };

    // Küp dönme animasyonu
    auto* cubeAnim = cube->AddComponent<AnimationComponent>();
    cubeAnim->Type = AnimationType::Rotate;
    cubeAnim->RotationSpeed = { 0.0f, 1.5f, 0.0f }; // Y ekseninde dönüþ

    AddEntity(cube);

    // ? OBJ model entity — kendi Material'ý ile
    std::string modelPath =
        (assetsPath / "Models" / "FinalBaseMesh.obj").string();

    auto* loadedModel = new Model();
    if (loadedModel->LoadFromFile(modelPath, device))
    {
        Entity* modelEntity = new Entity("Model", "Static");

        auto* modelTransform = modelEntity->AddComponent<TransformComponent>();
        modelTransform->Position = { 3.0f, 0.0f, 0.0f };

        auto* modelMaterial = new Material();
        std::wstring modelTexPath = (assetsPath / L"Textures" / L"test.png").wstring();
        modelMaterial->LoadTexture(modelTexPath, device, context);

        auto* modelRenderable = modelEntity->AddComponent<RenderComponent>();
        modelRenderable->SetModel(loadedModel);
        modelRenderable->SetMaterial(modelMaterial);

        // Model bob animasyonu (yukarý-aþaðý salýným)
        auto* modelAnim = modelEntity->AddComponent<AnimationComponent>();
        modelAnim->Type = AnimationType::Bob;
        modelAnim->BobAmplitude = 0.5f;
        modelAnim->BobFrequency = 0.8f;

        AddEntity(modelEntity);
    }
    else
    {
        OutputDebugStringA("[Scene] Model yuklenemedi!\n");
        delete loadedModel;
    }

    // ? Terrain entity — heightmap arazi
    Entity* terrainEntity = new Entity("Terrain", "Static");

    auto* terrainTransform = terrainEntity->AddComponent<TransformComponent>();
    terrainTransform->Position = { 0.0f, -2.0f, 0.0f };

    auto* terrain = new Terrain();
    std::wstring hmPath = (assetsPath / L"Textures" / L"heightmap.png").wstring();
    if (terrain->LoadFromHeightmap(hmPath, device, 8.0f, 0.5f))
    {
        auto* terrainMaterial = new Material();
        std::wstring terrainTexPath = (assetsPath / L"Textures" / L"test.png").wstring();
        terrainMaterial->LoadTexture(terrainTexPath, device, context);

        auto* terrainRenderable = terrainEntity->AddComponent<RenderComponent>();
        terrainRenderable->SetTerrain(terrain);
        terrainRenderable->SetMaterial(terrainMaterial);

        AddEntity(terrainEntity);
    }
    else
    {
        OutputDebugStringA("[Scene] Terrain yuklenemedi!\n");
        delete terrain;
        delete terrainEntity;
    }

    // ? Camera entity
    Entity* cameraEntity = new Entity("MainCamera", "Camera");
    auto* camTransform = cameraEntity->AddComponent<TransformComponent>();
    camTransform->Position  = { 0.0f, 12.0f, -5.0f };
    camTransform->Rotation.x = 0.101884f; // oyun ici Y tusu ile kaydedilen baslangic pitch acisi

    m_MainCamera = cameraEntity->AddComponent<CameraComponent>();
    SetMainCamera(m_MainCamera);

    AddEntity(cameraEntity);

    // ? Point Light — kýrmýzý, küpün yanýnda
    Entity* pointLight1 = new Entity("PointLight_Red", "Light");
    auto* pl1Transform = pointLight1->AddComponent<TransformComponent>();
    pl1Transform->Position = { -3.0f, 3.0f, 2.0f };

    auto* pl1 = pointLight1->AddComponent<LightComponent>();
    pl1->Type      = LightType::Point;
    pl1->Color     = { 1.0f, 0.3f, 0.3f };
    pl1->Intensity = 2.0f;
    pl1->Range     = 15.0f;

    // Kýrmýzý ýþýk path animasyonu — sahne etrafýnda gez
    auto* pl1Anim = pointLight1->AddComponent<AnimationComponent>();
    pl1Anim->Type = AnimationType::Path;
    pl1Anim->PathSpeed = 3.0f;
    pl1Anim->LoopPath = true;
    pl1Anim->Waypoints = {
        { -3.0f, 3.0f,  2.0f },
        {  3.0f, 3.0f,  2.0f },
        {  3.0f, 3.0f, -2.0f },
        { -3.0f, 3.0f, -2.0f }
    };

    AddEntity(pointLight1);

    // ? Point Light — mavi, modelin yanýnda
    Entity* pointLight2 = new Entity("PointLight_Blue", "Light");
    auto* pl2Transform = pointLight2->AddComponent<TransformComponent>();
    pl2Transform->Position = { 3.0f, 3.0f, -2.0f };

    auto* pl2 = pointLight2->AddComponent<LightComponent>();
    pl2->Type      = LightType::Point;
    pl2->Color     = { 0.3f, 0.3f, 1.0f };
    pl2->Intensity = 2.0f;
    pl2->Range     = 15.0f;

    AddEntity(pointLight2);

    // ? Spot Light — yukarýdan aþaðýya sahne merkezine
    Entity* spotLight1 = new Entity("SpotLight_Main", "Light");
    auto* sl1Transform = spotLight1->AddComponent<TransformComponent>();
    sl1Transform->Position = { 0.0f, 10.0f, 0.0f };

    auto* sl1 = spotLight1->AddComponent<LightComponent>();
    sl1->Type          = LightType::Spot;
    sl1->Color         = { 1.0f, 1.0f, 0.8f };
    sl1->Range         = 25.0f;
    sl1->Direction     = { 0.0f, -1.0f, 0.0f };
    sl1->InnerAngleDeg = 15.0f;
    sl1->OuterAngleDeg = 30.0f;

    AddEntity(spotLight1);

    // ? Fizik test: düþen küp (rigidbody + collider)
    Entity* fallingCube = new Entity("FallingCube", "Dynamic");

    auto* fallTransform = fallingCube->AddComponent<TransformComponent>();
    fallTransform->Position = { -3.0f, 8.0f, 0.0f };

    auto* fallMesh = new Mesh();
    fallMesh->InitializeCube(device);

    auto* fallMaterial = new Material();
    fallMaterial->LoadTexture((assetsPath / L"Textures" / L"test.png").wstring(), device, context);

    auto* fallRenderable = fallingCube->AddComponent<RenderComponent>();
    fallRenderable->SetMesh(fallMesh);
    fallRenderable->SetMaterial(fallMaterial);

    auto* fallRb = fallingCube->AddComponent<RigidbodyComponent>();
    fallRb->Mass = 2.0f;
    fallRb->UseGravity = true;

    auto* fallCollider = fallingCube->AddComponent<ColliderComponent>();
    fallCollider->HalfExtents = { 1.0f, 1.0f, 1.0f };

    AddEntity(fallingCube);

    // ? Zemin collider entity (görünmez, geniþ statik AABB)
    Entity* ground = new Entity("Ground", "Static");

    auto* groundTransform = ground->AddComponent<TransformComponent>();
    groundTransform->Position = { 0.0f, -2.0f, 0.0f };

    auto* groundCollider = ground->AddComponent<ColliderComponent>();
    groundCollider->HalfExtents = { 100.0f, 1.0f, 100.0f };

    auto* groundRb = ground->AddComponent<RigidbodyComponent>();
    groundRb->IsStatic = true;

    AddEntity(ground);

    // ? Ambient ses entity — MP3 background music loop
    Entity* ambientSound = new Entity("AmbientSound", "Audio");
    auto* ambientAudio = ambientSound->AddComponent<AudioComponent>();
    ambientAudio->SoundName = "bgm";
    ambientAudio->IsLooping = true;
    ambientAudio->Volume    = 0.5f;
    ambientAudio->Play();

    AddEntity(ambientSound);
}

CameraComponent* Scene::GetMainCamera()
{
    return m_MainCamera;
}
