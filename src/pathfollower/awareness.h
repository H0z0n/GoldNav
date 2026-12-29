#pragma once
#include "navmesh/risk_zones.h"

namespace goldnav {
// Positive root of |relative + velocity*t| = speed*t in the horizontal plane.
inline float MeetingTime(Vec3 relative, Vec3 velocity, float speed, float horizon)
{
    relative.z=velocity.z=0;
    const float a=velocity.LengthSq()-speed*speed;
    const float b=2*Dot(relative,velocity);
    const float c=relative.LengthSq();
    const float disc=b*b-4*a*c;
    if (disc<0 || !std::isfinite(disc)) return 0;
    if (std::abs(a)<0.001f) return b<0 ? std::min(horizon,-c/b) : 0;
    const float root=std::sqrt(disc);
    float t=(-b-root)/(2*a);
    if (t<0) t=(-b+root)/(2*a);
    return t>0 ? std::min(horizon,t) : 0;
}

struct PassageMemory
{
    struct Entry { Vec3 feet; int hits; float expires; };
    int threshold=0;
    float ttl=0,penalty=0;
    std::vector<Entry> entries;

    void Record(Vec3 feet,float now)
    {
        if (!threshold) return;
        entries.erase(std::remove_if(entries.begin(),entries.end(),
            [now](const Entry& x){return x.expires<=now;}),entries.end());
        for (auto& x:entries)
            if (Distance(x.feet,feet)<=48)
            {
                x.hits=std::min(threshold,x.hits+1);
                x.expires=now+ttl;
                return;
            }
        if (entries.size()>=16) entries.erase(entries.begin());
        entries.push_back({feet,1,now+ttl});
    }

    bool Apply(RiskZones& local,const RiskZones& shared,float now) const
    {
        bool applied=false;
        for (const auto& x:entries)
            if (x.hits>=threshold && x.expires>now)
            {
                if (!applied) local=shared;
                applied=local.Set(0,x.feet,48,penalty,false,x.expires-now,now)!=0 || applied;
            }
        return applied;
    }
};
}
