#pragma once
#include "Component.h"
#include "RenderDistanceSettings.h"
#include <DirectXMath.h>

struct ID3D11DeviceContext;

namespace Homec::Renderer
{
    class DX11Renderer;
    class Mesh;
    class Model;
    class Material;
    class Terrain;
}

namespace Homec::Engine
{
    class TransformComponent;

    class RenderComponent : public Component
    {
    public:
        RenderComponent() = default;
        RenderComponent(Homec::Renderer::Mesh* mesh) : m_Mesh(mesh) {}

        void Update(float deltaTime) override { m_DeltaTime = deltaTime; }

        void SetMesh(Homec::Renderer::Mesh* mesh) { m_Mesh = mesh; }
        void SetModel(Homec::Renderer::Model* model) { m_Model = model; }
        void SetLODModel(int level, Homec::Renderer::Model* model, float startDistance);
        void SetTerrain(Homec::Renderer::Terrain* terrain) { m_Terrain = terrain; }
        void SetMaterial(Homec::Renderer::Material* material) { m_Material = material; }
        void SetNoCull(bool noCull) { m_NoCull = noCull; }

        // Hover highlight (0=off, 1=full)
        void  SetHoverAmount(float amount) { m_HoverAmount = amount; }
        float GetHoverAmount() const { return m_HoverAmount; }
        void  SetHoverColor(float r, float g, float b) { m_HoverR = r; m_HoverG = g; m_HoverB = b; }
        void  SetHoverTime(float t) { m_HoverTime = t; }

        Homec::Renderer::Terrain* GetTerrain() const { return m_Terrain; }
        Homec::Renderer::Model* GetModel() const { return m_Model; }
        Homec::Renderer::Model* GetModelForDistance(float distanceXZ) const;
        bool HasLODModels() const { return m_LOD1Model || m_LOD2Model; }
        Homec::Renderer::Material* GetMaterial() const { return m_Material; }
        bool GetNoCull() const { return m_NoCull; }
        bool HasPerInstanceDrawState() const;
        DirectX::XMMATRIX GetDrawWorldMatrix(const TransformComponent& transform) const;
        DirectX::XMMATRIX GetShadowWorldMatrix(const TransformComponent& transform) const;
        void AdvanceAnimation(ID3D11DeviceContext* context);
        void AdvanceAnimation(float deltaTime, ID3D11DeviceContext* context);

        // Sadece cizim sirasinda eklenen dikey ofset (collider/transform etkilenmez).
        // Pivot'u modelin govdesinde olan FBX'leri (ornegin at) zemine oturtmak icin kullan.
        void  SetVisualYOffset(float yOffset) { m_VisualYOffset = yOffset; }
        float GetVisualYOffset() const { return m_VisualYOffset; }

        // Model-local rotation correction applied only while drawing.
        // Gameplay/collision/AI transform rotation remains unchanged.
        void  SetVisualRotationOffset(const DirectX::XMFLOAT3& radians) { m_VisualRotationOffset = radians; }
        DirectX::XMFLOAT3 GetVisualRotationOffset() const { return m_VisualRotationOffset; }
        void  ClearVisualRotationOffset() { m_VisualRotationOffset = { 0.0f, 0.0f, 0.0f }; }

        // Sadece cizim sirasinda uygulanan procedural bobbing (yer degistirme +
        // pitch/roll). Gameplay/collision pozisyonu etkilenmez. At gibi
        // mount'larin koşarken "kayma" hissini azaltmak icin Scene tarafindan
        // her frame guncellenir.
        void  SetVisualBob(float yOffset, float pitchRadians, float rollRadians)
        {
            m_VisualBobY     = yOffset;
            m_VisualBobPitch = pitchRadians;
            m_VisualBobRoll  = rollRadians;
        }
        void  ClearVisualBob() { m_VisualBobY = m_VisualBobPitch = m_VisualBobRoll = 0.0f; }
        float GetVisualBobY() const { return m_VisualBobY; }

        void Draw(Homec::Renderer::DX11Renderer& renderer,
            const DirectX::XMMATRIX& view,
            const DirectX::XMMATRIX& proj);

        void DrawShadow(Homec::Renderer::DX11Renderer& renderer,
            const DirectX::XMMATRIX& lightVP);

        // DistanceVisibilityManager'in hangi mesafe esigini kullanacagini
        // belirler. Default Generic (Tree mesafesine esit). MapManager veya
        // editor placement koduyla set edilir.
        void  SetCategory(RenderCategory cat) { m_Category = cat; }
        RenderCategory GetCategory() const    { return m_Category; }

        DirectX::XMFLOAT3 GetVisibilityCenterWorld(const TransformComponent& transform) const;
        float GetVisibilityRadiusWorld(const TransformComponent& transform) const;
        float GetVisibilityRadiusXZ(const TransformComponent& transform) const;

    private:
        Homec::Renderer::Mesh* m_Mesh = nullptr;
        Homec::Renderer::Model* m_Model = nullptr;
        Homec::Renderer::Model* m_LOD1Model = nullptr;
        Homec::Renderer::Model* m_LOD2Model = nullptr;
        float m_LOD1Distance = 120.0f;
        float m_LOD2Distance = 220.0f;
        Homec::Renderer::Terrain* m_Terrain = nullptr;
        Homec::Renderer::Material* m_Material = nullptr;
        float m_DeltaTime = 0.0f;
        bool  m_NoCull    = false;
        float m_HoverAmount = 0.0f;
        float m_HoverR = 1.0f;
        float m_HoverG = 0.9f;
        float m_HoverB = 0.5f;
        float m_HoverTime = 0.0f;
        float m_VisualYOffset = 0.0f;
        DirectX::XMFLOAT3 m_VisualRotationOffset = { 0.0f, 0.0f, 0.0f };
        float m_VisualBobY = 0.0f;
        float m_VisualBobPitch = 0.0f;
        float m_VisualBobRoll  = 0.0f;
        RenderCategory m_Category = RenderCategory::Generic;
    };
}
