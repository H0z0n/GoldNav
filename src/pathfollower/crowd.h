#pragma once

#include <algorithm>
#include <vector>
#include "core/gn_math.h"

namespace goldnav {

struct CrowdBody
{
    int id;
    Vec3 feet, velocity;
    float space;
    int priority;
    bool enabled;
};

struct Steering
{
    Vec3 side;
    float pace = 1;
};

inline Steering AvoidNeighbors(const CrowdBody& self, const std::vector<CrowdBody>& bodies,
                               Vec3 goal, float speed)
{
    Steering result;
    Vec3 dir = goal-self.feet;
    dir.z = 0;
    const float distance = dir.Length2D();
    dir = dir.Normalized();
    const Vec3 right(dir.y,-dir.x,0);
    float turn = 0;
    for (const auto& other : bodies)
    {
        if (other.id == self.id) continue;
        const Vec3 delta = other.feet-self.feet;
        const float clearance = 0.5f*(self.space+other.space);
        const float ahead = Dot(delta,dir);
        if (std::fabs(delta.z)>48 || ahead <= 0 || ahead > distance+clearance) continue;
        const float closing = speed-Dot(other.velocity,dir);
        if (closing <= 0 || ahead > clearance+closing*0.42f) continue;
        const float offset = Dot(delta,right);
        const float lateral = offset + Dot(other.velocity,right)*std::min(0.35f,ahead/closing);
        if (std::fabs(lateral)>=clearance+6) continue;
        float yield = self.priority < other.priority ? 1.0f : self.priority > other.priority ? 0.25f : 0.75f;
        if (!other.enabled) yield = 1;
        const float strength = (1-std::fabs(lateral)/(clearance+6))*yield;
        // Head-on agents both pass to their right.
        turn += (offset > 3 ? -1 : 1)*strength*1.8f;
        if (ahead < clearance+20) result.pace = std::min(result.pace,1-0.75f*strength);
    }
    result.side = right*std::clamp(turn,-1.6f,1.6f);
    return result;
}

} // namespace goldnav
