#include "Homec/Engine/CharacterAnimatorComponent.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Renderer/Model.h"

using namespace Homec::Engine;
using namespace Homec::Renderer;

CharacterAnimatorComponent::~CharacterAnimatorComponent()
{
    if (m_OwnsModel)
        delete m_Model;
}

void CharacterAnimatorComponent::SetModel(Model* model,
                                           const std::string& idleClip,
                                           const std::string& runClip)
{
    m_Model    = model;
    m_IdleClip = idleClip;
    m_RunClip  = runClip;
}

void CharacterAnimatorComponent::SwapModel(Model* newModel,
                                             const std::string& idleClip,
                                             const std::string& runClip)
{
    if (m_OwnsModel)
        delete m_Model;
    m_Model     = newModel;
    m_IdleClip  = idleClip;
    m_RunClip   = runClip;
    m_WasMoving = false;

    auto* owner = GetOwner();
    if (owner)
    {
        auto* rc = owner->GetComponent<RenderComponent>();
        if (rc) rc->SetModel(m_Model);
    }
    if (m_Model) m_Model->SetActiveClip(m_IdleClip);
}

void CharacterAnimatorComponent::Update(float /*deltaTime*/)
{
    if (!m_Model) return;
    if (IsMoving == m_WasMoving) return;

    m_Model->SetActiveClip(IsMoving ? m_RunClip : m_IdleClip);
    m_WasMoving = IsMoving;
}
