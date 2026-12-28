#pragma once
#include "core/gn_math.h"
#include <algorithm>

namespace goldnav {
struct DirtyBox
{
    Vec3 mins, maxs;

    // Clip the route segment against the box expanded by the agent's footprint.
    bool Intersects(Vec3 a, Vec3 b, float width = 32, float height = 80) const
    {
        float enter = 0, leave = 1;
        auto clip = [&](float p, float d, float lo, float hi) {
            if (std::fabs(d) < 1e-6f) return p >= lo && p <= hi;
            float nearT = (lo-p)/d, farT = (hi-p)/d;
            if (nearT > farT) std::swap(nearT, farT);
            enter = std::max(enter, nearT);
            leave = std::min(leave, farT);
            return enter <= leave;
        };
        return clip(a.x, b.x-a.x, mins.x-width, maxs.x+width) &&
               clip(a.y, b.y-a.y, mins.y-width, maxs.y+width) &&
               clip(a.z, b.z-a.z, mins.z-height, maxs.z+20);
    }
};
}
