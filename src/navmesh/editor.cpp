#include "editor.h"
#include <cstdio>
#include <algorithm>

namespace goldnav {
namespace {
constexpr uint32_t magic=0x454e4747;
constexpr unsigned limit=256;
struct Header { uint32_t signature,version,bsp,count,crc; float cell; };
static_assert(sizeof(Edit)==32 && sizeof(Header)==24,"edit format");

uint32_t At(const NavGrid& grid,Vec3 point)
{
    int x,y;
    grid.WorldToCell(point,x,y);
    return grid.FindNodeInColumn(x,y,point.z,12);
}

void Disconnect(NavGrid& grid,uint32_t id,uint8_t keep)
{
    auto& n=grid.Node(id);
    n.variantMask &= keep;
    for (int d=0; d<8; ++d)
    {
        if (!(n.edgeMask[d]&keep)) grid.SetEdge(id,d,kInvalidNodeId,0,kEdgeNone);
        else n.edgeMask[d]&=keep;
        int back=NavOppositeDir(d);
        for (auto j=grid.ColumnHead(n.gx+kNavDirDx[d],n.gy+kNavDirDy[d]); j!=kInvalidNodeId;
             j=grid.Node(j).nextInColumn)
        {
            auto& b=grid.Node(j);
            if (b.edgeTarget[back]!=id) continue;
            if (!(b.edgeMask[back]&keep)) grid.SetEdge(j,back,kInvalidNodeId,0,kEdgeNone);
            else b.edgeMask[back]&=keep;
        }
    }
}

bool Add(NavGrid& g,const ICollisionWorld& world,const ProbeConfig& cfg,Vec3 p)
{
    int x,y;
    g.WorldToCell(p,x,y);
    Vec3 feet;
    if (!DropToFloor(world,Vec3(g.CellCenter(x),g.CellCenter(y),p.z+4),HullIndex::Ducking,16,cfg,feet)
        || !HullFits(world,feet,HullIndex::Ducking)) return false;
    auto id=At(g,feet);
    uint8_t mask=HullFits(world,feet,HullIndex::Standing) ? 3 : 1;
    if (id!=kInvalidNodeId)
    {
        if (g.Node(id).variantMask) return false;
        g.Node(id).variantMask=mask;
        return true;
    }
    if (g.NodeCount()>=400000 || world.PointContents(feet+Vec3(0,0,1))!=NavContents::Empty) return false;
    id=g.AddNode(x,y,feet.z,mask,0);
    g.Node(id).expanded=true;
    return true;
}

bool Apply(const Edit& e,NavGrid& g,const ICollisionWorld& world,const ProbeConfig& cfg,
           std::vector<RiskZones::Sphere>& zones)
{
    if (!(e.a.LengthSq()<=1e9f && e.b.LengthSq()<=1e9f && std::isfinite(e.radius))) return false;
    if (e.kind==BlockZone || e.kind==RemoveZone || e.kind==ResizeZone)
    {
        if (e.kind!=RemoveZone && !(e.radius>=4 && e.radius<=1024)) return false;
        if (e.kind==BlockZone)
        {
            if (zones.size()>=32) return false;
            zones.push_back({e.a,e.radius});
            return true;
        }
        auto found=zones.end();
        float nearest=1e9f;
        for (auto it=zones.begin(); it!=zones.end(); ++it)
        {
            float distance=Distance(e.a,it->center);
            if (distance<=it->radius && distance<nearest) { found=it; nearest=distance; }
        }
        if (found==zones.end()) return false;
        if (e.kind==RemoveZone) zones.erase(found);
        else found->radius=e.radius;
        return true;
    }
    if (e.kind==AddNode) return Add(g,world,cfg,e.a);
    auto a=At(g,e.a);
    if (a==kInvalidNodeId || !g.Node(a).variantMask) return false;
    if (e.kind==DeleteNode || e.kind==MoveNode)
    {
        if (e.kind==MoveNode && !Add(g,world,cfg,e.b)) return false;
        Disconnect(g,a,0);
        return true;
    }
    if (e.kind==DuckOnly)
    {
        if (!(g.Node(a).variantMask&1)) return false;
        Disconnect(g,a,1);
        return true;
    }
    if (e.kind==RestoreHull)
    {
        if (!HullFits(world,g.Node(a).pos,HullIndex::Standing)) return false;
        g.Node(a).variantMask|=2;
        return true;
    }
    if (e.kind!=Link && e.kind!=Unlink) return false;
    auto b=At(g,e.b);
    if (b==kInvalidNodeId || !g.Node(b).variantMask) return false;
    auto& n=g.Node(a);
    auto& m=g.Node(b);
    int d=NavDirFromDelta(m.gx-n.gx,m.gy-n.gy);
    if (d<0) return false;
    int back=NavOppositeDir(d);
    if (e.kind==Unlink)
    {
        if (n.edgeTarget[d]!=b && m.edgeTarget[back]!=a) return false;
        if (n.edgeTarget[d]==b) g.SetEdge(a,d,kInvalidNodeId,0,kEdgeNone);
        if (m.edgeTarget[back]==a) g.SetEdge(b,back,kInvalidNodeId,0,kEdgeNone);
        return true;
    }
    if ((n.edgeMask[d] && n.edgeTarget[d]!=b) || (m.edgeMask[back] && m.edgeTarget[back]!=a)) return false;
    uint8_t mask=n.variantMask&m.variantMask;
    for (int i=0;i<2;++i)
    {
        auto hull=g.Spec().variants[i];
        auto walk=[&](Vec3 from,Vec3 to) {
            auto p=ProbeMove(world,from,to.x,to.y,hull,cfg);
            return p.kind==ProbeKind::Walk && std::fabs(p.feet.z-to.z)<2;
        };
        if (!walk(n.pos,m.pos) || !walk(m.pos,n.pos)) mask &= ~VariantBit(i);
    }
    if (!mask) return false;
    g.SetEdge(a,d,b,mask,kEdgeWalk);
    g.SetEdge(b,back,a,mask,kEdgeWalk);
    return true;
}
}

bool Editor::Read(const std::string& file,uint32_t bsp,float cell,std::vector<Edit>& out)
{
    std::unique_ptr<FILE,decltype(&std::fclose)> f(std::fopen(file.c_str(),"rb"),std::fclose);
    Header h{};
    if (!f || std::fread(&h,sizeof(h),1,f.get())!=1 || h.signature!=magic || h.version!=1 ||
        h.bsp!=bsp || h.cell!=cell || h.count>limit) return false;
    out.resize(h.count);
    return (!h.count || std::fread(out.data(),sizeof(Edit),h.count,f.get())==h.count) &&
           std::fgetc(f.get())==EOF && Checksum(out.data(),out.size()*sizeof(Edit))==h.crc;
}

bool Editor::Execute(Edit change,const NavGrid& base,const ICollisionWorld& world,
                     const ProbeConfig& probe,std::unique_ptr<NavGrid>& overlay,RiskZones& zones,
                     const std::string& file,uint32_t bsp,bool refresh)
{
    auto next=history;
    if (!refresh) switch (change.kind)
    {
        case Save:
        {
            size_t bytes=history.size()*sizeof(Edit);
            Header h{magic,1,bsp,uint32_t(history.size()),Checksum(history.data(),bytes),base.CellSize()};
            if (file.empty() || !AtomicWrite(file,&h,sizeof(h),history.data(),bytes)) return false;
            saved=history;
            return true;
        }
        case Load:
            if (file.empty() || !Read(file,bsp,base.CellSize(),next)) return false;
            break;
        case Undo:
            if (next.empty()) return false;
            next.pop_back();
            break;
        case Discard: next=saved; break;
        default:
            if (next.size()>=limit) return false;
            next.push_back(change);
    }
    std::unique_ptr<NavGrid> copy;
    std::vector<RiskZones::Sphere> blocked;
    if (!next.empty())
    {
        copy=std::make_unique<NavGrid>(base);
        for (const auto& e : next)
            if (!Apply(e,*copy,world,probe,blocked) && !refresh) return false;
        copy->ComputeClearance();
    }
    if (change.kind==Load) saved=next;
    history.swap(next);
    overlay.swap(copy);
    zones.forbidden.swap(blocked);
    return true;
}
}
