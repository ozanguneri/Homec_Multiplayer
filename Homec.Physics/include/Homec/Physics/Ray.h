#pragma once
#include "Homec/Math/Vector3.h"
#include "Homec/Physics/AABB.h"
#include <cmath>
#include <limits>

namespace Homec::Physics
{
    struct Ray
    {
        Homec::Math::Vector3 Origin;
        Homec::Math::Vector3 Direction;   // normalize edilmiş olmalı

        Ray() = default;
        Ray(const Homec::Math::Vector3& origin, const Homec::Math::Vector3& direction)
            : Origin(origin), Direction(direction.Normalized()) {}

        Homec::Math::Vector3 GetPoint(float distance) const
        {
            return Origin + Direction * distance;
        }

        // Slab method — Ray vs AABB kesişimi
        // Kesişiyorsa true döner, outDistance = en yakın kesişim mesafesi
        bool IntersectsAABB(const AABB& box, float& outDistance) const
        {
            float tMin = 0.0f;
            float tMax = std::numeric_limits<float>::max();

            const float* origin = &Origin.x;
            const float* dir    = &Direction.x;
            const float* bmin   = &box.Min.x;
            const float* bmax   = &box.Max.x;

            for (int i = 0; i < 3; i++)
            {
                if (std::abs(dir[i]) < 1e-8f)
                {
                    // Ray bu eksene paralel
                    if (origin[i] < bmin[i] || origin[i] > bmax[i])
                        return false;
                }
                else
                {
                    float invD = 1.0f / dir[i];
                    float t1 = (bmin[i] - origin[i]) * invD;
                    float t2 = (bmax[i] - origin[i]) * invD;

                    if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }

                    tMin = (t1 > tMin) ? t1 : tMin;
                    tMax = (t2 < tMax) ? t2 : tMax;

                    if (tMin > tMax)
                        return false;
                }
            }

            outDistance = tMin;
            return true;
        }
    };
}
