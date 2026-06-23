#pragma once
#include <vector>
#include <string>
#include <algorithm>
#include "Component.h"

namespace Homec::Engine
{
    class Entity
    {
    public:
        std::string Name;
        std::string Tag;

        Entity() = default;

        explicit Entity(const std::string& name, const std::string& tag = "")
            : Name(name), Tag(tag) {}

        void Update(float deltaTime)
        {
            for (auto comp : m_Components)
                if (comp) comp->Update(deltaTime);
        }

        template<typename T, typename... Args>
        T* AddComponent(Args&&... args)
        {
            T* comp = new T(std::forward<Args>(args)...);
            comp->SetOwner(this);     // ✅ OWNER SET EDİLİYOR
            m_Components.push_back(comp);
            return comp;
        }

        template<typename T>
        T* GetComponent()
        {
            for (auto c : m_Components)
                if (c)
                    if (auto casted = dynamic_cast<T*>(c))
                        return casted;
            return nullptr;
        }

        template<typename T>
        bool HasComponent()
        {
            return GetComponent<T>() != nullptr;
        }

        void RemoveComponent(Component* comp)
        {
            if (!comp)
                return;
            auto it = std::find(m_Components.begin(), m_Components.end(), comp);
            if (it != m_Components.end())
            {
                delete *it;
                *it = nullptr;
                m_Components.erase(it);
            }
        }

        void DestroyAllComponents()
        {
            for (auto* c : m_Components)
                delete c;
            m_Components.clear();
        }

    private:
        std::vector<Component*> m_Components;
    };
}
