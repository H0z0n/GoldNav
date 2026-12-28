#pragma once
#include "core/gn_math.h"
#include <algorithm>
#include <climits>
#include <vector>

namespace goldnav {
class RiskZones
{
    struct Zone {
        int id;
        Vec3 center;
        float radius, penalty, expires;
        bool blocked;
    };
    std::vector<Zone> zones;
    int next = 1;
public:
    struct Sphere { Vec3 center; float radius; };
    std::vector<Sphere> forbidden;
    void Clear() { zones.clear(); forbidden.clear(); }
    bool Remove(int id)
    {
        for (auto it = zones.begin(); it != zones.end(); ++it)
            if (it->id == id) { zones.erase(it); return true; }
        return false;
    }
    bool Expire(float now)
    {
        auto end = std::remove_if(zones.begin(), zones.end(), [now](const Zone& z) {
            return z.expires > 0 && now >= z.expires;
        });
        if (end == zones.end()) return false;
        zones.erase(end, zones.end());
        return true;
    }
    int Set(int id, Vec3 center, float radius, float penalty, bool blocked, float ttl, float now)
    {
        if (!(center.LengthSq() <= 1e10f && radius > 0 && radius <= 65536 &&
              penalty >= 0 && penalty <= 1e6f && ttl >= 0 && ttl <= 86400)) return 0;
        Zone value{id, center, radius, penalty, ttl ? now + ttl : 0, blocked};
        if (id == 0)
        {
            if (zones.size() >= 128 || next == INT_MAX) return 0;
            value.id = next++;
            zones.push_back(value);
            return value.id;
        }
        for (auto& z : zones)
            if (z.id == id) { z = value; return id; }
        return 0;
    }
    // Negative cost forbids the entire swept segment, including thin barriers.
    float Cost(Vec3 a, Vec3 b) const
    {
        const Vec3 delta = b - a;
        const float length2 = delta.LengthSq();
        for (const auto& z : forbidden)
        {
            float t = length2 ? std::max(0.f,std::min(1.f,Dot(z.center-a,delta)/length2)) : 0;
            if ((a+delta*t-z.center).LengthSq() <= z.radius*z.radius) return -1;
        }
        float cost = 0;
        for (const auto& z : zones)
        {
            const float t = length2 ? std::max(0.f, std::min(1.f, Dot(z.center-a, delta)/length2)) : 0;
            if ((a + delta*t - z.center).LengthSq() > z.radius*z.radius) continue;
            if (z.blocked) return -1;
            cost += z.penalty;
        }
        return cost;
    }
};
}
