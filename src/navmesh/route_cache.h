#pragma once
#include "nav_path_planner.h"
#include "dirty_box.h"
#include <array>
#include <deque>

namespace goldnav {
struct RouteKey
{
    Vec3 from, to, mins, maxs;
    HullIndex hull;
    int flags;
    bool crouch;
    size_t ladders;
    std::array<float,9> settings;

    static RouteKey Make(Vec3 from, Vec3 to, HullIndex hull, const PlanConfig& c,
                         Vec3 mins = {}, Vec3 maxs = {}, int flags = 0, bool crouch = false)
    {
        return {from,to,mins,maxs,hull,flags,crouch,c.ladders.size(),
                {c.cost.maxJump,c.jumpLength,c.cost.maxDrop,c.probe.maxDrop,c.probe.stepHeight,
                 c.speed,c.gravity,float(c.cost.allowDrops),float(c.allowPartial)}};
    }
    bool operator==(const RouteKey& b) const
    {
        return (from-b.from).LengthSq()==0 && (to-b.to).LengthSq()==0 &&
               (mins-b.mins).LengthSq()==0 && (maxs-b.maxs).LengthSq()==0 &&
               hull==b.hull && flags==b.flags && crouch==b.crouch && ladders==b.ladders && settings==b.settings;
    }
};

// Per map. Ladder topology and fixed planner costs are immutable until rebuild.
// Cache only complete walking routes. Never replay an action or a partial result.
class RouteCache
{
    struct Entry { RouteKey key; PlanResult path; uint32_t revision; float expires; };
    std::deque<Entry> entries;
    size_t capacity = 128;
public:
    unsigned hits = 0, misses = 0, invalidations = 0;
    size_t Size() const { return entries.size(); }
    void Resize(size_t n)
    {
        capacity = std::min<size_t>(n,1024);
        while (entries.size() > capacity) entries.pop_front();
    }
    void Clear() { invalidations += static_cast<unsigned>(entries.size()); entries.clear(); }
    void Invalidate(const DirtyBox& box)
    {
        for (auto it = entries.begin(); it != entries.end(); )
        {
            Vec3 prev = it->key.from;
            bool dirty = false;
            for (Vec3 p : it->path.points)
            {
                if (box.Intersects(prev,p,64,96)) { dirty = true; break; }
                prev = p;
            }
            if (dirty) { ++invalidations; it = entries.erase(it); }
            else ++it;
        }
    }
    void Put(const RouteKey& k, const PlanResult& plan, uint32_t revision, float now)
    {
        if (!capacity || plan.status != PlanStatus::Found || plan.points.empty() || plan.points.size()>128) return;
        for (auto action : plan.actions) if (action != Traversal::Walk) return;
        if (entries.size() >= capacity) entries.pop_front();
        entries.push_back({k,plan,revision,now+5});
    }
    bool Lookup(const RouteKey& k, const NavGrid& grid, const ICollisionWorld& world,
                const PlanConfig& cfg, float now, PlanResult& result)
    {
        if (!capacity) return false;
        while (!entries.empty() && entries.front().expires <= now)
        {
            ++invalidations;
            entries.pop_front();
        }
        for (auto it=entries.begin(); it!=entries.end(); ++it)
        {
            if (!(it->key == k)) continue;
            Vec3 prev = k.from;
            bool ok = true;
            for (Vec3 p : it->path.points)
            {
                const ProbeResult probe = ProbeMove(world,prev,p.x,p.y,k.hull,cfg.probe);
                if (probe.kind != ProbeKind::Walk || std::fabs(probe.feet.z-p.z)>2 ||
                    (cfg.risks && cfg.risks->Cost(prev,p)<0)) { ok=false; break; }
                if (grid.Revision()!=it->revision)
                {
                    auto v = VariantOfHull(k.hull);
                    auto a = grid.FindNearestNode(prev,v,grid.CellSize(),2);
                    auto b = grid.FindNearestNode(p,v,grid.CellSize(),2);
                    if (a==kInvalidNodeId || b==kInvalidNodeId || !grid.LineOfSight(a,b,v,0))
                    { ok=false; break; }
                }
                prev=p;
            }
            if (!ok) { entries.erase(it); ++invalidations; break; }
            it->revision = grid.Revision();
            result = it->path;
            ++hits;
            return true;
        }
        ++misses;
        return false;
    }
};
}
