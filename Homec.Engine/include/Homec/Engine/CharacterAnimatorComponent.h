#pragma once
#include "Component.h"
#include <string>

namespace Homec::Renderer { class Model; }

namespace Homec::Engine
{
    class CharacterAnimatorComponent : public Component
    {
    public:
        enum class MovementState
        {
            Idle,
            Forward,
            Backward
        };

        CharacterAnimatorComponent() = default;
        ~CharacterAnimatorComponent() override;

        void SetModel(Homec::Renderer::Model* model,
                      const std::string& idleClip,
                      const std::string& runClip);
        void SetModel(Homec::Renderer::Model* model,
                      const std::string& idleClip,
                      const std::string& forwardClip,
                      const std::string& backwardClip);
        void SwapModel(Homec::Renderer::Model* newModel,
                       const std::string& idleClip,
                       const std::string& runClip);
        void SwapModel(Homec::Renderer::Model* newModel,
                       const std::string& idleClip,
                       const std::string& forwardClip,
                       const std::string& backwardClip);
        void Update(float deltaTime) override;

        void SetOwnsModel(bool owns) { m_OwnsModel = owns; }
        void SetMovementState(MovementState state);

        bool IsMoving = false;

    private:
        Homec::Renderer::Model* m_Model     = nullptr;
        std::string             m_IdleClip;
        std::string             m_ForwardClip;
        std::string             m_BackwardClip;
        MovementState           m_State      = MovementState::Idle;
        MovementState           m_LastState  = MovementState::Idle;
        bool                    m_OwnsModel  = true;
    };
}
