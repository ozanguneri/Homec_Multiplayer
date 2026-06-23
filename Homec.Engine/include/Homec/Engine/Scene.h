#pragma once

#include <vector>
#include <string>
#include <unordered_map>
#include <cstdint>
#include <d3d11.h>  // ? ID3D11Device için þart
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

// ? Forward declare
namespace Homec::Renderer {
    class DX11Renderer;
}

namespace Homec::Engine
{
    class ModularCharacterComponent;
    class WeaponAttachmentComponent;
    class WeaponFlameComponent;

    struct AnimationLODSettings
    {
        bool  Enabled = true;
        float NearDistance = 55.0f;
        float MidDistance = 130.0f;
        float FarDistance = 260.0f;
        float MidUpdateInterval = 1.0f / 15.0f;
        float FarUpdateInterval = 1.0f / 6.0f;
        float MaxAccumulatedDelta = 0.25f;
    };

    class HOMEC_ENGINE_API Scene
    {
    public:
        void AddEntity(Entity* entity);
        void RemoveEntity(Entity* entity);
        void Update(float deltaTime);
        void ResolveCollisions();

        Entity* FindEntityByName(const std::string& name) const;
        std::vector<Entity*> FindEntitiesByTag(const std::string& tag) const;

        // Tum entity listesine read-only erisim (DistanceVisibilityManager icin).
        const std::vector<Entity*>& GetEntities() const { return m_Entities; }

        // Render pass'ta entity fade alpha'si icin manager pointer'i (opsiyonel).
        // null ise eski davranis (her entity full visible).
        void SetVisibilityManager(class DistanceVisibilityManager* mgr) { m_VisibilityMgr = mgr; }

        // ? DOÐRU DRAW ÝMZASI (world matrix RenderComponent içinde hesaplanýyor)
        void Draw(Homec::Renderer::DX11Renderer& renderer,
            const DirectX::XMMATRIX& view,
            const DirectX::XMMATRIX& proj);
        void DrawMoveTargetIndicator(Homec::Renderer::DX11Renderer& renderer,
            const DirectX::XMMATRIX& viewProj,
            bool manageBatch = true);

        // Tum entity'leri temizle (harita degisimi icin)
        void Clear();

        // Kamera ayarla (MapManager tarafindan kullanilir)
        void SetMainCamera(CameraComponent* cam);

        // Viewport boyutunu set et (click-to-move ray casting icin)
        void SetViewportSize(int w, int h);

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

        // Mouse oyun UI uzerindeyken edge camera rotation'u engelle
        void SetUIBlocking(bool b) { m_UIBlocking = b; }

        // Sol click ile secili hedef varken mouse altindaki noktaya yurume
        void SetLeftHoldClickMoveActive(bool active) { m_LeftHoldClickMoveActive = active; }

        // Combat / scripted movement drives the player animation this frame.
        void SetExternalPlayerAnimationActive(bool active) { m_ExternalPlayerAnimationActive = active; }

        // Placement tool acikken de admin top-down kamera gezinmesine izin ver
        void SetAdminNavigationOverride(bool b) { m_AdminNavigationOverride = b; }

        // Kamera ayarlama moduna sadece bazi durumlarda (örn: admin panel'de) izin ver
        void SetAllowCameraEdit(bool allow) { m_AllowCameraEdit = allow; }

        // Debug collision visualization
        void SetDebugColliders(bool b) { m_DebugColliders = b; }
        bool GetDebugColliders() const  { return m_DebugColliders; }
        void ToggleDebugColliders()     { m_DebugColliders = !m_DebugColliders; }
        CollisionManager& GetCollisionManager() { return m_CollisionManager; }

        // ---- Graphics settings (driven by SettingsManager) ----
        void SetShadowMapSize(int size) { m_ShadowMapSizeSetting = size; }
        void SetViewDistance(float dist) { m_ViewDistance = dist; }
        void SetGrassDensityMultiplier(float mul) { m_GrassDensityMul = mul; }
        void SetRenderScale(float scale) { m_RenderScale = scale; }
        void SetLODBias(float bias) { m_LODBias = bias; }
        void SetMaxVisiblePlayers(int max) { m_MaxVisiblePlayers = max; }
        void SetAnimationLODSettings(const AnimationLODSettings& settings);

        int   GetShadowMapSize() const { return m_ShadowMapSizeSetting; }
        float GetViewDistance() const { return m_ViewDistance; }
        float GetGrassDensityMultiplier() const { return m_GrassDensityMul; }
        float GetRenderScale() const { return m_RenderScale; }
        float GetLODBias() const { return m_LODBias; }
        int   GetMaxVisiblePlayers() const { return m_MaxVisiblePlayers; }
        const AnimationLODSettings& GetAnimationLODSettings() const { return m_AnimationLODSettings; }

    private:
        void DrawDebugColliders(Homec::Renderer::DX11Renderer& renderer,
                                const DirectX::XMMATRIX& viewProj);
        void DrawDebugHorseModels(Homec::Renderer::DX11Renderer& renderer,
                                  const DirectX::XMMATRIX& viewProj);
        void DrawWeaponAttachments(Homec::Renderer::DX11Renderer& renderer,
                                   const DirectX::XMMATRIX& view,
                                   const DirectX::XMMATRIX& proj,
                                   bool hidePlayerInTopDown);
        void DrawWeaponAttachmentDebug(Homec::Renderer::DX11Renderer& renderer,
                                       const DirectX::XMMATRIX& viewProj,
                                       bool hidePlayerInTopDown);
        void DrawWeaponEffects(Homec::Renderer::DX11Renderer& renderer,
                              const DirectX::XMMATRIX& view,
                              const DirectX::XMMATRIX& proj,
                              bool hidePlayerInTopDown);
        void SetClickMoveTarget(const DirectX::XMFLOAT3& target);
        bool TrySetClickMoveTargetFromMouse(const DirectX::XMFLOAT3& fallbackPlanePos);
        void InvalidateEntityCache();
        void InvalidateRenderCache();
        void RebuildRenderCache();
        const std::vector<int>& QueryRenderEntries(const DirectX::XMFLOAT3& center,
                                                   float radius,
                                                   bool includeDynamic);
        static uint64_t RenderCellKey(int cellX, int cellZ);
        static bool IsRenderCacheDynamicEntity(Entity* entity, RenderComponent* renderable);
        static bool IsRenderCacheAlwaysVisible(RenderComponent* renderable);

        struct RenderCacheEntry
        {
            Entity* EntityPtr = nullptr;
            RenderComponent* Renderable = nullptr;
            TransformComponent* Transform = nullptr;
            ModularCharacterComponent* Modular = nullptr;
            WeaponAttachmentComponent* WeaponAttachment = nullptr;
            WeaponFlameComponent* WeaponFlame = nullptr;
            DirectX::XMFLOAT3 Center = { 0.0f, 0.0f, 0.0f };
            float RadiusXZ = 0.0f;
            bool Dynamic = false;
            bool AlwaysVisible = false;
            float AnimationAccumulatedDelta = 0.0f;
            bool AnimationLODPrimed = false;
        };

        struct RenderGridCell
        {
            std::vector<int> Entries;
        };

        struct LightCacheEntry
        {
            LightComponent* Light = nullptr;
            TransformComponent* Transform = nullptr;
        };

        std::vector<Entity*> m_Entities;
        std::vector<RenderCacheEntry> m_RenderCacheEntries;
        std::vector<int> m_RenderDynamicEntries;
        std::vector<int> m_RenderAlwaysEntries;
        std::unordered_map<uint64_t, RenderGridCell> m_RenderGrid;
        std::vector<int> m_RenderQueryScratch;
        std::vector<uint32_t> m_RenderQueryMarks;
        uint32_t m_RenderQueryGeneration = 1;
        bool m_RenderCacheDirty = true;
        float m_RenderCacheRefreshAccum = 0.0f;
        static constexpr float RENDER_GRID_CELL_SIZE = 80.0f;
        AnimationLODSettings m_AnimationLODSettings{};
        float m_LastFrameDeltaTime = 0.0f;
        class DistanceVisibilityManager* m_VisibilityMgr = nullptr;
        CameraComponent* m_MainCamera = nullptr;
        CollisionManager m_CollisionManager;
        float m_RunBobTime = 0.0f;
        bool  m_DebugColliders = false;
        bool  m_ExternalPlayerAnimationActive = false;

        // Cached entity pointers (avoid O(n) search every frame)
        Entity* m_CachedPlayer  = nullptr;
        Entity* m_CachedTerrain = nullptr;
        std::vector<LightCacheEntry> m_LightCacheEntries;
        bool    m_EntityCacheDirty = true;
        DirectX::XMFLOAT3 m_ShadowAnchorPos = { 0.0f, 0.0f, 0.0f };
        bool    m_ShadowAnchorInitialized = false;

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

        // Fog verileri (varsayýlan kapalý — FogEnd=0 sis devre dýþý býrakýr)
        float m_FogStart = 0.0f;
        float m_FogEnd   = 0.0f;
        DirectX::XMFLOAT3 m_FogColor = { 0.6f, 0.75f, 0.9f };

        // Konsol durumu
        bool m_ConsoleBlocking = false;

        // Editor durumu
        bool m_EditorBlocking = false;
        bool m_UIBlocking = false;
        bool m_LeftHoldClickMoveActive = false;
        bool m_AdminNavigationOverride = false;

        // Click-to-move
        DirectX::XMFLOAT3 m_MoveTarget    = { 0.0f, 0.0f, 0.0f };
        bool               m_HasMoveTarget = false;
        int                m_MoveBlockedFrames = 0;
        DirectX::XMFLOAT3 m_MoveTargetIndicatorPos = { 0.0f, 0.0f, 0.0f };
        float              m_MoveTargetIndicatorAlpha = 0.0f;
        float              m_MoveTargetIndicatorAge = 0.0f;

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
        // Lateral (sag/sol) kamera offseti: kamerayi karakterin saginda/solunda
        // konumlandirmak icin yaw'a dik (right) vektoru yonunde kaydirma.
        float m_CamLateralOffset = 0.0f;
        // K Edit Mode'da scroll ile uzaklastirilan en buyuk mesafe. K kapaninca
        // o anki m_OrbitDist'e kilitlenir; oyun ici scroll bu degeri asamaz.
        float m_CamMaxOrbitDist = 30.0f;

        // Smoothed camera target Y position for bump dampening
        float m_SmoothedCamY = -10000.0f;

        // ---- Mount (horse) kamera profili ----
        // At binince kamera otomatik geri/yukari kayar. Inince eski profile
        // donulur. Tunable runtime; varsayilanlar tipik MMO mount feel'ine yakin.
        bool  m_MountCameraActive          = false;     // her frame Update tarafindan set edilir
        float m_MountCamOrbitDist          = 9.0f;      // at govdesi cerceveye sigsin
        float m_MountCamLookAtHeight       = 2.4f;      // bicicinin omuz seviyesi
        float m_MountCamHeightRatio        = 0.55f;     // biraz daha yukaridan
        // Eski profili sakla, atttan inince geri yukle.
        float m_PreMountOrbitDist          = -1.0f;
        float m_PreMountLookAtHeight       = 0.0f;
        float m_PreMountHeightRatio        = 0.0f;
        float m_PreMountCamMaxOrbitDist    = 0.0f;
        bool  m_PreMountSaved              = false;

        // ---- Horse locomotion polish (procedural body bobbing + anim sync) ----
        // Visual-only: gameplay/collision pozisyonu degismez. Tunable runtime
        // via the public Get/Set accessors below (also exposed to debug UI).
        // DEFAULT: Procedural bobbing/forward-lean/camera bob KAPALI. Once
        // stride-matching dogru olsun; sonra cok minimal seviyede acilabilir.
        bool  m_HorseBobEnabled            = false;
        bool  m_HorseCameraBobEnabled      = false;
        bool  m_HorseRiderBobEnabled       = false;
        float m_HorseRunFrequency          = 8.0f;
        float m_HorseVerticalBobAmplitude  = 0.010f;   // azaltildi (0.035 -> 0.010)
        float m_HorsePitchBobDegrees       = 0.4f;     // azaltildi (1.2 -> 0.4)
        float m_HorseRollBobDegrees        = 0.2f;     // azaltildi (0.6 -> 0.2)
        float m_HorseRiderBobAmplitude     = 0.008f;   // azaltildi
        float m_HorseCameraBobAmplitude    = 0.005f;   // azaltildi
        float m_HorseAnimSpeedMultiplier   = 1.0f;
        float m_HorseMaxRunSpeed           = 20.0f;

        // ---- Speed -> Animation state machine thresholds (m/s) ----
        //   speed < HorseIdleSpeedThreshold      -> "idle"
        //   speed < HorseWalkSpeedThreshold      -> "walk"
        //   speed < HorseRunSpeedThreshold       -> "trot" (varsa) / "run"
        //   speed >= HorseRunSpeedThreshold      -> "run" / "gallop"
        float m_HorseIdleSpeedThreshold    = 0.1f;
        float m_HorseWalkSpeedThreshold    = 2.0f;
        float m_HorseRunSpeedThreshold     = 4.5f;

        // Geriye uyumluluk: eski clip-band mod walk/run aralik snirlari.
        // Yeni stride-matching mod default; bu degerler kapatildiginda fallback.
        float m_HorseWalkSpeed             = 4.5f;
        float m_HorseRunSpeed              = 20.0f;
        float m_HorseWalkAnimRateMin       = 0.75f;
        float m_HorseWalkAnimRateMax       = 1.35f;
        float m_HorseRunAnimRateMin        = 0.75f;
        float m_HorseRunAnimRateMax        = 1.45f;

        // ---- Stride matching (asýl çözüm) ----
        // strideSpeed = strideLength / cycleDuration
        // animRate    = currentSpeed / strideSpeed (clamp [Min, Max])
        // Bu sayede ayaklar dunya hizina senkron — buz pateni kaybolur.
        bool  m_HorseStrideMatchEnabled    = true;
        float m_HorseRunStrideLength       = 4.0f;   // metre / dongu
        float m_HorseRunCycleDuration      = 0.8f;   // saniye / dongu (native)
        float m_HorseWalkStrideLength      = 1.4f;
        float m_HorseWalkCycleDuration     = 1.0f;

        // Eski stride-based mod (tek referans hiz) — geriye uyumluluk.
        float m_HorseStrideReferenceSpeed  = 12.0f;
        float m_HorseMinRunPlayback        = 0.55f;
        float m_HorseMaxRunPlayback        = 1.6f;
        bool  m_HorseUseStrideRate         = false;
        // Forward lean: at koþtukca gövdenin one egilmesi (derece). Default 0
        // (kapali). Acmak isterseniz minimal degerle (1-2) baslayin.
        float m_HorseForwardLeanDegrees    = 0.0f;

        // ---- Locomotion mode ----
        // InPlace: animasyon root translation IGNORE edilir, dunya hareketi
        //          movement sistemine birakilir. (Default — onerilen.)
        // RootMotion: animasyon root delta'si dunya hareketine uygulanir.
        //          Su an Model katmaninda root motion extraction yok; flag
        //          gelecek implementasyon icin saklaniyor.
        enum class HorseLocomotionMode { InPlace, RootMotion };
        HorseLocomotionMode m_HorseLocomotionMode = HorseLocomotionMode::InPlace;
        bool  m_HorseUseAnimationRootMotion = false;

        // ---- Terrain alignment (yumusak) ----
        // Atin pitch/roll degerleri terrain normaline yumusak yaklasir.
        // Su an terrain normal'i polish bloguna baglanmadi — flag + limitler
        // hazir; SmoothAlignToTerrain implement edilince devreye girer.
        bool  m_HorseTerrainAlignEnabled   = false;
        float m_HorseMaxTerrainPitchDeg    = 10.0f;
        float m_HorseMaxTerrainRollDeg     = 8.0f;
        float m_HorseTerrainAlignSlerpRate = 6.0f;
        float m_HorseAlignedPitch          = 0.0f;   // smoothed
        float m_HorseAlignedRoll           = 0.0f;   // smoothed

        // ---- Debug ----
        bool  m_HorseDebugLogEnabled       = false;
        float m_HorseDebugLogAccum         = 0.0f;
        // Son hesaplamadan ozet — debug UI/log icin.
        float m_HorseDbgCurrentSpeed       = 0.0f;
        float m_HorseDbgPlaybackRate       = 1.0f;
        float m_HorseDbgAnimTimeNorm       = 0.0f;
        std::string m_HorseDbgSelectedAnim;
        DirectX::XMFLOAT3 m_HorseDbgRootPos = { 0.0f, 0.0f, 0.0f };
        float m_HorseDbgVisualOffset       = 0.0f;
        float m_HorseDbgTerrainHeight      = 0.0f;

        float m_HorseRunPhase              = 0.0f;
        float m_HorseSpeedSmoothed         = 0.0f;
        DirectX::XMFLOAT3 m_HorseLastPos   = { 0.0f, 0.0f, 0.0f };
        bool  m_HorseLastPosValid          = false;
        float m_HorseCamBobOffset          = 0.0f;

    public:
        // Horse locomotion debug accessors (ImGui panel veya konsol komutlari
        // tarafindan kullanilir).
        bool  GetHorseBobEnabled() const { return m_HorseBobEnabled; }
        void  SetHorseBobEnabled(bool e) { m_HorseBobEnabled = e; }
        float GetHorseRunFrequency() const { return m_HorseRunFrequency; }
        void  SetHorseRunFrequency(float v) { m_HorseRunFrequency = v; }
        float GetHorseVerticalBobAmplitude() const { return m_HorseVerticalBobAmplitude; }
        void  SetHorseVerticalBobAmplitude(float v) { m_HorseVerticalBobAmplitude = v; }
        float GetHorsePitchBobDegrees() const { return m_HorsePitchBobDegrees; }
        void  SetHorsePitchBobDegrees(float v) { m_HorsePitchBobDegrees = v; }
        float GetHorseRollBobDegrees() const { return m_HorseRollBobDegrees; }
        void  SetHorseRollBobDegrees(float v) { m_HorseRollBobDegrees = v; }
        float GetHorseAnimationSpeedMultiplier() const { return m_HorseAnimSpeedMultiplier; }
        void  SetHorseAnimationSpeedMultiplier(float v) { m_HorseAnimSpeedMultiplier = v; }
        float GetHorseStrideReferenceSpeed() const { return m_HorseStrideReferenceSpeed; }
        void  SetHorseStrideReferenceSpeed(float v) { m_HorseStrideReferenceSpeed = (v > 0.1f) ? v : 0.1f; }
        bool  GetHorseUseStrideRate() const { return m_HorseUseStrideRate; }
        void  SetHorseUseStrideRate(bool v) { m_HorseUseStrideRate = v; }
        float GetHorseIdleSpeedThreshold() const { return m_HorseIdleSpeedThreshold; }
        void  SetHorseIdleSpeedThreshold(float v) { m_HorseIdleSpeedThreshold = v; }
        float GetHorseWalkSpeed() const { return m_HorseWalkSpeed; }
        void  SetHorseWalkSpeed(float v) { m_HorseWalkSpeed = v; }
        float GetHorseRunSpeed() const { return m_HorseRunSpeed; }
        void  SetHorseRunSpeed(float v) { m_HorseRunSpeed = v; }
        float GetHorseWalkAnimRateMin() const { return m_HorseWalkAnimRateMin; }
        void  SetHorseWalkAnimRateMin(float v) { m_HorseWalkAnimRateMin = v; }
        float GetHorseWalkAnimRateMax() const { return m_HorseWalkAnimRateMax; }
        void  SetHorseWalkAnimRateMax(float v) { m_HorseWalkAnimRateMax = v; }
        float GetHorseRunAnimRateMin() const { return m_HorseRunAnimRateMin; }
        void  SetHorseRunAnimRateMin(float v) { m_HorseRunAnimRateMin = v; }
        float GetHorseRunAnimRateMax() const { return m_HorseRunAnimRateMax; }
        void  SetHorseRunAnimRateMax(float v) { m_HorseRunAnimRateMax = v; }
        float GetHorseForwardLeanDegrees() const { return m_HorseForwardLeanDegrees; }
        void  SetHorseForwardLeanDegrees(float v) { m_HorseForwardLeanDegrees = v; }

        // Procedural bobbing master switches (default kapali).
        bool  GetHorseProceduralBobbingEnabled() const { return m_HorseBobEnabled; }
        void  SetHorseProceduralBobbingEnabled(bool v) { m_HorseBobEnabled = v; }
        bool  GetHorseCameraBobEnabled() const { return m_HorseCameraBobEnabled; }
        void  SetHorseCameraBobEnabled(bool v) { m_HorseCameraBobEnabled = v; }
        bool  GetHorseRiderBobEnabled() const { return m_HorseRiderBobEnabled; }
        void  SetHorseRiderBobEnabled(bool v) { m_HorseRiderBobEnabled = v; }

        // Speed -> animation state machine thresholds.
        float GetHorseWalkSpeedThreshold() const { return m_HorseWalkSpeedThreshold; }
        void  SetHorseWalkSpeedThreshold(float v) { m_HorseWalkSpeedThreshold = v; }
        float GetHorseRunSpeedThreshold() const { return m_HorseRunSpeedThreshold; }
        void  SetHorseRunSpeedThreshold(float v) { m_HorseRunSpeedThreshold = v; }

        // Stride matching tunables.
        bool  GetHorseStrideMatchEnabled() const { return m_HorseStrideMatchEnabled; }
        void  SetHorseStrideMatchEnabled(bool v) { m_HorseStrideMatchEnabled = v; }
        float GetHorseRunStrideLength() const { return m_HorseRunStrideLength; }
        void  SetHorseRunStrideLength(float v) { m_HorseRunStrideLength = (v > 0.01f) ? v : 0.01f; }
        float GetHorseRunCycleDuration() const { return m_HorseRunCycleDuration; }
        void  SetHorseRunCycleDuration(float v) { m_HorseRunCycleDuration = (v > 0.01f) ? v : 0.01f; }
        float GetHorseWalkStrideLength() const { return m_HorseWalkStrideLength; }
        void  SetHorseWalkStrideLength(float v) { m_HorseWalkStrideLength = (v > 0.01f) ? v : 0.01f; }
        float GetHorseWalkCycleDuration() const { return m_HorseWalkCycleDuration; }
        void  SetHorseWalkCycleDuration(float v) { m_HorseWalkCycleDuration = (v > 0.01f) ? v : 0.01f; }

        // Locomotion mode + root motion.
        bool  GetHorseUseAnimationRootMotion() const { return m_HorseUseAnimationRootMotion; }
        void  SetHorseUseAnimationRootMotion(bool v) { m_HorseUseAnimationRootMotion = v; }
        bool  IsHorseInPlaceMode() const { return m_HorseLocomotionMode == HorseLocomotionMode::InPlace; }
        void  SetHorseInPlaceMode(bool v) { m_HorseLocomotionMode = v ? HorseLocomotionMode::InPlace : HorseLocomotionMode::RootMotion; }

        // Terrain alignment.
        bool  GetHorseTerrainAlignEnabled() const { return m_HorseTerrainAlignEnabled; }
        void  SetHorseTerrainAlignEnabled(bool v) { m_HorseTerrainAlignEnabled = v; }
        float GetHorseMaxTerrainPitchDeg() const { return m_HorseMaxTerrainPitchDeg; }
        void  SetHorseMaxTerrainPitchDeg(float v) { m_HorseMaxTerrainPitchDeg = v; }
        float GetHorseMaxTerrainRollDeg() const { return m_HorseMaxTerrainRollDeg; }
        void  SetHorseMaxTerrainRollDeg(float v) { m_HorseMaxTerrainRollDeg = v; }

        // Debug.
        bool  GetHorseDebugLogEnabled() const { return m_HorseDebugLogEnabled; }
        void  SetHorseDebugLogEnabled(bool v) { m_HorseDebugLogEnabled = v; }
        float GetHorseDebugCurrentSpeed() const { return m_HorseDbgCurrentSpeed; }
        float GetHorseDebugPlaybackRate() const { return m_HorseDbgPlaybackRate; }
        const std::string& GetHorseDebugSelectedAnim() const { return m_HorseDbgSelectedAnim; }
        const DirectX::XMFLOAT3& GetHorseDebugRootPos() const { return m_HorseDbgRootPos; }
        float GetHorseDebugTerrainHeight() const { return m_HorseDbgTerrainHeight; }
        float GetHorseDebugVisualOffset() const { return m_HorseDbgVisualOffset; }

        // Mount kamera tunables
        float GetMountCamOrbitDist() const { return m_MountCamOrbitDist; }
        void  SetMountCamOrbitDist(float v) { m_MountCamOrbitDist = v; }
        float GetMountCamLookAtHeight() const { return m_MountCamLookAtHeight; }
        void  SetMountCamLookAtHeight(float v) { m_MountCamLookAtHeight = v; }
        float GetMountCamHeightRatio() const { return m_MountCamHeightRatio; }
        void  SetMountCamHeightRatio(float v) { m_MountCamHeightRatio = v; }
    private:

        // Debug: 1 sn'de bir gameplay state telemetry (deltaTime, hiz, kamera, viewport)
        float m_DebugLogAccum = 0.0f;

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
