#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/Entity.h"

#include <Homec/Renderer/DX11Renderer.h>
#include <Homec/Renderer/Mesh.h>
#include <Homec/Renderer/Model.h>
#include <Homec/Renderer/Material.h>
#include <Homec/Renderer/Terrain.h>
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cfloat>

using namespace Homec::Engine;
using namespace Homec::Renderer;
using namespace DirectX;

namespace
{
    bool HasValidBounds(const XMFLOAT3& mn, const XMFLOAT3& mx)
    {
        return std::isfinite(mn.x) && std::isfinite(mn.y) && std::isfinite(mn.z) &&
               std::isfinite(mx.x) && std::isfinite(mx.y) && std::isfinite(mx.z) &&
               mn.x <= mx.x && mn.y <= mx.y && mn.z <= mx.z &&
               mn.x < FLT_MAX && mx.x > -FLT_MAX;
    }

    bool HasVisualRotationOffset(const XMFLOAT3& rotation)
    {
        return fabsf(rotation.x) > 0.0001f ||
               fabsf(rotation.y) > 0.0001f ||
               fabsf(rotation.z) > 0.0001f;
    }
}

void RenderComponent::AdvanceAnimation(ID3D11DeviceContext* context)
{
    AdvanceAnimation(m_DeltaTime, context);
}

void RenderComponent::AdvanceAnimation(float deltaTime, ID3D11DeviceContext* context)
{
    if (!m_Model)
        return;

    m_Model->UpdateAnimation(deltaTime, context);
}

void RenderComponent::SetLODModel(int level, Model* model, float startDistance)
{
    if (level <= 1)
    {
        m_LOD1Model = model;
        if (std::isfinite(startDistance) && startDistance > 0.0f)
            m_LOD1Distance = startDistance;
    }
    else
    {
        m_LOD2Model = model;
        if (std::isfinite(startDistance) && startDistance > 0.0f)
            m_LOD2Distance = startDistance;
    }

    if (m_LOD2Distance < m_LOD1Distance)
        m_LOD2Distance = m_LOD1Distance;
}

Model* RenderComponent::GetModelForDistance(float distanceXZ) const
{
    if (m_LOD2Model && distanceXZ >= m_LOD2Distance)
        return m_LOD2Model;
    if (m_LOD1Model && distanceXZ >= m_LOD1Distance)
        return m_LOD1Model;
    return m_Model;
}

XMFLOAT3 RenderComponent::GetVisibilityCenterWorld(const TransformComponent& transform) const
{
    if (!m_Model)
        return transform.Position;

    const XMFLOAT3 mn = m_Model->GetBoundsMin();
    const XMFLOAT3 mx = m_Model->GetBoundsMax();
    if (!HasValidBounds(mn, mx))
        return transform.Position;

    const XMFLOAT3 localCenter = {
        (mn.x + mx.x) * 0.5f,
        (mn.y + mx.y) * 0.5f,
        (mn.z + mx.z) * 0.5f
    };

    XMFLOAT3 worldCenter;
    XMStoreFloat3(&worldCenter,
        XMVector3TransformCoord(XMLoadFloat3(&localCenter), transform.GetWorldMatrix()));
    return worldCenter;
}

float RenderComponent::GetVisibilityRadiusWorld(const TransformComponent& transform) const
{
    if (!m_Model)
        return 2.0f;

    const XMFLOAT3 mn = m_Model->GetBoundsMin();
    const XMFLOAT3 mx = m_Model->GetBoundsMax();
    if (!HasValidBounds(mn, mx))
        return 2.0f;

    const float dx = mx.x - mn.x;
    const float dy = mx.y - mn.y;
    const float dz = mx.z - mn.z;
    const float localRadius = sqrtf(dx * dx + dy * dy + dz * dz) * 0.5f;
    const float maxScale = (std::max)({ fabsf(transform.Scale.x), fabsf(transform.Scale.y), fabsf(transform.Scale.z) });
    return localRadius * maxScale;
}

float RenderComponent::GetVisibilityRadiusXZ(const TransformComponent& transform) const
{
    if (!m_Model)
        return 2.0f;

    const XMFLOAT3 mn = m_Model->GetBoundsMin();
    const XMFLOAT3 mx = m_Model->GetBoundsMax();
    if (!HasValidBounds(mn, mx))
        return 2.0f;

    const float dx = mx.x - mn.x;
    const float dz = mx.z - mn.z;
    const float localRadius = sqrtf(dx * dx + dz * dz) * 0.5f;
    const float maxScale = (std::max)(fabsf(transform.Scale.x), fabsf(transform.Scale.z));
    return localRadius * maxScale;
}

bool RenderComponent::HasPerInstanceDrawState() const
{
    return m_HoverAmount > 0.001f ||
           fabsf(m_VisualYOffset) > 0.0001f ||
           HasVisualRotationOffset(m_VisualRotationOffset) ||
           fabsf(m_VisualBobY) > 0.0001f ||
           fabsf(m_VisualBobPitch) > 0.0001f ||
           fabsf(m_VisualBobRoll) > 0.0001f;
}

XMMATRIX RenderComponent::GetDrawWorldMatrix(const TransformComponent& transform) const
{
    XMMATRIX world = transform.GetWorldMatrix();
    const bool hasBob =
        fabsf(m_VisualBobY) > 0.0001f ||
        fabsf(m_VisualBobPitch) > 0.0001f ||
        fabsf(m_VisualBobRoll) > 0.0001f;
    if (hasBob)
    {
        // Bob is a body-local effect: rotate around the entity pivot (not the
        // world origin) and add a small vertical offset.
        XMMATRIX bob = XMMatrixRotationRollPitchYaw(m_VisualBobPitch, 0.0f, m_VisualBobRoll)
                     * XMMatrixTranslation(0.0f, m_VisualBobY, 0.0f);
        world = bob * world;
    }
    if (HasVisualRotationOffset(m_VisualRotationOffset))
    {
        XMMATRIX visualRotation = XMMatrixRotationRollPitchYaw(
            m_VisualRotationOffset.x,
            m_VisualRotationOffset.y,
            m_VisualRotationOffset.z);
        world = visualRotation * world;
    }
    if (fabsf(m_VisualYOffset) > 0.0001f)
        world = world * XMMatrixTranslation(0.0f, m_VisualYOffset, 0.0f);
    return world;
}

XMMATRIX RenderComponent::GetShadowWorldMatrix(const TransformComponent& transform) const
{
    XMMATRIX world = transform.GetWorldMatrix();
    if (HasVisualRotationOffset(m_VisualRotationOffset))
    {
        XMMATRIX visualRotation = XMMatrixRotationRollPitchYaw(
            m_VisualRotationOffset.x,
            m_VisualRotationOffset.y,
            m_VisualRotationOffset.z);
        world = visualRotation * world;
    }
    if (fabsf(m_VisualYOffset) > 0.0001f)
        world = world * XMMatrixTranslation(0.0f, m_VisualYOffset, 0.0f);
    return world;
}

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
        renderer.DrawModel(*m_Model, GetDrawWorldMatrix(*transform), view, proj, m_Material, m_NoCull);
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
    {
        renderer.DrawModelShadow(*m_Model, GetShadowWorldMatrix(*transform), lightVP);
    }
    else if (m_Mesh)
        renderer.DrawMeshShadow(*m_Mesh, world, lightVP);
}
