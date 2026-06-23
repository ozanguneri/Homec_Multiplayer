#pragma once

#include <string>
#include <vector>
#include <DirectXMath.h>
#include <Homec/Engine/SelectionCircle.h>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace Homec::Renderer { class DX11Renderer; class Terrain; class Model; }

namespace Homec::Engine
{
    class Scene;
    class Entity;
    class CameraComponent;
    class UISystem;
    struct CharacterInfo;

    // Hover highlight settings (exposed for tuning)
    struct HoverSettings
    {
        DirectX::XMFLOAT3 HighlightColor = { 1.0f, 0.85f, 0.4f }; // warm gold
        float EffectIntensity  = 1.0f;
        float LerpSpeed        = 8.0f;
        float MaxScaleBoost    = 0.02f;  // 1.02x
        bool  EnableBeam       = true;
        bool  EnableCircle     = true;

        // Ground circle
        float CircleRadius     = 3.5f;   // world units (wide for visibility)
        float CirclePulseSpeed = 3.0f;   // breathing animation speed
        float CirclePulseAmp   = 0.06f;  // breathing scale amplitude
        float CircleRotSpeed   = 1.5f;   // rotating glow speed (rad/s)
        int   CircleGlowLayers = 20;     // number of concentric outline layers for ring glow
        int   CircleRingCount  = 4;      // number of crisp outline rings

        // Light beam (volumetric cone)
        float BeamHeight       = 14.0f;  // world units above character
        float BeamTopRadius    = 3.0f;   // world-space radius at top (wide source)
        float BeamBottomRadius = 1.2f;   // world-space radius at bottom (narrows toward character)
        int   BeamSliceCount   = 48;     // number of strips/slices for smooth cone
        float BeamPulseSpeed   = 2.5f;   // overall pulse speed
        float BeamShimmerSpeed = 5.0f;   // per-slice shimmer speed
        float BeamShimmerAmp   = 0.15f;  // shimmer intensity amplitude
    };

    // Bir karakter slotu: 3D pozisyon, entity ve model
    struct CharSlot
    {
        int   Index    = 0;
        DirectX::XMFLOAT3 Position = { 0.f, 0.f, 0.f };
        float Rotation = 0.0f;
        float Scale    = 0.02f;
        Entity* SlotEntity = nullptr;
        Homec::Renderer::Model* SlotModel = nullptr;
        float HoverAmount = 0.0f;  // 0=not hovered, 1=fully hovered (smooth lerp)
    };

    // Admin panelden ayarlanabilir kamera noktasi
    struct CameraSpot
    {
        DirectX::XMFLOAT3 Position = { 0.f, 65.f, -18.f };
        DirectX::XMFLOAT3 LookAt   = { 0.f, 55.f, 0.f };
    };

    // Kamera varsayilan ve focus parametreleri
    struct CharSelectCameraConfig
    {
        DirectX::XMFLOAT3 DefaultPos    = { 0.f, 65.f, -18.f };
        DirectX::XMFLOAT3 DefaultLookAt = { 0.f, 55.f, 0.f };
        float FocusDistance = 4.0f;
        float FocusHeight  = 1.5f;
        float LerpSpeed    = 3.0f;
    };

    class HOMEC_ENGINE_API CharSelectScene
    {
    public:
        CharSelectScene() = default;
        ~CharSelectScene();

        // Sahneyi baslat: terrain yukle, slot pozisyonlarini oku
        bool Initialize(Homec::Renderer::DX11Renderer* renderer,
                        int viewportW, int viewportH,
                        const std::string& mapName = "CharSelect");
        void Shutdown();

        // Karakter listesini guncelle — slot entity'lerini olustur/yenile
        void SetCharacters(const std::vector<CharacterInfo>& characters);

        // Her frame: kamera gecisi, animasyon guncelleme
        void Update(float deltaTime);

        // Sahneyi ciz (3D)
        void Draw();

        // Slot'a tiklanip tiklanmadigini kontrol et, tiklanan slot index doner (-1 = yok)
        int  HitTestSlot(int mouseX, int mouseY) const;

        // Kamerayi bir slota odakla (smooth lerp)
        void FocusOnSlot(int slotIndex);

        // Kamerayi varsayilan genis aciya dondur
        void ResetCamera();

        // Kamerayi ayarlanabilir kamera noktasina odakla (0-2)
        void FocusOnCameraSpot(int spotIndex);
        int  GetCameraSpotCount() const { return (int)m_CameraSpots.size(); }
        const CameraSpot& GetCameraSpot(int i) const { return m_CameraSpots[i]; }

        // Tum slotlara preview hunter modeli yerlestir (admin goruntuleme)
        void SpawnPreviewModels();

        // Admin modu: slot pozisyonlarini duzenle
        bool IsAdminMode() const { return m_AdminMode; }
        void SetAdminMode(bool enabled) { m_AdminMode = enabled; }
        void AdminMoveSlot(int slotIndex, const DirectX::XMFLOAT3& newPos);
        void AdminSaveSlots();

        // Scene erisimleri
        Scene* GetScene() const { return m_Scene; }
        int    GetSlotCount() const { return (int)m_Slots.size(); }
        const CharSlot& GetSlot(int i) const { return m_Slots[i]; }
        const std::string& GetMapName() const { return m_MapName; }

        // Hover highlight system
        void UpdateHover(int mouseX, int mouseY, float deltaTime);
        int  GetHoveredSlot() const { return m_HoveredSlot; }
        HoverSettings& GetHoverSettings() { return m_HoverSettings; }

        // Admin UI ciz (D2D overlay)
        void DrawAdminUI(Homec::Renderer::DX11Renderer* renderer, UISystem* ui);

    private:
        bool LoadMapJson(const std::string& mapDir);
        bool LoadSlotJson(const std::string& mapDir);
        void BuildScene();
        void LoadVegetation();
        void SpawnCharacterAtSlot(int slotIndex, const CharacterInfo& info);
        void ClearSlotEntities();
        void DrawHoverEffects();  // D2D overlay: ground circle + light beam

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        Scene*  m_Scene       = nullptr;
        Entity* m_CameraEntity = nullptr;
        CameraComponent* m_Camera = nullptr;
        Entity* m_TerrainEntity = nullptr;
        Homec::Renderer::Terrain* m_Terrain = nullptr;

        std::vector<CharSlot> m_Slots;
        CharSelectCameraConfig m_CamConfig;
        std::string           m_MapDir;
        std::string           m_AssetsPath;
        std::string           m_MapName;

        // Vegetation entities and models (for cleanup)
        std::vector<Entity*> m_VegetationEntities;
        std::vector<Homec::Renderer::Model*> m_VegetationModels;

        int  m_ViewportW = 0;
        int  m_ViewportH = 0;

        // Kamera gecisi
        bool  m_Focusing   = false;
        int   m_FocusSlot  = -1;
        DirectX::XMFLOAT3 m_CamCurrentPos;
        DirectX::XMFLOAT3 m_CamCurrentLookAt;
        DirectX::XMFLOAT3 m_CamTargetPos;
        DirectX::XMFLOAT3 m_CamTargetLookAt;

        // Admin modu
        bool m_AdminMode       = false;
        int  m_AdminSelectedSlot = -1;
        int  m_AdminTab          = 0;       // 0=Slots, 1=CameraSpots
        int  m_AdminSelectedCamSpot = -1;

        // Hover highlight state
        int   m_HoveredSlot = -1;
        float m_TotalTime   = 0.0f;
        HoverSettings m_HoverSettings;

        // Per-slot selection circles (reusable component)
        std::vector<SelectionCircle> m_SelectionCircles;

        // Kamera noktalari (3 adet, admin panelden ayarlanabilir)
        std::vector<CameraSpot> m_CameraSpots;
    };
}
