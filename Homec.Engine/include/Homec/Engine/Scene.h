#pragma once

#include <vector>
#include <string>
#include <d3d11.h>  // ✅ ID3D11Device için şart
#include <DirectXMath.h>

#include "Entity.h"
#include "TransformComponent.h"
#include "RenderComponent.h"
#include "CameraComponent.h"
#include "LightComponent.h"
#include "ColliderComponent.h"
#include "RigidbodyComponent.h"
#include "AnimationComponent.h"
#include "AudioComponent.h"
#include "AudioSystem.h"
#include "CollisionManager.h"
#include "PlayerController.h"

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

// ✅ Forward declare
namespace Homec::Renderer {
    class DX11Renderer;
}

namespace Homec::Engine
{
    class HOMEC_ENGINE_API Scene
    {
    public:
        void AddEntity(Entity* entity);
        void RemoveEntity(Entity* entity);
        void Update(float deltaTime);
        void ResolveCollisions();

        Entity* FindEntityByName(const std::string& name) const;
        std::vector<Entity*> FindEntitiesByTag(const std::string& tag) const;

        // ✅ DOĞRU DRAW İMZASI (world matrix RenderComponent içinde hesaplanıyor)
        void Draw(Homec::Renderer::DX11Renderer& renderer,
            const DirectX::XMMATRIX& view,
            const DirectX::XMMATRIX& proj);

        // Tum entity'leri temizle (harita degisimi icin)
        void Clear();

        // Kamera ayarla (MapManager tarafindan kullanilir)
        void SetMainCamera(CameraComponent* cam) { m_MainCamera = cam; }

        // Viewport boyutunu set et (click-to-move ray casting icin)
        void SetViewportSize(int w, int h) { m_ViewportW = w; m_ViewportH = h; }

        // DEFAULT SCENE LOADING (geriye uyumluluk)
        void LoadDefaultScene(ID3D11Device* device, ID3D11DeviceContext* context);

        CameraComponent* GetMainCamera();

        // Harita lighting ayarlari (MapManager tarafindan set edilir)
        void SetAmbientColor(const DirectX::XMFLOAT3& c)  { m_AmbientColor = { c.x, c.y, c.z, 1.0f }; }
        void SetDirLightDir(const DirectX::XMFLOAT3& d)   { m_DirLightDir = { d.x, d.y, d.z, 0.0f }; }
        void SetDirLightColor(const DirectX::XMFLOAT3& c) { m_DirLightColor = { c.x, c.y, c.z, 1.0f }; }

        // Weather / gokyuzu ayarlari (MapManager tarafindan set edilir)
        void SetSkyZenithColor(const DirectX::XMFLOAT3& c)  { m_SkyZenithColor = { c.x, c.y, c.z, 1.0f }; }
        void SetSkyHorizonColor(const DirectX::XMFLOAT3& c) { m_SkyHorizonColor = { c.x, c.y, c.z, 1.0f }; }
        void SetSunColor(const DirectX::XMFLOAT3& c, float intensity = 1.0f) { m_SunColor = { c.x, c.y, c.z, intensity }; }
        void SetSunSize(float s)           { m_SunSize = s; }
        void SetCloudDensity(float d)      { m_CloudDensity = d; }
        void SetCloudSpeed(float s)        { m_CloudSpeed = s; }
        void SetCloudScale(float s)        { m_CloudScale = s; }
        void SetCloudColor(const DirectX::XMFLOAT3& c) { m_CloudColor = c; }

        // Fog ayarlari
        void SetFogStart(float s)  { m_FogStart = s; }
        void SetFogEnd(float e)    { m_FogEnd = e; }
        void SetFogColor(const DirectX::XMFLOAT3& c) { m_FogColor = c; }

        // Konsol acikken oyuncu hareketini engelle
        void SetConsoleBlocking(bool b) { m_ConsoleBlocking = b; }

        // Editor acikken kamera edge-scroll ve zoom'u engelle
        void SetEditorBlocking(bool b) { m_EditorBlocking = b; }

        // Kamera ayarlama moduna sadece bazi durumlarda (örn: admin panel'de) izin ver
        void SetAllowCameraEdit(bool allow) { m_AllowCameraEdit = allow; }

        // Debug collision visualization
        void SetDebugColliders(bool b) { m_DebugColliders = b; }
        bool GetDebugColliders() const  { return m_DebugColliders; }
        void ToggleDebugColliders()     { m_DebugColliders = !m_DebugColliders; }

        // ---- Graphics settings (driven by SettingsManager) ----
        void SetShadowMapSize(int size) { m_ShadowMapSizeSetting = size; }
        void SetViewDistance(float dist) { m_ViewDistance = dist; }
        void SetGrassDensityMultiplier(float mul) { m_GrassDensityMul = mul; }
        void SetRenderScale(float scale) { m_RenderScale = scale; }
        void SetLODBias(float bias) { m_LODBias = bias; }
        void SetMaxVisiblePlayers(int max) { m_MaxVisiblePlayers = max; }

        int   GetShadowMapSize() const { return m_ShadowMapSizeSetting; }
        float GetViewDistance() const { return m_ViewDistance; }
        float GetGrassDensityMultiplier() const { return m_GrassDensityMul; }
        float GetRenderScale() const { return m_RenderScale; }
        float GetLODBias() const { return m_LODBias; }
        int   GetMaxVisiblePlayers() const { return m_MaxVisiblePlayers; }

    private:
        void DrawDebugColliders(Homec::Renderer::DX11Renderer& renderer,
                                const DirectX::XMMATRIX& viewProj);
        void InvalidateEntityCache();

        std::vector<Entity*> m_Entities;
        CameraComponent* m_MainCamera = nullptr;
        CollisionManager m_CollisionManager;
        float m_RunBobTime = 0.0f;
        bool  m_DebugColliders = false;

        // Cached entity pointers (avoid O(n) search every frame)
        Entity* m_CachedPlayer  = nullptr;
        Entity* m_CachedTerrain = nullptr;
        bool    m_EntityCacheDirty = true;

        // Tick-based physics: throttle ResolveAll to fixed rate
        float m_PhysicsAccumulator = 0.0f;
        static constexpr float PHYSICS_TICK_INTERVAL = 1.0f / 20.0f; // 20 TPS

        // Distance culling: skip Update() for entities beyond this range (squared).
        // Sized to comfortably cover the MMO-style view distance (300-600m)
        // so AI/animations keep ticking on entities the player can still see.
        static constexpr float UPDATE_CULL_DISTANCE_SQ = 400.0f * 400.0f;

        // Harita lighting verileri (varsayilan degerler)
        DirectX::XMFLOAT4 m_AmbientColor  = { 0.25f, 0.25f, 0.3f, 1.0f };
        DirectX::XMFLOAT4 m_DirLightDir   = { -0.5f, -1.0f, 0.5f, 0.0f };
        DirectX::XMFLOAT4 m_DirLightColor = { 1.0f, 0.95f, 0.9f, 1.0f };

        // Weather / gokyuzu verileri
        DirectX::XMFLOAT4 m_SkyZenithColor  = { 0.15f, 0.3f, 0.8f, 1.0f };
        DirectX::XMFLOAT4 m_SkyHorizonColor = { 0.6f, 0.75f, 0.9f, 1.0f };
        DirectX::XMFLOAT4 m_SunColor        = { 1.0f, 0.95f, 0.85f, 1.5f };
        float m_SunSize      = 0.05f;
        float m_CloudDensity = 0.4f;
        float m_CloudSpeed   = 0.02f;
        float m_CloudScale   = 3.0f;
        DirectX::XMFLOAT3 m_CloudColor = { 1.0f, 1.0f, 1.0f };
        float m_TotalTime = 0.0f;

        // Fog verileri (varsayılan kapalı — FogEnd=0 sis devre dışı bırakır)
        float m_FogStart = 0.0f;
        float m_FogEnd   = 0.0f;
        DirectX::XMFLOAT3 m_FogColor = { 0.6f, 0.75f, 0.9f };

        // Konsol durumu
        bool m_ConsoleBlocking = false;

        // Editor durumu
        bool m_EditorBlocking = false;

        // Click-to-move
        DirectX::XMFLOAT3 m_MoveTarget    = { 0.0f, 0.0f, 0.0f };
        bool               m_HasMoveTarget = false;
        int                m_MoveBlockedFrames = 0;

        // Sag tus durumu
        bool m_RightWasDown  = false;
        int  m_RightDragDist = 0;
        bool m_YWasDown      = false;

        // Viewport (ray casting icin)
        int m_ViewportW = 0;
        int m_ViewportH = 0;

        // Camera orbit mesafesi (scroll ile degisir)
        float m_OrbitDist = 30.0f;

        // Editable camera properties
        bool  m_AllowCameraEdit = false;
        bool  m_CameraAdjustMode = false;
        bool  m_CamKeyWasDown = false;
        float m_CamLookAtHeight = 2.78955f;
        float m_CamHeightRatio = 0.445567f;

        // Smoothed camera target Y position for bump dampening
        float m_SmoothedCamY = -10000.0f;

        void SaveCameraConfig();
        void LoadCameraConfig();

        // ---- Graphics settings (driven by SettingsManager) ----
        int   m_ShadowMapSizeSetting = 2048;
        float m_ViewDistance = 300.0f;
        float m_GrassDensityMul = 1.0f;
        float m_RenderScale = 1.0f;
        float m_LODBias = 0.0f;
        int   m_MaxVisiblePlayers = 50;
    };
}
