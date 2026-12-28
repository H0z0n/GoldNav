#include "admin_commands.h"

#include <cstdlib>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <extdll.h>
#include <meta_api.h>
#include <util.h> // CMD_ARGC/CMD_ARGV

#include "core/goldnav_module.h"
#include "core/logger.h"
#include "core/config.h"
#include "platform/platform_time.h"

namespace goldnav {

namespace {

void Print(const char* fmt, ...)
{
    char line[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    SERVER_PRINT(line);
}

void Cmd_MapEdit()
{
    // Server console only. No paths or command strings come from players.
    if (CMD_ARGC()!=9) { Print("usage: goldnav_edit op x y z x2 y2 z2 radius\n"); return; }
    float values[8]{};
    for (int i=0;i<8;++i)
    {
        char* end=nullptr;
        auto* arg=CMD_ARGV(i+1);
        values[i]=std::strtof(arg,&end);
        if (end==arg || *end || !std::isfinite(values[i]) || std::fabs(values[i])>16384) return;
    }
    int op=int(values[0]);
    if (op<1 || op>ResizeZone || values[0]!=op) return;
    bool ok=GoldNavModule::Instance().EditMap({op,{values[1],values[2],values[3]},
        {values[4],values[5],values[6]},values[7]});
    Print("[GoldNav] edit %d %s\n",op,ok?"ok":"rejected");
}

void Cmd_ClearCache()
{
    GoldNavModule::Instance().ClearDiskCache();
}

void Cmd_GoldNavRebuild()
{
    GoldNavModule::Instance().RequestRebuild();
}

void Cmd_GoldNavStatus()
{
    GoldNavModule& module = GoldNavModule::Instance();

    static const char* const kLayerNames[] = { "point", "32x32 (ducking/standing)", "64x64 (large)" };

    Print("[GoldNav] status: navReady=%d, entities being moved: %u\n",
          module.IsReady() ? 1 : 0, static_cast<unsigned>(module.AgentCount()));

    Print("  disk cache: enabled=%d bsp=%08x medium_loaded=%d\n", ConfigDiskCache(),module.MapChecksum(),
          module.Layer(NavLayer::Medium).loaded);
    const auto& q = module.Budget();
    double elapsed = PlatformNowMs()-q.start;
    Print("  queue: deferred=%u peak=%u wait_ms=%.3f max_wait_ms=%.3f paths_s=%.2f spent_ms=%.3f peak_ms=%.3f total_ms=%.2f\n",
          q.deferred,q.maximum,q.jobs?q.wait/q.jobs:0,q.longest,elapsed>0?q.paths*1000./elapsed:0,q.spent,q.peak,q.total);
    const auto& routes = module.Routes();
    Print("  route cache: %u hits=%u misses=%u invalidations=%u\n",
          static_cast<unsigned>(routes.Size()),routes.hits,routes.misses,routes.invalidations);
    Print("  dynamic objects: %u tracked, %u standing boxes in navmesh\n",
          static_cast<unsigned>(module.TrackedObjectCount()), static_cast<unsigned>(module.ObstacleCount()));

    for (size_t i = 0; i < static_cast<size_t>(NavLayer::Count); ++i)
    {
        const NavLayerData& layer = module.Layer(static_cast<NavLayer>(i));
        if (!layer.started)
        {
            Print("  layer %s: not built (builds on first use)\n", kLayerNames[i]);
            continue;
        }

        Print("  layer %s: %s, cell=%.0f, nodes=%u, columns=%u, expanded=%u, queued=%u%s\n",
              kLayerNames[i], layer.initialDone ? "ready" : "GENERATING", layer.Routing().CellSize(),
              static_cast<unsigned>(layer.Routing().NodeCount()), static_cast<unsigned>(layer.Routing().ColumnCount()),
              static_cast<unsigned>(layer.generator.ExpandedNodes()),
              static_cast<unsigned>(layer.generator.PendingNodes()),
              layer.generator.HitNodeLimit() ? " [node limit reached]" : "");
    }
}

void Cmd_GoldNavFindPath()
{
    // goldnav_findpath x1 y1 z1 x2 y2 z2 [hull]
    if (CMD_ARGC() < 7)
    {
        Print("[GoldNav] usage: goldnav_findpath x1 y1 z1 x2 y2 z2 [hull=2]  (hull: 0 point, 1 ducking, 2 standing, 3 large)\n");
        return;
    }

    const Vec3 from(
        static_cast<float>(std::atof(CMD_ARGV(1))),
        static_cast<float>(std::atof(CMD_ARGV(2))),
        static_cast<float>(std::atof(CMD_ARGV(3))));
    const Vec3 to(
        static_cast<float>(std::atof(CMD_ARGV(4))),
        static_cast<float>(std::atof(CMD_ARGV(5))),
        static_cast<float>(std::atof(CMD_ARGV(6))));
    const int hull = (CMD_ARGC() >= 8) ? std::atoi(CMD_ARGV(7)) : 2;

    std::vector<Vec3> path;
    const int repeat = CMD_ARGC() > 8 ? std::clamp(std::atoi(CMD_ARGV(8)),1,100) : 1;
    const double start = PlatformNowMs();
    bool found = false;
    for (int i=0; i<repeat; ++i)
        if (!(found = GoldNavModule::Instance().FindPath(from,to,hull,path))) break;
    if (repeat>1 && found) Print("[GoldNav] benchmark %d routes in %.3f ms\n",repeat,PlatformNowMs()-start);

    if (!found)
    {
        Print("[GoldNav] findpath: NOT FOUND (navmesh not ready or unreachable)\n");
        return;
    }

    float length = 0.0f;
    Vec3 prev = from;
    for (const Vec3& p : path)
    {
        length += Distance2D(prev, p);
        prev = p;
    }

    Print("[GoldNav] findpath: found, %u waypoints, length %.0f:\n", static_cast<unsigned>(path.size()), length);
    for (size_t i = 0; i < path.size(); ++i)
    {
        Print("  [%u] (%.1f, %.1f, %.1f)\n", static_cast<unsigned>(i), path[i].x, path[i].y, path[i].z);
    }
}

// goldnav_dump <file> [layer=1] — выгружает узлы слоя в бинарный файл (в папке игры)
// для внешнего просмотра/отладки. Формат: "GNAV1", float cellSize, u32 count, затем
// по узлу: float x,y,z; u8 variantMask, flags, wallDist[2]; u8 edgeType[8]; u32 edgeTarget[8].
void Cmd_GoldNavDump()
{
    if (CMD_ARGC() < 2)
    {
        Print("[GoldNav] usage: goldnav_dump <file> [layer=1]  (layer: 0 point, 1 32x32, 2 64x64)\n");
        return;
    }

    const int layerIndex = (CMD_ARGC() >= 3) ? std::atoi(CMD_ARGV(2)) : 1;
    if (layerIndex < 0 || layerIndex >= static_cast<int>(NavLayer::Count))
    {
        Print("[GoldNav] dump: bad layer\n");
        return;
    }

    const NavLayerData& layer = GoldNavModule::Instance().Layer(static_cast<NavLayer>(layerIndex));
    if (!layer.started)
    {
        Print("[GoldNav] dump: layer is not built\n");
        return;
    }

    char gameDir[256] = "";
    GET_GAME_DIR(gameDir);
    const std::string path = std::string(gameDir) + "/" + CMD_ARGV(1);

    FILE* file = std::fopen(path.c_str(), "wb");
    if (!file)
    {
        Print("[GoldNav] dump: cannot open %s\n", path.c_str());
        return;
    }

    const NavGrid& grid = layer.Routing();
    const float cellSize = grid.CellSize();
    const uint32_t count = static_cast<uint32_t>(grid.NodeCount());

    std::fwrite("GNAV1", 1, 5, file);
    std::fwrite(&cellSize, sizeof(cellSize), 1, file);
    std::fwrite(&count, sizeof(count), 1, file);

    for (uint32_t id = 0; id < count; ++id)
    {
        const NavNode& node = grid.Node(id);
        const float pos[3] = { node.pos.x, node.pos.y, node.pos.z };
        const uint8_t meta[4] = { node.variantMask, node.flags, node.wallDist[0], node.wallDist[1] };
        std::fwrite(pos, sizeof(pos), 1, file);
        std::fwrite(meta, sizeof(meta), 1, file);
        std::fwrite(node.edgeType, 1, kNavDirCount, file);
        std::fwrite(node.edgeTarget, sizeof(uint32_t), kNavDirCount, file);
    }

    std::fclose(file);
    Print("[GoldNav] dump: %u nodes written to %s\n", count, path.c_str());
}

} // namespace

void RegisterAdminCommands()
{
    REG_SVR_COMMAND("goldnav_edit", Cmd_MapEdit);
    REG_SVR_COMMAND("goldnav_cache_clear", Cmd_ClearCache);
    REG_SVR_COMMAND("goldnav_cache_info", Cmd_GoldNavStatus);
    REG_SVR_COMMAND("goldnav_rebuild", Cmd_GoldNavRebuild);
    REG_SVR_COMMAND("goldnav_status", Cmd_GoldNavStatus);
    REG_SVR_COMMAND("goldnav_stats", +[]() {
        int n[5];
        float ms;
        GoldNav_GetStats(n, &ms);
        Print("[GoldNav] moving=%d pending=%d following=%d nodes=%d paths=%d avg_frame=%.3f ms\n",
              n[0],n[1],n[2],n[3],n[4],ms);
    });
    REG_SVR_COMMAND("goldnav_findpath", Cmd_GoldNavFindPath);
    REG_SVR_COMMAND("goldnav_dump", Cmd_GoldNavDump);
}

} // namespace goldnav
