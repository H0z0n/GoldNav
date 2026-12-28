#pragma once
#include "nav_path_planner.h"
#include <algorithm>

namespace goldnav {
struct Retreat
{
    int threat = 0, serial = 0, sample = 0;
    float desired = 0, best = -1e30f, initial = 0;
    bool strict = false, chosen = false;
    Vec3 origin, danger, destination;

    Vec3 Candidate(int i) const
    {
        const float base = std::atan2(origin.y-danger.y, origin.x-danger.x);
        const float angle = base + (i%7 - 3) * 0.52f;
        const float length = std::max(48.f, desired - initial + 48.f) * (i < 7 ? 1.f : 0.5f);
        return origin + Vec3(std::cos(angle), std::sin(angle),0) * length;
    }

    bool Consider(const PlanResult& plan, const RiskZones& risks)
    {
        if (plan.status != PlanStatus::Found || plan.points.empty()) return false;
        const Vec3 end = plan.points.back();
        const float distance = Distance2D(end,danger);
        if (distance <= initial + 8 || (strict && distance < desired)) return false;
        float score = std::min(desired,distance) - initial;
        Vec3 prev = origin;
        for (Vec3 p : plan.points)
        {
            float risk = risks.Cost(prev,p);
            if (risk < 0) return false;
            score -= risk + Distance(prev,p)*0.15f + std::max(0.f,initial-Distance2D(p,danger));
            prev = p;
        }
        if (score <= best) return false;
        best = score;
        destination = end;
        return true;
    }
};
}
