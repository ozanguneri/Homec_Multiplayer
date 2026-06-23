#pragma once

#include "Component.h"
#include <string>
#include <DirectXMath.h>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Engine
{
    class HOMEC_ENGINE_API PortalComponent : public Component
    {
    public:
        std::string TargetMap;                          // Hedef harita adı (örn. "elmorad")
        DirectX::XMFLOAT3 TargetSpawn = { 0, 0, 0 };  // Hedef haritadaki spawn noktası
        float Radius = 3.0f;                            // Portal tetikleme yarıçapı
        std::wstring Label;                             // UI'da gösterilecek isim

        void Update(float deltaTime) override {}
    };
}
