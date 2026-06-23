#pragma once
namespace Homec::Engine {

    class Entity;

    class Component {
    public:
        virtual ~Component() = default;

        void SetOwner(Entity* owner) { m_Owner = owner; }
        Entity* GetOwner() const { return m_Owner; }

        virtual void Update(float) {}

    protected:
        Entity* m_Owner = nullptr;
        friend class Entity;
    };
}
