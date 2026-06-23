#pragma once
#include "Homec/Math/Vector3.h"
#include <algorithm>
#include <limits>

namespace Homec::Physics
{
    struct AABB
    {
        Homec::Math::Vector3 Min;
        Homec::Math::Vector3 Max;

        AABB()
            : Min( std::numeric_limits<float>::max(),
                   std::numeric_limits<float>::max(),
                   std::numeric_limits<float>::max())
            , Max(-std::numeric_limits<float>::max(),
                  -std::numeric_limits<float>::max(),
                  -std::numeric_limits<float>::max())
        {}

        AABB(const Homec::Math::Vector3& min, const Homec::Math::Vector3& max)
            : Min(min), Max(max) {}

        static AABB FromCenterExtents(const Homec::Math::Vector3& center,
                                      const Homec::Math::Vector3& halfExtents)
        {
            return { center - halfExtents, center + halfExtents };
        }

        Homec::Math::Vector3 Center() const
        {
            return (Min + Max) * 0.5f;
        }

        Homec::Math::Vector3 Extents() const
        {
            return (Max - Min) * 0.5f;
        }

        void Expand(const Homec::Math::Vector3& point)
        {
            Min.x = (std::min)(Min.x, point.x);
            Min.y = (std::min)(Min.y, point.y);
            Min.z = (std::min)(Min.z, point.z);
            Max.x = (std::max)(Max.x, point.x);
            Max.y = (std::max)(Max.y, point.y);
            Max.z = (std::max)(Max.z, point.z);
        }

        bool Contains(const Homec::Math::Vector3& point) const
        {
            return point.x >= Min.x && point.x <= Max.x
                && point.y >= Min.y && point.y <= Max.y
                && point.z >= Min.z && point.z <= Max.z;
        }

        bool Intersects(const AABB& other) const
        {
            if (Max.x < other.Min.x || Min.x > other.Max.x) return false;
            if (Max.y < other.Min.y || Min.y > other.Max.y) return false;
            if (Max.z < other.Min.z || Min.z > other.Max.z) return false;
            return true;
        }

        // Dünya uzayında AABB — pozisyona göre offset
        AABB Translated(const Homec::Math::Vector3& offset) const
        {
            return { Min + offset, Max + offset };
        }
    };
}
