#pragma once

#include <algorithm>
#include <cmath>
#include "core/gn_math.h"

namespace goldnav {

struct Ladder
{
    Vec3 mins, maxs;
    int entity = 0;
};

enum class Traversal { Walk, Ladder, Gap };

inline float GapArcHeight(const Vec3& from, const Vec3& to, float limit)
{
    return limit - std::max(0.0f, to.z - from.z);
}

inline float GapDuration(float height, float gravity)
{
    return std::sqrt(8 * std::max(0.0f, height) / std::max(1.0f, gravity));
}

constexpr int kArcSamples = 16;

inline Vec3 JumpPosition(const Vec3& from, const Vec3& to, float height, float t)
{
    Vec3 point = from + (to - from) * t;
    point.z += 4.0f * height * t * (1.0f - t);
    return point;
}

} // namespace goldnav
