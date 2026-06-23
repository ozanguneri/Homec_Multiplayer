#pragma once
#include "Component.h"
#include <string>

namespace Homec::Renderer { class Model; }

namespace Homec::Engine
{
    class CharacterAnimatorComponent : public Component
    {
    public:
        CharacterAnimatorComponent() = default;
        ~CharacterAnimatorComponent() override;

        void SetModel(Homec::Renderer::Model* model,
                      const std::string& idleClip,
                      const std::string& runClip);
        void SwapModel(Homec::Renderer::Model* newModel,
                       const std::string& idleClip,
                       const std::string& runClip);
        void Update(float deltaTime) override;

        void SetOwnsModel(bool owns) { m_OwnsModel = owns; }

        bool IsMoving = false;

    private:
        Homec::Renderer::Model* m_Model     = nullptr;
        std::string             m_IdleClip;
        std::string             m_RunClip;
        bool                    m_WasMoving  = false;
        bool                    m_OwnsModel  = true;
    };
}
