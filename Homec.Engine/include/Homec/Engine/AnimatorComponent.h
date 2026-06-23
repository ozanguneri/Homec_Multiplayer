#pragma once
//
// AnimatorComponent
// -----------------
// High level animation state machine on top of Homec::Renderer::Model.
//
// Features:
//  * Named states: Idle / Walk / Attack / Death (extensible).
//  * Loop / non-loop clips.
//  * No re-trigger flicker: SetActiveClip() only fires when state changes.
//  * Attack lock: Play(Attack) cannot be interrupted until clip wall-clock
//    duration elapses (or a Death request takes over).
//  * Random clip pick when several clips are registered for the same state
//    (e.g. attack_1 / attack_2).
//
// The component does NOT load/own the Model by default. Set OwnsModel(true)
// only if you allocated it and want the component to delete it.
//
#include "Component.h"

#include <string>
#include <vector>
#include <array>

namespace Homec::Renderer { class Model; }

namespace Homec::Engine
{
    enum class MonsterAnimState : int
    {
        Idle    = 0,
        Walk    = 1,
        Attack  = 2,
        Death   = 3,
        _Count
    };

    class AnimatorComponent : public Component
    {
    public:
        AnimatorComponent() = default;
        ~AnimatorComponent() override;

        // --- Setup -----------------------------------------------------------
        void SetModel(Homec::Renderer::Model* model);
        void SetOwnsModel(bool owns) { m_OwnsModel = owns; }

        // Add (or replace) the clip(s) for a given state. Multiple calls
        // append; a random one will be picked each time the state is entered.
        void RegisterClip(MonsterAnimState state,
                          const std::string& clipName,
                          bool loop);

        // --- Control ---------------------------------------------------------
        // Request a state. Same-state requests are ignored unless force=true.
        // Attack and Death are non-interruptible while playing (Death wins).
        void Play(MonsterAnimState state, bool force = false);

        MonsterAnimState GetState()         const { return m_State; }
        const std::string& GetActiveClip()  const { return m_ActiveClipName; }

        // True while the currently playing non-loop clip has not yet
        // completed (e.g. attack still swinging, death still falling).
        bool IsActiveClipFinished() const;
        bool IsLocked() const { return m_Locked; }

        // --- Frame update ----------------------------------------------------
        void Update(float deltaTime) override;

    private:
        struct ClipEntry
        {
            std::string Name;
            bool        Loop = true;
        };

        const ClipEntry* PickClip(MonsterAnimState state) const;
        void             ApplyClip(const ClipEntry& clip);

        Homec::Renderer::Model* m_Model      = nullptr;
        bool                    m_OwnsModel  = false;

        std::array<std::vector<ClipEntry>,
                   (size_t)MonsterAnimState::_Count> m_Clips;

        MonsterAnimState m_State          = MonsterAnimState::Idle;
        std::string      m_ActiveClipName;
        bool             m_ActiveLoop     = true;
        bool             m_Locked         = false;
        float            m_ClipElapsed    = 0.0f;
        float            m_ClipDuration   = 0.0f; // wall clock seconds
    };
}
