#pragma once
#include "disk_cache.h"
#include "risk_zones.h"
#include <memory>

namespace goldnav {
enum EditKind { Draw=0, AddNode, DeleteNode, MoveNode, Link, Unlink, BlockZone, RemoveZone,
                Undo, Discard, Save, Load, DuckOnly, RestoreHull, ResizeZone };
struct Edit
{
    int kind;
    Vec3 a,b;
    float radius;
};

class Editor
{
    std::vector<Edit> history, saved;
    bool Read(const std::string& file,uint32_t bsp,float cell,std::vector<Edit>& out);
public:
    bool Execute(Edit change,const NavGrid& base,const ICollisionWorld& world,
                 const ProbeConfig& probe,std::unique_ptr<NavGrid>& overlay,RiskZones& zones,
                 const std::string& file,uint32_t bsp,bool refresh=false);
    size_t Count() const { return history.size(); }
};
}
