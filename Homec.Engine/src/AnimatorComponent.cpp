#include "Homec/Engine/AnimatorComponent.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Renderer/Model.h"

#include <cstdlib>

using namespace Homec::Engine;
using namespace Homec::Renderer;

AnimatorComponent::~AnimatorComponent()
{
    if (m_OwnsModel)
        delete m_Model;
    m_Model = nullptr;
}

void AnimatorComponent::SetModel(Model* model)
{
    m_Model           = model;
    m_ActiveClipName.clear();
    m_State           = MonsterAnimState::Idle;
    m_Locked          = false;
    m_ClipElapsed     = 0.0f;
    m_ClipDuration    = 0.0f;
    m_ActiveLoop      = true;
}

void AnimatorComponent::RegisterClip(MonsterAnimState state,
                                     const std::string& clipName,
                                     bool loop)
{
    if (clipName.empty()) return;
    m_Clips[(size_t)state].push_back({ clipName, loop });
}

const AnimatorComponent::ClipEntry*
AnimatorComponent::PickClip(MonsterAnimState state) const
{
    const auto& bucket = m_Clips[(size_t)state];
    if (bucket.empty()) return nullptr;
    if (bucket.size() == 1) return &bucket[0];
    int idx = std::rand() % (int)bucket.size();
    return &bucket[idx];
}

void AnimatorComponent::ApplyClip(const ClipEntry& clip)
{
    if (!m_Model) return;

    // Avoid restarting the same clip every frame.
    if (m_Model->GetActiveClipName() != clip.Name)
        m_Model->SetActiveClip(clip.Name);

    // New clip starts -> ensure playback is running.
    m_Model->SetPaused(false);

    m_ActiveClipName = clip.Name;
    m_ActiveLoop     = clip.Loop;
    m_ClipElapsed    = 0.0f;

    float ticks = m_Model->GetActiveClipDuration();
    float tps   = m_Model->GetActiveClipTPS();
    if (tps <= 0.0f) tps = 25.0f;
    m_ClipDuration = (ticks > 0.0f) ? (ticks / tps) : 0.0f;
}

void AnimatorComponent::Play(MonsterAnimState state, bool force)
{
    // Death always wins.
    if (state == MonsterAnimState::Death)
    {
        if (m_State == MonsterAnimState::Death && !force) return;
        const ClipEntry* c = PickClip(state);
        if (!c) return;
        m_State  = state;
        m_Locked = true;
        ApplyClip(*c);
        return;
    }

    // Locked one-shots (attack) cannot be interrupted (except by Death above).
    if (m_Locked && !force) return;

    if (m_State == state && !force) return;

    const ClipEntry* c = PickClip(state);
    if (!c) return;

    m_State  = state;
    m_Locked = !c->Loop;   // non-looping clips lock the animator
    ApplyClip(*c);
}

bool AnimatorComponent::IsActiveClipFinished() const
{
    if (m_ActiveLoop) return false;          // looping clips never "finish"
    if (m_ClipDuration <= 0.0f) return true; // unknown / empty clip
    return m_ClipElapsed >= m_ClipDuration;
}

void AnimatorComponent::Update(float deltaTime)
{
    if (!m_Model) return;

    if (!m_ActiveLoop && m_ClipDuration > 0.0f)
    {
        m_ClipElapsed += deltaTime;
        if (m_ClipElapsed >= m_ClipDuration)
        {
            // Only Death freezes on the last frame (one-shot, no replay).
            // Attacks and other one-shots must remain free to replay,
            // so we do NOT pause the model for them.
            if (m_State == MonsterAnimState::Death)
                m_Model->SetPaused(true);
            else
                m_Locked = false;
        }
    }
}
