#pragma once

#include <string>
#include <memory>
#include <d3d11.h>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class Scene;

    class HOMEC_ENGINE_API MapManager
    {
    public:
        MapManager();
        ~MapManager();

        // JSON harita dosyasından sahne yükle
        // mapName: Maps/ altındaki klasör adı (örn. "Test Map 01")
        bool LoadMap(const std::string& mapName,
                     Scene* scene,
                     ID3D11Device* device,
                     ID3D11DeviceContext* context);

        bool BeginLoadMap(const std::string& mapName,
                          Scene* scene,
                          ID3D11Device* device,
                          ID3D11DeviceContext* context);

        bool UpdateLoadMap();

        bool IsLoading() const;
        float GetLoadProgress() const;
        const std::string& GetLoadStatus() const;
        bool WasLastLoadSuccessful() const;
        const std::string& GetLastLoadError() const;

        // Mevcut sahneyi temizle
        void UnloadCurrentMap(Scene* scene);

        // Optional: harita yuklenirken water RTT quality + RefRefrParams gibi
        // renderer-side ayarlari map.json'dan dogrudan uygulamak icin
        // kullanilir. HomecEngine::Initialize basinda bir kez set eder.
        // nullptr verilirse water-settings apply pass atlanir (oyun mantigi
        // bozulmadan).
        void SetRenderer(Homec::Renderer::DX11Renderer* renderer) { m_Renderer = renderer; }

        const std::string& GetCurrentMapName() const { return m_CurrentMap; }

        // Assets dizin yolunu dondur (charSwap vb. icin)
        const std::string& GetAssetsPath() const { return m_AssetsPath; }

        // Harita dizin yolunu dondur (grassZones.json vb. icin)
        const std::string& GetMapDirPath() const { return m_MapDirPath; }

    private:
        struct LoadState;
        std::unique_ptr<LoadState> m_LoadState;

        // Bkz. SetRenderer.
        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;

        std::string m_CurrentMap;
        std::string m_AssetsPath;
        std::string m_MapDirPath;
        std::string m_LastLoadError;
        bool m_LastLoadSucceeded = true;
    };
}
