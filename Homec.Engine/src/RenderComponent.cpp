#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/Entity.h"

#include <Homec/Renderer/DX11Renderer.h>
#include <Homec/Renderer/Mesh.h>
#include <Homec/Renderer/Model.h>
#include <Homec/Renderer/Material.h>
#include <Homec/Renderer/Terrain.h>
#include <DirectXMath.h>

using namespace Homec::Engine;
using namespace Homec::Renderer;
using namespace DirectX;

void RenderComponent::Draw(DX11Renderer& renderer,
    const XMMATRIX& view,
    const XMMATRIX& proj)
{
    Entity* owner = GetOwner();
    if (!owner) return;

    auto* transform = owner->GetComponent<TransformComponent>();
    if (!transform) return;

    XMMATRIX world = transform->GetWorldMatrix();

    // Set hover highlight params before drawing
    if (m_HoverAmount > 0.001f)
        renderer.SetHoverParams(m_HoverAmount, m_HoverR, m_HoverG, m_HoverB, m_HoverTime);

    if (m_Terrain)
    {
        renderer.DrawTerrain(*m_Terrain, world, view, proj, m_Material);
        // Translucent water plane on top of terrain (uses terrain.GetWaterLevel()).
        renderer.DrawWater(*m_Terrain, world, view, proj);
    }
    else if (m_Model)
    {
        m_Model->UpdateAnimation(m_DeltaTime, renderer.GetContext());
        renderer.DrawModel(*m_Model, world, view, proj, m_Material, m_NoCull);
    }
    else if (m_Mesh)
        renderer.DrawMesh(*m_Mesh, world, view, proj, m_Material);

    // Clear hover params after drawing
    if (m_HoverAmount > 0.001f)
        renderer.ClearHoverParams();
}

void RenderComponent::DrawShadow(DX11Renderer& renderer,
    const XMMATRIX& lightVP)
{
    Entity* owner = GetOwner();
    if (!owner) return;

    auto* transform = owner->GetComponent<TransformComponent>();
    if (!transform) return;

    XMMATRIX world = transform->GetWorldMatrix();

    if (m_Terrain)
        renderer.DrawTerrainShadow(*m_Terrain, world, lightVP);
    else if (m_Model)
        renderer.DrawModelShadow(*m_Model, world, lightVP);
    else if (m_Mesh)
        renderer.DrawMeshShadow(*m_Mesh, world, lightVP);
}