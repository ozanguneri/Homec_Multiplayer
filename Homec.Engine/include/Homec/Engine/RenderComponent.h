#pragma once
#include "Component.h"
#include <DirectXMath.h>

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

        void Draw(Homec::Renderer::DX11Renderer& renderer,
            const DirectX::XMMATRIX& view,
            const DirectX::XMMATRIX& proj);

        void DrawShadow(Homec::Renderer::DX11Renderer& renderer,
            const DirectX::XMMATRIX& lightVP);

    private:
        Homec::Renderer::Mesh* m_Mesh = nullptr;
        Homec::Renderer::Model* m_Model = nullptr;
        Homec::Renderer::Terrain* m_Terrain = nullptr;
        Homec::Renderer::Material* m_Material = nullptr;
        float m_DeltaTime = 0.0f;
        bool  m_NoCull    = false;
        float m_HoverAmount = 0.0f;
        float m_HoverR = 1.0f;
        float m_HoverG = 0.9f;
        float m_HoverB = 0.5f;
        float m_HoverTime = 0.0f;
    };
}