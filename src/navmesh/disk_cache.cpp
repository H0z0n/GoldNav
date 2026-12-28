#include "disk_cache.h"
#include <array>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cerrno>
#include <memory>
#include <sys/stat.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#else
#include <unistd.h>
#endif

namespace goldnav {
namespace {
// Little-endian x86. Fixed numeric records only, no runtime pointers or bools.
struct Header {
    uint32_t magic,version,bsp,geometry,layer,count,crc;
    float cell,step,drop,jump,slope,fine;
};
struct Record {
    int32_t x,y;
    float z;
    uint32_t target[8];
    uint8_t mask[8],type[8],height[8],variants,flags,clearance[2];
};
static_assert(sizeof(Header)==52 && sizeof(Record)==72, "cache format");
Header Expected(const NavGrid& grid,const NavGenConfig& c,uint32_t bsp,uint32_t geometry)
{
    return {0x434e4747,1,bsp,geometry,uint32_t(grid.Layer()),0,0,c.cellSize,c.probe.stepHeight,
            c.probe.maxDrop,c.maxJump,c.probe.minGroundNormalZ,c.probe.fineStep};
}
using File = std::unique_ptr<FILE,decltype(&std::fclose)>;
}

uint32_t Checksum(const void* data, size_t size, uint32_t previous)
{
    static const auto table = [] {
        std::array<uint32_t,256> t{};
        for (uint32_t i=0;i<256;++i)
        {
            uint32_t v=i;
            for (int k=0;k<8;++k) v=(v>>1)^((v&1)?0xedb88320u:0);
            t[i]=v;
        }
        return t;
    }();
    auto p=static_cast<const uint8_t*>(data);
    uint32_t v=~previous;
    while (size--) v=table[(v^*p++)&255]^(v>>8);
    return ~v;
}

bool FileChecksum(const std::string& path, uint32_t& result)
{
    File f(std::fopen(path.c_str(),"rb"),std::fclose);
    if (!f) return false;
    std::array<uint8_t,16384> buf;
    result=0;
    size_t total=0;
    while (size_t n=std::fread(buf.data(),1,buf.size(),f.get()))
    {
        total+=n;
        if (total>512u*1024*1024) return false;
        result=Checksum(buf.data(),n,result);
    }
    return total>0 && !std::ferror(f.get());
}

bool ValidMapName(const std::string& name)
{
    return !name.empty() && name.size()<=64 &&
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos;
}

bool MakeCacheDir(const std::string& path)
{
#ifdef _WIN32
    return _mkdir(path.c_str())==0 || errno==EEXIST;
#else
    return mkdir(path.c_str(),0755)==0 || errno==EEXIST;
#endif
}

bool SaveGrid(const std::string& file,const NavGrid& grid,const NavGenConfig& c,uint32_t bsp,uint32_t geometry)
{
    if (!grid.NodeCount() || grid.NodeCount()>400000 || grid.NodeCount()>c.maxNodes) return false;
    Header h=Expected(grid,c,bsp,geometry);
    h.count=uint32_t(grid.NodeCount());
    std::vector<Record> records(h.count);
    for (uint32_t i=0;i<h.count;++i)
    {
        const auto& n=grid.Node(i);
        auto& r=records[i];
        if (n.revalidate || !n.expanded || !n.variantMask) return false;
        r.x=n.gx; r.y=n.gy; r.z=n.pos.z;
        r.variants=n.variantMask; r.flags=n.flags;
        std::memcpy(r.target,n.edgeTarget,sizeof(r.target));
        std::memcpy(r.mask,n.edgeMask,8);
        std::memcpy(r.type,n.edgeType,8);
        std::memcpy(r.height,n.edgeHeight,8);
        std::memcpy(r.clearance,n.wallDist,2);
        // Generator can retain a target after the last hull variant is filtered out.
        for (int d=0;d<8;++d)
            if (!r.mask[d]) { r.target[d]=kInvalidNodeId; r.type[d]=kEdgeNone; r.height[d]=0; }
    }
    h.crc=Checksum(records.data(),records.size()*sizeof(Record));
    return AtomicWrite(file,&h,sizeof(h),records.data(),records.size()*sizeof(Record));
}

bool AtomicWrite(const std::string& file,const void* header,size_t bytes,const void* data,size_t size)
{
#ifdef _WIN32
    auto pid=GetCurrentProcessId();
#else
    auto pid=getpid();
#endif
    std::string tmp=file+"."+std::to_string(pid)+".tmp";
    File f(std::fopen(tmp.c_str(),"wbx"),std::fclose);
    if (!f) return false;
    bool ok=std::fwrite(header,1,bytes,f.get())==bytes &&
            (!size || std::fwrite(data,1,size,f.get())==size);
    if (std::fclose(f.release())!=0) ok=false;
#ifdef _WIN32
    if (ok) ok=MoveFileExA(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
#else
    if (ok) ok=std::rename(tmp.c_str(),file.c_str())==0;
#endif
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

bool LoadGrid(const std::string& file,NavGrid& grid,const NavGenConfig& c,uint32_t bsp,uint32_t geometry)
{
    File f(std::fopen(file.c_str(),"rb"),std::fclose);
    if (!f) return false;
    Header h{},expected=Expected(grid,c,bsp,geometry);
    if (std::fread(&h,sizeof(h),1,f.get())!=1 || !h.count || h.count>400000 || h.count>c.maxNodes) return false;
    expected.count=h.count; expected.crc=h.crc;
    if (std::memcmp(&h,&expected,sizeof(h)) || std::fseek(f.get(),0,SEEK_END) ||
        std::ftell(f.get())!=long(sizeof(h)+h.count*sizeof(Record)) || std::fseek(f.get(),sizeof(h),SEEK_SET)) return false;
    std::vector<Record> records(h.count);
    if (std::fread(records.data(),sizeof(Record),h.count,f.get())!=h.count ||
        Checksum(records.data(),h.count*sizeof(Record))!=h.crc) return false;
    const int allowed=(1<<grid.Spec().variantCount)-1;
    NavGrid next;
    next.Initialize(grid.Layer(),h.cell);
    for (uint32_t i=0;i<h.count;++i)
    {
        const auto& r=records[i];
        if (!r.variants || (r.variants&~allowed) || (r.flags&~3) ||
            !(std::fabs(r.z)<=c.maxCoord && std::fabs(next.CellCenter(r.x))<=c.maxCoord &&
              std::fabs(next.CellCenter(r.y))<=c.maxCoord) ||
            r.clearance[0]>kMaxWallDist || r.clearance[1]>kMaxWallDist) return false;
        auto id=next.AddNode(r.x,r.y,r.z,r.variants,r.flags);
        auto& n=next.Node(id);
        n.expanded=true;
        std::memcpy(n.wallDist,r.clearance,2);
        for (int d=0;d<8;++d)
        {
            if (!r.mask[d])
            {
                if (r.target[d]!=kInvalidNodeId || r.type[d]) return false;
                continue;
            }
            if (r.target[d]>=h.count || r.type[d]<kEdgeWalk || r.type[d]>kEdgeJump) return false;
            const auto& dest=records[r.target[d]];
            if ((r.mask[d]&~(r.variants&dest.variants)) || dest.x!=r.x+kNavDirDx[d] ||
                dest.y!=r.y+kNavDirDy[d]) return false;
            next.SetEdge(id,d,r.target[d],r.mask[d],r.type[d],NavDecodeHeight(r.height[d]));
        }
    }
    grid=std::move(next);
    return true;
}
}
