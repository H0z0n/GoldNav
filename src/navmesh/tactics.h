#pragma once
#include "nav_path_planner.h"
#include <algorithm>

namespace goldnav {
inline bool IsCovered(const ICollisionWorld& world, Vec3 eye, Vec3 feet, float height)
{
    // Require occlusion at both torso and eye height. Starting in a wall is invalid.
    for (float fraction : {0.5f,0.9f})
    {
        HullTrace trace;
        world.TraceHull(eye,feet+Vec3(0,0,height*fraction),HullIndex::Point,trace);
        if (trace.startSolid || trace.allSolid || trace.fraction >= 0.999f) return false;
    }
    return true;
}

struct Tactic
{
    int target = 0, serial = 0, sample = 0;
    float radius = 0, deadline = 0, timeout = 0, checkAt = 0;
    float best = 1e30f;
    Vec3 origin, center, eye, goal;
    bool chosen = false, holding = false;

    void Reset()
    {
        sample = 0;
        best = 1e30f;
        chosen = holding = false;
    }
    Vec3 Candidate(int i) const
    {
        float angle = i * 2.39996323f;
        float reach = radius * (0.25f + 0.25f*(i%4));
        return origin + Vec3(std::cos(angle), std::sin(angle),0) * reach;
    }

    void Consider(const PlanResult& path, const RiskZones& risks, const ICollisionWorld& world, float height)
    {
        if (path.status != PlanStatus::Found || path.points.empty()) return;
        const Vec3 end = path.points.back();
        if (Distance(origin,end) > radius || !IsCovered(world,eye,end,height)) return;
        float cost = -0.2f * Distance(center,end);
        Vec3 previous = origin;
        for (Vec3 p : path.points)
        {
            float risk = risks.Cost(previous,p);
            if (risk < 0) return;
            cost += risk + Distance(previous,p) * (IsCovered(world,eye,p,height) ? 1.f : 1.6f);
            previous = p;
        }
        if (cost < best) { best = cost; goal = end; }
    }
};
}
