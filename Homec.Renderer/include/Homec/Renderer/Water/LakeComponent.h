#pragma once
#include "WaterShaderParams.h"

namespace Homec::Renderer
{
    // One lake instance in the world. Stores transform/bounds/water level
    // plus all tunable water-rendering parameters. Detached from any
    // specific terrain — can be placed anywhere, multiple per scene.
    //
    // Typical usage:
    //   LakeComponent lake;
    //   lake.SetBounds(-128, -128, 128, 128);
    //   lake.SetWaterLevel(12.5f);
    //   lake.Params().ShallowColor = { ... };
    //   waterRenderer.RenderLake(ctx, lake, view, proj, camPos, time);
    class LakeComponent
    {
    public:
        LakeComponent() = default;

        // World-space rectangular bounds of the lake surface.
        void SetBounds(float minX, float minZ, float maxX, float maxZ)
        {
            m_MinX = minX; m_MinZ = minZ;
            m_MaxX = maxX; m_MaxZ = maxZ;
        }

        void SetWaterLevel(float y) { m_WaterY = y; }

        float GetMinX() const { return m_MinX; }
        float GetMinZ() const { return m_MinZ; }
        float GetMaxX() const { return m_MaxX; }
        float GetMaxZ() const { return m_MaxZ; }
        float GetWaterLevel() const { return m_WaterY; }

        bool IsEnabled() const { return m_WaterY > -1.0e6f; }

              WaterShaderParams& Params()       { return m_Params; }
        const WaterShaderParams& Params() const { return m_Params; }

    private:
        float m_MinX = 0.0f, m_MinZ = 0.0f;
        float m_MaxX = 0.0f, m_MaxZ = 0.0f;
        float m_WaterY = -1.0e9f; // disabled sentinel
        WaterShaderParams m_Params = WaterShaderParams::Defaults();
    };
}
