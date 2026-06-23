#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/CameraComponent.h"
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
#include "Homec/Engine/CharacterAnimatorComponent.h"
#include "Homec/Engine/AudioSystem.h"
#include "Homec/Engine/AudioComponent.h"
#include "Homec/Engine/CollisionManager.h"
#include "Homec/Engine/PlayerController.h"
#include <fstream>
#include "Homec/Engine/Input.h"
#include <Windows.h>
#include <filesystem>
#include <cmath>
#include <cstdio>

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

void Scene::Clear()
{
    for (auto* entity : m_Entities)
    {
        if (entity)
        {
            entity->DestroyAllComponents();
            delete entity;
        }
    }
    m_Entities.clear();
    m_MainCamera = nullptr;
    m_TotalTime  = 0.0f;
    InvalidateEntityCache();
}

void Scene::AddEntity(Entity* entity)
{
    if (entity)
    {
        m_Entities.push_back(entity);
        m_EntityCacheDirty = true;
    }
}

void Scene::RemoveEntity(Entity* entity)
{
    if (!entity) return;

    auto it = std::find(m_Entities.begin(), m_Entities.end(), entity);
    if (it != m_Entities.end())
    {
        if (m_MainCamera && m_MainCamera->GetOwner() == entity)
            m_MainCamera = nullptr;

        (*it)->DestroyAllComponents();
        delete *it;
        m_Entities.erase(it);
        m_EntityCacheDirty = true;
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
    m_EntityCacheDirty = true;
    // Yeni harita yuklendiginde orbit mesafesini default'a sifirla,
    // boylece bir onceki haritada zoom-in olduysa yeni karakter gozukmez sorunu olusmaz.
    m_OrbitDist = 30.0f;
    LoadCameraConfig();
}

void Scene::LoadCameraConfig()
{
    float p, lh, hr, od;
    std::ifstream f("camera_settings.txt");
    if (f.is_open() && f >> p >> lh >> hr >> od)
    {
        if (m_MainCamera)
        {
            if (auto* camT = m_MainCamera->GetOwner()->GetComponent<TransformComponent>())
                camT->Rotation.x = p;
        }
        m_CamLookAtHeight = lh;
        m_CamHeightRatio = hr;
        m_OrbitDist = od;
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
    std::ofstream f("camera_settings.txt");
    if (f.is_open())
        f << p << " " << m_CamLookAtHeight << " " << m_CamHeightRatio << " " << m_OrbitDist;
}


void Scene::Update(float deltaTime)
{
    m_TotalTime += deltaTime;

    // Rebuild cached pointers when the entity list changes (before entity updates)
    if (m_EntityCacheDirty)
    {
        m_CachedPlayer  = nullptr;
        m_CachedTerrain = nullptr;
        for (auto* e : m_Entities)
        {
            if (!e) continue;
            if (!m_CachedPlayer  && e->Tag  == "Player")  m_CachedPlayer  = e;
            if (!m_CachedTerrain && e->Name == "Terrain")  m_CachedTerrain = e;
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
    if (player && !m_ConsoleBlocking)
    {
        auto* pt = player->GetComponent<TransformComponent>();
        auto* playerCtrl = player->GetComponent<PlayerController>();
        if (pt)
        {
            const float speed = 20.0f;
            bool moved = false;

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
            if (rightJustPress && m_ViewportW > 0 && m_MainCamera)
            {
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

                bool hit = false;
                if (terrain)
                {
                    float offX = terrainT ? terrainT->Position.x : 0.0f;
                    float offY = terrainT ? terrainT->Position.y : 0.0f;
                    float offZ = terrainT ? terrainT->Position.z : 0.0f;

                    const int   steps   = 256;
                    const float maxDist = 400.0f;
                    const float step    = maxDist / steps;

                    for (int i = 0; i < steps && !hit; i++)
                    {
                        float t  = step * i;
                        float wx = ro.x + rd.x * t;
                        float wy = ro.y + rd.y * t;
                        float wz = ro.z + rd.z * t;

                        float ty = terrain->GetHeightAtWorld(wx - offX, wz - offZ) + offY;
                        if (wy <= ty)
                        {
                            m_MoveTarget    = { wx, ty, wz };
                            m_HasMoveTarget = true;
                            hit = true;
                        }
                    }
                }

                if (!hit && fabsf(rd.y) > 0.001f)
                {
                    float t = (pt->Position.y - ro.y) / rd.y;
                    if (t > 0.0f)
                    {
                        m_MoveTarget    = { ro.x + rd.x * t, pt->Position.y, ro.z + rd.z * t };
                        m_HasMoveTarget = true;
                    }
                }
            }

            // Click-to-move hareketi — routed through PlayerController
            if (m_HasMoveTarget)
            {
                float dx = m_MoveTarget.x - pt->Position.x;
                float dz = m_MoveTarget.z - pt->Position.z;
                float distToTarget = sqrtf(dx * dx + dz * dz);

                if (distToTarget > 0.3f)
                {
                    float nx = dx / distToTarget;
                    float nz = dz / distToTarget;

                    if (playerCtrl)
                    {
                        moved = playerCtrl->MoveAndSlide({ nx, 0, nz }, speed, deltaTime, m_CollisionManager);
                    }
                    else
                    {
                        // Fallback: direct collision-aware move via CollisionManager
                        XMFLOAT3 moveVec = { nx * speed * deltaTime, 0, nz * speed * deltaTime };
                        auto* col = player->GetComponent<ColliderComponent>();
                        float capH = col ? col->CapsuleHeight : 1.8f;
                        float capR = col ? col->CapsuleRadius : 0.35f;
                        pt->Position = m_CollisionManager.MoveCapsuleWithSliding(
                            pt->Position, moveVec, capH, capR, player);
                        moved = true;
                    }

                    pt->Rotation.y = atan2f(nx, nz);

                    // Cancel move immediately when blocked by a collider
                    if (!moved)
                    {
                        m_HasMoveTarget = false;
                        m_MoveBlockedFrames = 0;
                    }
                    else
                    {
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
            if (auto* animator = player->GetComponent<CharacterAnimatorComponent>())
                animator->IsMoving = moved;

            m_RightWasDown = rightDown;
        }
    }

    // --- PlayerController physics: gravity + ground detection ---
    if (player)
    {
        auto* playerCtrl = player->GetComponent<PlayerController>();
        if (playerCtrl)
            playerCtrl->UpdatePhysics(deltaTime, m_CollisionManager);
    }

    // --- Admin fly-mode WASD/Space/Ctrl movement (gated by /gamemode 1) ---
    if (player && !m_ConsoleBlocking)
    {
        auto* pt         = player->GetComponent<TransformComponent>();
        auto* playerCtrl = player->GetComponent<PlayerController>();
        if (pt && playerCtrl && playerCtrl->FlyMode)
        {
            float flySpeed = Input::IsKeyDown(VK_LSHIFT) ? 60.0f : 25.0f;
            DirectX::XMFLOAT3 d = { 0, 0, 0 };

            if (playerCtrl->TopDownMode)
            {
                // Screen-relative XZ pan (no yaw). W/S = -Z/+Z (north/south),
                // A/D = -X/+X. Space/Ctrl adjust top-down camera altitude.
                if (Input::IsKeyDown('W')) d.z += 1.0f;
                if (Input::IsKeyDown('S')) d.z -= 1.0f;
                if (Input::IsKeyDown('D')) d.x += 1.0f;
                if (Input::IsKeyDown('A')) d.x -= 1.0f;
                if (Input::IsKeyDown(VK_SPACE))    playerCtrl->TopDownHeight += 30.0f * deltaTime;
                if (Input::IsKeyDown(VK_LCONTROL)) playerCtrl->TopDownHeight -= 30.0f * deltaTime;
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
                if (!flyMode && pt->Position.y < terrainY)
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
            // Zoom: scroll wheel ile mesafe ayari
            if (Input::ScrollDelta != 0 && !m_EditorBlocking)
            {
                m_OrbitDist -= (Input::ScrollDelta / 120.0f) * 1.6f;
                const float minDist = 8.0f;
                const float maxDist = 30.0f;
                m_OrbitDist = m_OrbitDist < minDist ? minDist : (m_OrbitDist > maxDist ? maxDist : m_OrbitDist);
                Input::ScrollDelta = 0;
            }

            // Edge-scroll yaw rotation
            if (m_ViewportW > 0 && !m_EditorBlocking)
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

            // K tuşu (Camera Edit Mode Toggle)
            if (m_AllowCameraEdit)
            {
                bool kDown = Input::IsKeyDown('K');
                if (kDown && !m_CamKeyWasDown)
                {
                    m_CameraAdjustMode = !m_CameraAdjustMode;
                    if (!m_CameraAdjustMode) SaveCameraConfig();
                    OutputDebugStringA(m_CameraAdjustMode ? "[Camera] Edit Mode ON (Up/Down=Pitch, O/L=Height, I/J=Ratio)\n" : "[Camera] Edit Mode OFF. Saved.\n");
                }
                m_CamKeyWasDown = kDown;
            }

            if (m_CameraAdjustMode)
            {
                float speed = deltaTime * 2.0f;
                if (Input::IsKeyDown(VK_UP))   pitch += speed;
                if (Input::IsKeyDown(VK_DOWN)) pitch -= speed;
                pitch = pitch < -1.5f ? -1.5f : (pitch > 1.5f ? 1.5f : pitch);
                camT->Rotation.x = pitch;

                if (Input::IsKeyDown('O')) m_CamLookAtHeight += speed;
                if (Input::IsKeyDown('L')) m_CamLookAtHeight -= speed;
                if (Input::IsKeyDown('I')) m_CamHeightRatio += speed * 0.5f;
                if (Input::IsKeyDown('J')) m_CamHeightRatio -= speed * 0.5f;
            }

            // Look-at: karakterin ust govdesine/basina bak
            const float lookAtHeight = m_CamLookAtHeight;
            // Kamera yüksekligi orbit mesafesiyle orantili
            const float heightRatio  = m_CamHeightRatio;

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

            // Kamera pozisyonu: yükseklik ve uzaklik orbit mesafeye bagli
            XMFLOAT3 desiredPos;
            desiredPos.x = lookAt.x - sinf(yaw) * cosf(pitch) * m_OrbitDist;
            desiredPos.z = lookAt.z - cosf(yaw) * cosf(pitch) * m_OrbitDist;
            desiredPos.y = lookAt.y + (heightRatio - sinf(pitch)) * m_OrbitDist;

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
    // Per-frame: ışıkları topla ve CBLighting oluştur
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

    for (auto entity : m_Entities)
    {
        if (!entity) continue;

        auto* light = entity->GetComponent<LightComponent>();
        if (!light) continue;

        auto* transform = entity->GetComponent<TransformComponent>();
        if (!transform) continue;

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
    XMVECTOR camPosV = XMLoadFloat3(&camPos3);

    // Light "eye" placed above/behind the camera along the light direction.
    // Sized for an MMO-style outdoor view: ~300m wide footprint around the
    // player so distant trees/buildings still cast shadows. Single-cascade
    // ortho map; if you later need 1km+ range switch to CSM.
    float shadowExtent = 150.0f; // half-size of shadow frustum (world units)
    XMVECTOR lightEye = camPosV - lightDir * 250.0f;
    XMVECTOR lightTarget = camPosV;
    XMVECTOR lightUp = XMVectorSet(0, 1, 0, 0);
    // Avoid degenerate up when light is nearly vertical
    if (fabsf(XMVectorGetY(lightDir)) > 0.99f)
        lightUp = XMVectorSet(0, 0, 1, 0);

    XMMATRIX lightView = XMMatrixLookAtLH(lightEye, lightTarget, lightUp);
    XMMATRIX lightProj = XMMatrixOrthographicLH(shadowExtent * 2.0f, shadowExtent * 2.0f, 0.5f, 600.0f);
    XMMATRIX lightVP = lightView * lightProj;

    XMStoreFloat4x4(&lighting.LightViewProj, XMMatrixTranspose(lightVP));
    // Bias scales with shadow texel size; 0.0015 keeps acne off at the wider
    // frustum without producing visible peter-panning on character feet.
    lighting.ShadowParams = { 0.0015f, static_cast<float>(m_ShadowMapSizeSetting), 1.0f, 2.0f };

    // Fog data
    lighting.FogParams = { m_FogStart, m_FogEnd, 0.0f, 0.0f };
    lighting.FogColor  = { m_FogColor.x, m_FogColor.y, m_FogColor.z, 0.0f };

    renderer.SetLighting(lighting);

    // ========== SHADOW PASS ==========
    renderer.BeginShadowPass();
    for (auto entity : m_Entities)
    {
        if (!entity) continue;
        if (entity == m_CachedPlayer) continue; // player casts no shadow
        if (entity->Tag == "Monster") continue; // canavarlar gölge yayınlamaz (animasyonla guncellenmediginden kotu gorunuyor)
        auto* renderable = entity->GetComponent<RenderComponent>();
        if (!renderable) continue;
        renderable->DrawShadow(renderer, lightVP);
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

    // Set shared pipeline state once before the entity draw loop
    renderer.PrepareScene();

    // Extract frustum planes for culling
    FrustumPlanes frustum;
    ExtractFrustum(view * proj, frustum);

    // Entity'leri çiz (with frustum culling)
    for (auto entity : m_Entities)
    {
        if (!entity) continue;

        auto* renderable = entity->GetComponent<RenderComponent>();
        auto* transform = entity->GetComponent<TransformComponent>();

        if (!renderable || !transform) continue;

        // Terrain is always large — skip frustum test
        if (!renderable->GetTerrain())
        {
            // Compute bounding sphere from model bounds or use a default
            float radius = 2.0f;
            auto* model = renderable->GetModel();
            if (model)
            {
                auto mn = model->GetBoundsMin();
                auto mx = model->GetBoundsMax();
                float dx = mx.x - mn.x, dy = mx.y - mn.y, dz = mx.z - mn.z;
                radius = sqrtf(dx * dx + dy * dy + dz * dz) * 0.5f;
                float maxScale = transform->Scale.x;
                if (transform->Scale.y > maxScale) maxScale = transform->Scale.y;
                if (transform->Scale.z > maxScale) maxScale = transform->Scale.z;
                radius *= maxScale;
            }

            if (!SphereInFrustum(frustum, transform->Position, radius))
                continue;

            // View distance culling (settings-driven)
            float edx = transform->Position.x - lighting.CameraPos.x;
            float edz = transform->Position.z - lighting.CameraPos.z;
            if (edx * edx + edz * edz > m_ViewDistance * m_ViewDistance)
                continue;
        }

        // Player character does not receive shadows
        bool isPlayer = (entity == m_CachedPlayer);
        if (isPlayer) renderer.SetNoShadowReceive(true);

        renderable->Draw(renderer, view, proj);

        if (isPlayer) renderer.SetNoShadowReceive(false);
    }

    // --- Debug collider visualization ---
    if (m_DebugColliders)
        DrawDebugColliders(renderer, view * proj);
}

// ---------------------------------------------------------------------------
// Debug: project 3D world-space AABB corners to 2D screen and draw wireframe
// ---------------------------------------------------------------------------
static XMFLOAT3 WorldToScreen(const XMFLOAT3& world, const XMMATRIX& viewProj, int vpW, int vpH)
{
    XMVECTOR pos = XMLoadFloat3(&world);
    XMVECTOR projected = XMVector3TransformCoord(pos, viewProj);
    XMFLOAT3 ndc;
    XMStoreFloat3(&ndc, projected);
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

    for (auto* entity : m_Entities)
    {
        if (!entity) continue;
        auto* col = entity->GetComponent<ColliderComponent>();
        if (!col) continue;

        auto* tf = entity->GetComponent<TransformComponent>();
        XMFLOAT3 entPos = tf ? tf->Position : XMFLOAT3{ 0, 0, 0 };

        if (col->IsCompound())
        {
            // Draw each sub-collider with appropriate color
            for (auto& sc : col->SubColliders)
            {
                XMFLOAT3 mn, mx;
                sc.GetWorldBounds(entPos, mn, mx);

                // Color: green=walkable, red=blocking, blue=trigger
                float r = 1.0f, g = 0.0f, b = 0.0f; // default: red (blocking)
                if (sc.IsWalkable)
                { r = 0.0f; g = 1.0f; b = 0.0f; }   // green
                else if ((sc.LayerMask & CollisionLayer::Trigger) != 0)
                { r = 0.0f; g = 0.4f; b = 1.0f; }   // blue
                else if (!sc.BlocksMovement)
                { r = 1.0f; g = 1.0f; b = 0.0f; }   // yellow (non-blocking, non-walkable)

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

void Scene::LoadDefaultScene(ID3D11Device* device, ID3D11DeviceContext* context)
{
    auto assetsPath = FindAssetsPath();

    // ✅ Ses yükleme
    std::wstring testTonePath = (assetsPath / L"Sounds" / L"test_tone.wav").wstring();
    AudioSystem::LoadSound("test_tone", testTonePath);

    std::wstring bgmPath = (assetsPath / L"Sounds" / L"test.mp3").wstring();
    AudioSystem::LoadSound("bgm", bgmPath);

    // ✅ Cube entity — kendi Material'ı ile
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
    cubeAnim->RotationSpeed = { 0.0f, 1.5f, 0.0f }; // Y ekseninde dönüş

    AddEntity(cube);

    // ✅ OBJ model entity — kendi Material'ı ile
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

        // Model bob animasyonu (yukarı-aşağı salınım)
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

    // ✅ Terrain entity — heightmap arazi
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

    // ✅ Camera entity
    Entity* cameraEntity = new Entity("MainCamera", "Camera");
    auto* camTransform = cameraEntity->AddComponent<TransformComponent>();
    camTransform->Position  = { 0.0f, 12.0f, -5.0f };
    camTransform->Rotation.x = 0.101884f; // oyun ici Y tusu ile kaydedilen baslangic pitch acisi

    m_MainCamera = cameraEntity->AddComponent<CameraComponent>();
    m_MainCamera->SetProjection(1280, 720);

    AddEntity(cameraEntity);

    // ✅ Point Light — kırmızı, küpün yanında
    Entity* pointLight1 = new Entity("PointLight_Red", "Light");
    auto* pl1Transform = pointLight1->AddComponent<TransformComponent>();
    pl1Transform->Position = { -3.0f, 3.0f, 2.0f };

    auto* pl1 = pointLight1->AddComponent<LightComponent>();
    pl1->Type      = LightType::Point;
    pl1->Color     = { 1.0f, 0.3f, 0.3f };
    pl1->Intensity = 2.0f;
    pl1->Range     = 15.0f;

    // Kırmızı ışık path animasyonu — sahne etrafında gez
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

    // ✅ Point Light — mavi, modelin yanında
    Entity* pointLight2 = new Entity("PointLight_Blue", "Light");
    auto* pl2Transform = pointLight2->AddComponent<TransformComponent>();
    pl2Transform->Position = { 3.0f, 3.0f, -2.0f };

    auto* pl2 = pointLight2->AddComponent<LightComponent>();
    pl2->Type      = LightType::Point;
    pl2->Color     = { 0.3f, 0.3f, 1.0f };
    pl2->Intensity = 2.0f;
    pl2->Range     = 15.0f;

    AddEntity(pointLight2);

    // ✅ Spot Light — yukarıdan aşağıya sahne merkezine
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

    // ✅ Fizik test: düşen küp (rigidbody + collider)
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

    // ✅ Zemin collider entity (görünmez, geniş statik AABB)
    Entity* ground = new Entity("Ground", "Static");

    auto* groundTransform = ground->AddComponent<TransformComponent>();
    groundTransform->Position = { 0.0f, -2.0f, 0.0f };

    auto* groundCollider = ground->AddComponent<ColliderComponent>();
    groundCollider->HalfExtents = { 100.0f, 1.0f, 100.0f };

    auto* groundRb = ground->AddComponent<RigidbodyComponent>();
    groundRb->IsStatic = true;

    AddEntity(ground);

    // ✅ Ambient ses entity — MP3 background music loop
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
