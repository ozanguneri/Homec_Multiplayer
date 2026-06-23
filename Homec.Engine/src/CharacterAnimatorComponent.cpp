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
    SetModel(model, idleClip, runClip, runClip);
}

void CharacterAnimatorComponent::SetModel(Model* model,
                                           const std::string& idleClip,
                                           const std::string& forwardClip,
                                           const std::string& backwardClip)
{
    m_Model    = model;
    m_IdleClip = idleClip;
    m_ForwardClip = forwardClip;
    m_BackwardClip = backwardClip;
    m_State = MovementState::Idle;
    m_LastState = MovementState::Idle;
}

void CharacterAnimatorComponent::SwapModel(Model* newModel,
                                             const std::string& idleClip,
                                             const std::string& runClip)
{
    SwapModel(newModel, idleClip, runClip, runClip);
}

void CharacterAnimatorComponent::SwapModel(Model* newModel,
                                             const std::string& idleClip,
                                             const std::string& forwardClip,
                                             const std::string& backwardClip)
{
    if (m_OwnsModel)
        delete m_Model;
    m_Model     = newModel;
    m_IdleClip  = idleClip;
    m_ForwardClip = forwardClip;
    m_BackwardClip = backwardClip;
    m_State = MovementState::Idle;
    m_LastState = MovementState::Idle;

    auto* owner = GetOwner();
    if (owner)
    {
        auto* rc = owner->GetComponent<RenderComponent>();
        if (rc) rc->SetModel(m_Model);
    }
    if (m_Model) m_Model->SetActiveClip(m_IdleClip);
}

void CharacterAnimatorComponent::SetMovementState(MovementState state)
{
    m_State = state;
    IsMoving = state != MovementState::Idle;
}

void CharacterAnimatorComponent::Update(float /*deltaTime*/)
{
    if (!m_Model) return;

    MovementState desired = MovementState::Idle;
    if (IsMoving)
        desired = (m_State != MovementState::Idle) ? m_State : MovementState::Forward;
    else
        m_State = MovementState::Idle;

    if (desired == m_LastState) return;

    const std::string* clip = &m_IdleClip;
    if (desired == MovementState::Forward)
        clip = &m_ForwardClip;
    else if (desired == MovementState::Backward)
        clip = &m_BackwardClip;

    if (m_Model->HasClip(*clip))
        m_Model->SetActiveClip(*clip);
    else if (desired != MovementState::Idle && m_Model->HasClip(m_ForwardClip))
        m_Model->SetActiveClip(m_ForwardClip);
    else if (m_Model->HasClip(m_IdleClip))
        m_Model->SetActiveClip(m_IdleClip);
    else if (m_Model->HasClip("default"))
        m_Model->SetActiveClip("default");

    m_LastState = desired;
}
