#pragma once
#include "core/gn_math.h"
#include <vector>
#include <algorithm>

namespace goldnav {
struct Formation
{
    int shape = 0, role = 0, rank = 0;
    float spacing = 0, narrowUntil = 0;
    bool compact = false;
    std::vector<Vec3> trail;

    Vec3 Offset(float yaw) const
    {
        Vec3 forward(std::cos(yaw),std::sin(yaw),0);
        Vec3 left(-forward.y,forward.x,0);
        const int row = rank/2 + 1;
        const int sign = rank%2 ? -1 : 1;
        if (shape == 2) return left * (spacing*row*sign);
        if (shape == 3) return (left*float(sign) - forward)*(spacing*row);
        if (shape == 4)
        {
            const int ring = rank/4+1;
            return (left*float(sign) + forward*(rank%4 < 2 ? 1.f : -1.f))*(spacing*ring);
        }
        return forward * (-spacing*(rank+1));
    }
    void Record(Vec3 feet)
    {
        if (!trail.empty() && Distance(feet,trail.back()) > 256) trail.clear();
        if (trail.empty() || Distance(feet,trail.back()) >= 12)
        {
            if (trail.size() == 128) trail.erase(trail.begin());
            trail.push_back(feet);
        }
    }
    Vec3 Column(Vec3 feet, float yaw) const
    {
        float remaining = spacing*(rank+1);
        Vec3 prev = feet;
        for (auto it = trail.rbegin(); it != trail.rend(); ++it)
        {
            float segment = Distance(prev,*it);
            if (segment >= remaining) return prev + (*it-prev)*(remaining/segment);
            remaining -= segment;
            prev = *it;
        }
        return prev - Vec3(std::cos(yaw),std::sin(yaw),0)*remaining;
    }
};
}
