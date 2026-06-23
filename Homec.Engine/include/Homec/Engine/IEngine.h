#pragma once

namespace Homec::Engine
{
    class IEngine
    {
    public:
        virtual ~IEngine() = default;
        virtual void Initialize() = 0;
        virtual void Update(float deltaTime) = 0;
        virtual void Shutdown() = 0;
    };
}
