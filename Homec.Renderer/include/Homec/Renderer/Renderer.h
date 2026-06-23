#pragma once

namespace Homec::Renderer
{
    class IRenderer
    {
    public:
        virtual ~IRenderer() = default;
        virtual bool Initialize(void* windowHandle, int width, int height) = 0;
        virtual void BeginFrame(float r, float g, float b) = 0;
        virtual void EndFrame() = 0;
    };
}
