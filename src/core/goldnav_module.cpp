#include "goldnav_module.h"
#include "navmesh/disk_cache.h"
#include "metamod/debug_draw.h"
#include <cstdio>
#include "navmesh/nav_hull_defs.h"
#include "pathfollower/crowd.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <studio.h>
#include <meta_api.h>
#include <util.h> // ENTINDEX/INDEXENT

#include "logger.h"
#include "config.h"
#include "platform/platform_time.h"
#include "metamod/entity_follow_bridge.h"

namespace goldnav {

namespace {

constexpr int kMaxReplans = 6;            // подряд, без заметного продвижения между ними
constexpr float kReplanForgetTime = 4.0f; // столько спокойной ходьбы обнуляет счётчик
constexpr float kPendingTimeout = 30.0f;
constexpr float kTouchInterval = 0.25f;
constexpr float kTeleportDistance = 96.0f; // entity "переставили" извне
constexpr float kCloseEnoughToGoal = 32.0f;

Vec3 FromEngine(const Vector& v) { return Vec3(v.x, v.y, v.z); }

const char* LayerName(NavLayer layer)
{
    switch (layer)
    {
        case NavLayer::Point:  return "point";
        case NavLayer::Medium: return "32x32";
        case NavLayer::Large:  return "64x64";
        default:               return "?";
    }
}

} // namespace

GoldNavModule& GoldNavModule::Instance()
{
    static GoldNavModule instance;
    return instance;
}

bool GoldNavModule::IsValidEntity(const edict_t* ent)
{
    return ent && !ent->free && ent->pvPrivateData && !(ent->v.flags & FL_KILLME);
}

// --- Генерация навмеша ---

static uint32_t GeometrySignature()
{
    uint32_t crc = ConfigDynamicEnabled() ? 1 : 0;
    for (int i=gpGlobals->maxClients+1; i<gpGlobals->maxEntities; ++i)
    {
        const auto* e = INDEXENT(i);
        if (!e || e->free || !e->pvPrivateData || e->v.solid == SOLID_NOT ||
            e->v.solid == SOLID_TRIGGER || (e->v.flags & (FL_MONSTER|FL_KILLME))) continue;
        const auto& v=e->v;
        float fields[]={v.absmin.x,v.absmin.y,v.absmin.z,v.absmax.x,v.absmax.y,v.absmax.z,
                        v.angles.x,v.angles.y,v.angles.z,float(v.modelindex),float(v.solid)};
        crc=Checksum(fields,sizeof(fields),crc);
    }
    return crc;
}

void GoldNavModule::InitMapFiles()
{
    m_cachePrefix.clear();
    m_editFile.clear();
    m_editor = Editor();
    m_editorInitialized = false;
    m_bsp = 0;
    const std::string map = STRING(gpGlobals->mapname);
    if (!ValidMapName(map)) return;
    char dir[1024]{};
    g_engfuncs.pfnGetGameDir(dir);
    if (!dir[0]) return;
    std::string game(dir);
    if (!FileChecksum(game+"/maps/"+map+".bsp",m_bsp)) return;
    auto addons=game+"/addons";
    auto base=addons+"/goldnav";
    if (MakeCacheDir(addons) && MakeCacheDir(base) && MakeCacheDir(base+"/cache"))
        m_cachePrefix=base+"/cache/"+map+".goldnav.";
    if (MakeCacheDir(base+"/edits")) m_editFile=base+"/edits/"+map+".gne";
}

std::string GoldNavModule::GridFile(NavLayer layer) const
{
    return m_cachePrefix+std::to_string(static_cast<int>(layer))+".gnc";
}

bool GoldNavModule::EditMap(const Edit& change, edict_t* viewer, bool refresh)
{
    auto& layer = LayerMutable(NavLayer::Medium);
    if (!m_active || !layer.initialDone || !(change.a.LengthSq()<=1e9f && change.b.LengthSq()<=1e9f)) return false;
    if (!refresh && change.kind==Draw)
    {
        if (!IsValidEntity(viewer) || !(viewer->v.flags & FL_CLIENT)) return false;
        DrawEditor(viewer,change.a,change.b);
        return true;
    }
    if (!layer.generator.IsIdle()) return false;
    try
    {
        if (!m_editor.Execute(change,layer.grid,m_navWorld,layer.generator.Config().probe,
            layer.overlay,m_risks,m_editFile,m_bsp,refresh)) return false;
    }
    catch (const std::bad_alloc&) { return false; }
    if (change.kind!=Save)
    {
        m_routes.Clear();
        if (!refresh) m_navChanged=true;
    }
    if (!refresh) GOLDNAV_LOG_INFO("editor operation %d, %u records",change.kind,unsigned(m_editor.Count()));
    return true;
}

void GoldNavModule::ClearDiskCache()
{
    if (!m_active || m_cachePrefix.empty()) return;
    int removed=0;
    for (int i=0;i<int(NavLayer::Count);++i)
        if (std::remove(GridFile(NavLayer(i)).c_str())==0) ++removed;
    GOLDNAV_LOG_INFO("removed %d GoldNav layer files for current BSP",removed);
}

void GoldNavModule::StartLayer(NavLayerData& data, NavLayer layer)
{
    NavGenConfig config;
    config.cellSize = ConfigCellSize();
    config.probe.stepHeight = ConfigStepSize();
    config.probe.maxDrop = ConfigMaxDrop();
    config.maxJump = ConfigMaxJump();

    data.overlay.reset();
    data.generator.Begin(data.grid, m_navWorld, layer, config);
    data.started = true;
    data.initialDone = false;
    data.wasBusy = true;
    data.startedAtMs = PlatformNowMs();

    data.geometry = GeometrySignature();
    data.loaded = false;
    if (!m_rebuilding && ConfigDiskCache() && !m_cachePrefix.empty())
    {
        try { data.loaded = LoadGrid(GridFile(layer),data.grid,config,m_bsp,data.geometry); }
        catch (const std::bad_alloc&) { data.loaded=false; }
        if (data.loaded)
        {
            GOLDNAV_LOG_INFO("loaded cached layer %s in %.2f ms",LayerName(layer),PlatformNowMs()-data.startedAtMs);
            return;
        }
    }

    std::vector<Vec3> seeds;
    CollectSeedPoints(seeds);
    for (const auto& ladder : m_ladders)
    {
        Vec3 center = (ladder.mins + ladder.maxs) * 0.5f;
        const Vec3 size = ladder.maxs - ladder.mins;
        for (float offset : {-32.0f, 32.0f})
        {
            Vec3 side = center + (size.x < size.y ? Vec3(offset,0,0) : Vec3(0,offset,0));
            side.z = ladder.maxs.z + 8;
            seeds.push_back(side);
            side.z = ladder.mins.z + 18;
            seeds.push_back(side);
        }
    }

    size_t accepted = 0;
    for (const Vec3& seed : seeds)
    {
        if (data.generator.AddSeed(seed))
        {
            ++accepted;
        }
    }

    GOLDNAV_LOG_INFO("navmesh [%s] generation started: cell=%.0f, seeds %u/%u",
                     LayerName(layer), config.cellSize,
                     static_cast<unsigned>(accepted), static_cast<unsigned>(seeds.size()));
}

NavLayerData& GoldNavModule::EnsureLayer(NavLayer layer)
{
    NavLayerData& data = LayerMutable(layer);
    if (!data.started && m_active)
    {
        StartLayer(data, layer);
    }
    return data;
}

void GoldNavModule::TickGeneration()
{
    int busy = 0;
    for (NavLayerData& data : m_layers)
    {
        if (data.started && !data.generator.IsIdle())
        {
            ++busy;
        }
    }

    const double budget = static_cast<double>(ConfigGenerationBudgetMs());

    for (size_t i = 0; i < static_cast<size_t>(NavLayer::Count); ++i)
    {
        NavLayerData& data = m_layers[i];
        if (!data.started)
        {
            continue;
        }

        if (!data.generator.IsIdle())
        {
            data.wasBusy = true;
            data.generator.Tick(budget / (busy > 0 ? busy : 1));
        }

        if (data.generator.IsIdle() && data.wasBusy)
        {
            data.wasBusy = false;
            const double elapsed = PlatformNowMs() - data.startedAtMs;
            if (!data.initialDone)
            {
                data.initialDone = true;
                if (!data.loaded && ConfigDiskCache() && !m_cachePrefix.empty() && !data.generator.HitNodeLimit()
                    && data.geometry == GeometrySignature())
                {
                    bool saved=false;
                    try { saved=SaveGrid(GridFile(data.grid.Layer()),data.grid,data.generator.Config(),m_bsp,data.geometry); }
                    catch (const std::bad_alloc&) {}
                    GOLDNAV_LOG_INFO("disk cache layer %s: %s (generation %.2f ms)",
                        LayerName(data.grid.Layer()),saved ? "saved" : "not saved",elapsed);
                }
                GOLDNAV_LOG_INFO("navmesh [%s] ready: %u nodes in %u columns, %.1f s%s",
                                 LayerName(static_cast<NavLayer>(i)),
                                 static_cast<unsigned>(data.grid.NodeCount()),
                                 static_cast<unsigned>(data.grid.ColumnCount()), elapsed / 1000.0,
                                 data.generator.HitNodeLimit() ? " (node limit reached!)" : "");
            }
            else
            {
                // InvalidateRegion already marked the affected routes.
                if (ConfigDebugDrawEnabled())
                {
                    GOLDNAV_LOG_INFO("navmesh [%s] updated: %u nodes, %u obstacles", LayerName(static_cast<NavLayer>(i)),
                                     static_cast<unsigned>(data.grid.NodeCount()),
                                     static_cast<unsigned>(m_obstacles.Count()));
                }
            }
            if (data.grid.Layer()==NavLayer::Medium)
            {
                if (!m_editorInitialized)
                {
                    m_editorInitialized=true;
                    if (!m_editFile.empty()) EditMap({Load,{},{},0});
                }
                else if (m_editor.Count()) EditMap({},nullptr,true);
            }
        }
        else if (!data.generator.IsIdle() && data.initialDone && !data.wasBusy)
        {
            data.wasBusy = true;
        }
    }
}

void GoldNavModule::OnServerActivate()
{
    m_budget = PathBudget();
    m_budget.start = PlatformNowMs();
    m_paths = m_frames = 0;
    m_frameMs = 0;
    m_agents.clear();
    m_finished.clear();
    for (NavLayerData& data : m_layers)
    {
        data = NavLayerData();
    }

    m_obstacles.Clear();
    m_params.clear();
    m_risks.Clear();
    m_routes = RouteCache();
    m_navChanged = false;
    m_tracker.Reset();
    if (ConfigDynamicEnabled())
    {
        // Ящики и прочие стоящие entity должны попасть в навмеш уже при первичной генерации.
        m_tracker.InitialScan(m_obstacles, [this](int entIndex) { return IsBeingMoved(entIndex); });
    }

    m_ladders.clear();
    for (int i = 1; i < gpGlobals->maxEntities; ++i)
    {
        edict_t* e = INDEXENT(i);
        if (e && !e->free && e->v.classname && !std::strcmp(STRING(e->v.classname), "func_ladder"))
            m_ladders.push_back({FromEngine(e->v.absmin), FromEngine(e->v.absmax), i});
    }
    InitMapFiles();
    m_active = true;
    // Основной слой (хуллы 32x32) нужен почти всем — строим сразу. Остальные — по
    // первому запросу.
    EnsureLayer(NavLayer::Medium);
}

void GoldNavModule::OnServerDeactivate()
{
    m_active = false;
    m_obstacles.Clear();
    m_params.clear();
    m_risks.Clear();
    m_routes = RouteCache();
    m_tracker.Reset();
    m_agents.clear();
    m_finished.clear();
    for (NavLayerData& data : m_layers)
    {
        data = NavLayerData();
    }
}

void GoldNavModule::RequestRebuild()
{
    if (!m_active)
    {
        return;
    }

    m_routes.Clear();
    m_rebuilding = true;
    GOLDNAV_LOG_INFO("navmesh rebuild requested");
    for (size_t i = 0; i < static_cast<size_t>(NavLayer::Count); ++i)
    {
        if (m_layers[i].started)
        {
            StartLayer(m_layers[i], static_cast<NavLayer>(i));
        }
    }
    EnsureLayer(NavLayer::Medium);
    m_rebuilding = false;

    // Пути построены по старому графу — пусть идущие entity перепланируют.
    for (auto& entry : m_agents)
    {
        Agent& agent = entry.second;
        if (agent.state == GOLDNAV_STATE_MOVING || agent.state == GOLDNAV_STATE_PENDING)
        {
            agent.state = GOLDNAV_STATE_PENDING;
            agent.follow.Reset();
            agent.pendingTime = 0.0f;
            agent.startSeeded = false;
            agent.goalSeeded = false;
        }
    }
}

bool GoldNavModule::IsHullReady(int hullType)
{
    if (!m_active)
    {
        return false;
    }
    return EnsureLayer(LayerOfHull(ClampHullIndex(hullType))).initialDone;
}

// --- Динамические объекты и индивидуальные параметры entity ---

bool GoldNavModule::IsBeingMoved(int entIndex) const
{
    const auto it = m_agents.find(entIndex);
    return it != m_agents.end() &&
           (it->second.state == GOLDNAV_STATE_MOVING || it->second.state == GOLDNAV_STATE_PENDING);
}

void GoldNavModule::InvalidateRegion(const DirtyBox& box)
{
    m_routes.Invalidate(box);
    for (auto& entry : m_agents)
    {
        Agent& agent = entry.second;
        if (agent.state != GOLDNAV_STATE_MOVING || !agent.hasLastFeet) continue;
        Vec3 prev = agent.lastFeet;
        for (size_t i = agent.follow.currentIndex; i < agent.follow.path.size(); ++i)
        {
            Vec3 next = agent.follow.path[i];
            if (box.Intersects(prev, next))
            {
                if (agent.airborne || agent.follow.Action(agent.follow.currentIndex) != Traversal::Walk)
                    agent.replanOnLanding = true;
                else
                {
                    agent.state = GOLDNAV_STATE_PENDING;
                    agent.velocity = Vec3();
                }
                if (!agent.passageDeadline) agent.passageDeadline = gpGlobals->time + 3;
                agent.passageRetry = 0;
                break;
            }
            prev = next;
        }
    }
    for (NavLayerData& data : m_layers)
    {
        if (data.started)
        {
            data.generator.InvalidateRegion(box.mins, box.maxs);
        }
    }
}

void GoldNavModule::UpdateDynamicObjects()
{
    if (!ConfigDynamicEnabled() || !gpGlobals)
    {
        return;
    }

    m_dirty.clear();
    m_tracker.Update(gpGlobals->time, m_obstacles,
                     [this](int entIndex) { return IsBeingMoved(entIndex); }, m_dirty);

    for (const DirtyBox& box : m_dirty)
    {
        InvalidateRegion(box);
    }
}

const GoldNavModule::EntityParams* GoldNavModule::ParamsOf(const edict_t* ent) const
{
    if (!ent)
    {
        return nullptr;
    }
    const auto it = m_params.find(ENTINDEX(const_cast<edict_t*>(ent)));
    if (it == m_params.end() || it->second.serial != ent->serialnumber)
    {
        return nullptr; // параметры остались от entity, которая раньше занимала этот слот
    }
    return &it->second;
}

GoldNavModule::EntityParams* GoldNavModule::ParamsFor(edict_t* ent)
{
    if (!IsValidEntity(ent))
    {
        return nullptr;
    }
    EntityParams& params = m_params[ENTINDEX(ent)];
    if (params.serial != ent->serialnumber)
    {
        params = EntityParams();
        params.serial = ent->serialnumber;
    }
    return &params;
}

float GoldNavModule::JumpHeightOf(const edict_t* ent) const
{
    const EntityParams* params = ParamsOf(ent);
    if (!params || params->jumpHeight <= 0.0f)
    {
        return 0.0f;
    }
    // Выше, чем построены рёбра-прыжки, прыгать всё равно некуда.
    return std::min(params->jumpHeight, ConfigMaxJump());
}

int GoldNavModule::SetRisk(int id, const Vector* center, float radius, float penalty, bool blocked, float ttl)
{
    if (!gpGlobals) return 0;
    int result = center ? m_risks.Set(id, FromEngine(*center), radius, penalty, blocked, ttl, gpGlobals->time)
                        : (m_risks.Remove(id) ? id : 0);
    if (result) { m_routes.Clear(); m_navChanged = true; }
    return result;
}

void GoldNavModule::SetEntityJumpLength(edict_t* ent, float length)
{
    if (EntityParams* params = ParamsFor(ent))
        params->jumpLength = length > 0 ? std::min(length, 512.0f) : 0;
}

void GoldNavModule::SetRunSequence(edict_t* ent, int sequence)
{
    if (!IsValidEntity(ent) || !ent->v.modelindex || sequence < 0) return;
    auto it = m_agents.find(ENTINDEX(ent));
    if (it == m_agents.end() || it->second.serial != ent->serialnumber) return;
    auto* hdr = static_cast<studiohdr_t*>(g_engfuncs.pfnGetModelPtr(ent));
    if (hdr && std::memcmp(&hdr->id, "IDST", 4) == 0 && sequence < hdr->numseq)
    {
        const auto* sequences = reinterpret_cast<const mstudioseqdesc_t*>(
            reinterpret_cast<const char*>(hdr) + hdr->seqindex);
        const auto& seq = sequences[sequence];
        if (it->second.previousSequence != sequence)
            it->second.runFrame = 0;
        it->second.runSequence = sequence;
        it->second.runModel = ent->v.modelindex;
        it->second.runStride = FromEngine(seq.linearmovement).Length();
        it->second.sequenceRate = seq.numframes > 1 ? 256.0f * seq.fps / (seq.numframes - 1) : 0;
    }
}

bool GoldNavModule::SetAnimation(edict_t* ent, int slot, int sequence, const char* name, float rate)
{
    if (slot < 0 || slot >= GN_ANIM_COUNT || !std::isfinite(rate) || rate <= 0 ||
        !IsValidEntity(ent) || !ent->v.modelindex || ENTINDEX(ent) <= gpGlobals->maxClients) return false;
    auto* hdr = static_cast<studiohdr_t*>(g_engfuncs.pfnGetModelPtr(ent));
    if (!hdr || std::memcmp(&hdr->id, "IDST", 4)) return false;
    const auto* seq = reinterpret_cast<const mstudioseqdesc_t*>(
        reinterpret_cast<const char*>(hdr) + hdr->seqindex);
    if (name)
    {
        for (sequence = 0; sequence < hdr->numseq; ++sequence)
            if (!std::strncmp(seq[sequence].label, name, sizeof(seq[sequence].label))) break;
    }
    if (sequence < -1 || sequence >= hdr->numseq) return false;
    ParamsFor(ent)->automatic[slot] = false;
    auto& anim = ParamsFor(ent)->animations[slot];
    anim = Animation();
    if (sequence >= 0)
    {
        const auto& s = seq[sequence];
        anim.sequence = sequence;
        anim.model = ent->v.modelindex;
        anim.rate = rate;
        if (s.numframes > 1)
        {
            anim.fps = 256 * s.fps / (s.numframes - 1);
            anim.groundSpeed = FromEngine(s.linearmovement).Length() * s.fps / (s.numframes - 1);
        }
    }
    return true;
}

void GoldNavModule::Agent::Animate(edict_t* ent, bool running, int slot, float speed, float travel)
{
    const auto* params = GoldNavModule::Instance().ParamsOf(ent);
    Animation anim;
    float advance = -1;
    const bool holdCrouch = !running && params && params->crouched &&
        params->animations[GN_ANIM_CROUCH].sequence >= 0;
    if (holdCrouch) slot = GN_ANIM_CROUCH;
    if (running && slot == GN_ANIM_IDLE)
        slot = speed < 120 ? GN_ANIM_WALK : GN_ANIM_RUN;
    if (params && params->face && running && (slot == GN_ANIM_WALK || slot == GN_ANIM_RUN))
    {
        const float angle = ent->v.angles.y * 0.017453293f;
        const float x = velocity.x * std::cos(angle) + velocity.y * std::sin(angle);
        const float y = velocity.y * std::cos(angle) - velocity.x * std::sin(angle);
        const int dir = std::abs(y) > std::abs(x) ? (y > 0 ? GN_ANIM_LEFT : GN_ANIM_RIGHT)
                                                  : (x < 0 ? GN_ANIM_BACK : slot);
        if (params->animations[dir].sequence >= 0) slot = dir;
    }
    if (params) anim = params->animations[slot];
    if (holdCrouch) anim.rate = 0;
    if (running && (slot==GN_ANIM_WALK || slot==GN_ANIM_RUN || slot==GN_ANIM_CROUCH ||
                    slot==GN_ANIM_LEFT || slot==GN_ANIM_RIGHT || slot==GN_ANIM_BACK))
    {
        if (params && anim.sequence<0) { slot=GN_ANIM_RUN; anim=params->animations[slot]; }
        const bool overrideRun = runSequence>=0 && (slot==GN_ANIM_WALK || slot==GN_ANIM_RUN);
        if (overrideRun) anim={runSequence,runModel,sequenceRate,1,0};
        const bool sync=params && (params->syncGait>0 || (params->syncGait<0 && params->automatic[slot]));
        const float stride=overrideRun ? runStride : anim.fps>0 ? 256*anim.groundSpeed/anim.fps : 0;
        if (sync && stride>0.01f && anim.fps>0)
        {
            advance=256*travel/stride*anim.rate;
            const float dt=gpGlobals->frametime;
            anim.rate=dt>0 ? advance/(anim.fps*dt) : 0;
        }
        else if (!sync && anim.groundSpeed>1)
            anim.rate*=std::clamp(speed/anim.groundSpeed,0.35f,2.f);
    }
    if (anim.model != ent->v.modelindex || anim.sequence < 0)
    {
        if (savedSequence >= 0)
        {
            if (playing == runSequence) runFrame = ent->v.frame;
            ent->v.sequence = savedSequence;
            ent->v.frame = savedFrame;
            ent->v.framerate = savedRate;
            ent->v.animtime = gpGlobals->time;
            playing = savedSequence = -1;
        }
        return;
    }
    if (savedSequence < 0)
    {
        savedSequence = ent->v.sequence;
        savedRate = ent->v.framerate;
        savedFrame = ent->v.frame;
    }
    if (playing != anim.sequence || ent->v.sequence != playing)
    {
        if (playing == runSequence && playing >= 0) runFrame = ent->v.frame;
        ent->v.sequence = playing = anim.sequence;
        ent->v.frame = playing == runSequence ? runFrame : 0;
    }
    else
    {
        const float dt = std::max(0.0f, gpGlobals->time - ent->v.animtime);
        ent->v.frame = std::fmod(ent->v.frame + (advance>=0 ? advance : dt * anim.fps * anim.rate), 256.0f);
    }
    ent->v.framerate = anim.rate;
    ent->v.animtime = gpGlobals->time;
}

void GoldNavModule::Emit(int id, const Agent& a, int event, int other, float value)
{
    m_finished.push_back({id, a.serial, a.request, event, other, value});
}

bool GoldNavModule::SeekCover(edict_t* ent, edict_t* target, float radius, float timeout, float speed, int flags)
{
    if (!IsValidEntity(ent) || !IsValidEntity(target) || target == ent || ENTINDEX(target) <= 0 ||
        !(radius >= 32 && radius <= 4096 && timeout > 0 && timeout <= 3600 && speed >= 1 && speed <= 2000))
        return false;
    const auto feet = FromEngine(ent->v.origin) + ComputeEntityHull(ent).feetOffset;
    if (!MoveEntityTo(ent,feet,speed,GOLDNAV_HULL_AUTO,flags | GOLDNAV_MOVE_EXACT)) return false;
    auto& t = m_agents.at(ENTINDEX(ent)).tactic;
    t.target = ENTINDEX(target);
    t.serial = target->serialnumber;
    t.radius = radius;
    t.timeout = timeout;
    t.deadline = gpGlobals->time + timeout;
    return true;
}

bool GoldNavModule::RetreatFrom(edict_t* ent, edict_t* threat, float distance, float speed, bool strict, int flags)
{
    if (!IsValidEntity(ent) || !IsValidEntity(threat) || threat == ent || ENTINDEX(threat) <= 0 ||
        !(distance >= 16 && distance <= 4096 && speed >= 1 && speed <= 2000)) return false;
    Vec3 feet = FromEngine(ent->v.origin) + ComputeEntityHull(ent).feetOffset;
    if (!MoveEntityTo(ent,feet,speed,GOLDNAV_HULL_AUTO,flags | GOLDNAV_MOVE_EXACT)) return false;
    Retreat& r = m_agents.at(ENTINDEX(ent)).retreat;
    r.threat = ENTINDEX(threat);
    r.serial = threat->serialnumber;
    r.desired = distance;
    r.strict = strict;
    return true;
}

bool GoldNavModule::PatrolStart(edict_t* ent, const Vector* points, const float* waits,
                                int count, float speed, int mode, int flags)
{
    if (!points || !waits || count < 1 || count > 128 || mode < 0 || mode > 2 ||
        !(speed >= 1 && speed <= 2000)) return false;
    Patrol patrol;
    patrol.mode = mode;
    for (int i = 0; i < count; ++i)
    {
        Vec3 point = FromEngine(points[i]);
        if (!(point.LengthSq() <= 1e10f && waits[i] >= 0 && waits[i] <= 86400)) return false;
        patrol.stops.push_back({point, waits[i]});
    }
    if (!MoveEntityTo(ent, patrol.stops.front().feet, speed, GOLDNAV_HULL_AUTO, flags | GOLDNAV_MOVE_EXACT))
        return false;
    m_agents.at(ENTINDEX(ent)).patrol = std::move(patrol);
    return true;
}

bool GoldNavModule::PatrolPause(edict_t* ent, bool paused)
{
    if (!IsValidEntity(ent)) return false;
    auto it = m_agents.find(ENTINDEX(ent));
    if (it == m_agents.end() || it->second.serial != ent->serialnumber ||
        it->second.patrol.stops.empty()) return false;
    it->second.patrol.paused = paused;
    return true;
}

bool GoldNavModule::SetAcceleration(edict_t* ent, float accel, float brake)
{
    if (!((accel == 0 && brake == 0) ||
          (accel >= 1 && accel <= 100000 && brake >= 1 && brake <= 100000))) return false;
    auto* p = ParamsFor(ent);
    if (!p) return false;
    p->acceleration = accel;
    p->braking = brake;
    return true;
}

#include "motion.inl"
#include "map_actions.inl"

bool GoldNavModule::SetAutoCrouch(edict_t* ent, bool enabled)
{
    if (!IsValidEntity(ent) || ENTINDEX(ent) <= gpGlobals->maxClients) return false;
    auto* p = ParamsFor(ent);
    if (enabled && !p->crouched)
    {
        const auto& v = ent->v;
        if ((v.flags & FL_DUCKING) || (v.solid != SOLID_BBOX && v.solid != SOLID_SLIDEBOX) ||
            v.mins.x != -16 || v.mins.y != -16 || v.maxs.x != 16 || v.maxs.y != 16 ||
            v.maxs.z - v.mins.z != 72) return false;
        p->originalMins = v.mins;
        p->originalMaxs = v.maxs;
    }
    p->autoCrouch = enabled;
    auto it = m_agents.find(ENTINDEX(ent));
    Agent* a = it != m_agents.end() && it->second.serial == ent->serialnumber ? &it->second : nullptr;
    if (!enabled) UpdatePosture(ent, a, false);
    if (a && !a->special && a->state == GOLDNAV_STATE_MOVING) a->state = GOLDNAV_STATE_PENDING;
    return true;
}

void GoldNavModule::UpdatePosture(edict_t* ent, Agent* agent, bool walking)
{
    if (!ParamsOf(ent)) return;
    auto& p = *ParamsFor(ent);
    if (!p.autoCrouch && !p.crouched && !p.blend) return;
    Vector lo = p.originalMins;
    const float shift = PostureMinZ(lo.z,true) - lo.z;
    lo.z += shift * p.blend;
    Vector hi = p.originalMaxs;
    if (ent->v.mins != lo || ent->v.maxs.x != hi.x || ent->v.maxs.y != hi.y ||
        ent->v.maxs.z != (hi.z + (shift - 36) * p.blend))
    {
        // Another plugin took ownership of this hull.
        p.autoCrouch = p.crouched = false;
        p.blend = 0;
        return;
    }
    const Vec3 feet = FromEngine(ent->v.origin) + Vec3(0,0,lo.z);
    Vec3 ahead;
    if (walking && p.autoCrouch && agent && agent->follow.currentIndex < agent->follow.path.size())
    {
        Vec3 delta = agent->follow.path[agent->follow.currentIndex] - feet;
        delta.z = 0;
        ahead = delta.Normalized() * std::min(delta.Length(), 24.f);
    }
    auto clear = [&](bool duck, Vec3 offset) {
        Vector start(feet.x, feet.y, feet.z + (duck ? 18 : 36));
        Vector end = start + Vector(offset.x, offset.y, 0);
        TraceResult tr{};
        g_engfuncs.pfnTraceHull(start, end, dont_ignore_monsters, duck ? head_hull : human_hull, ent, &tr);
        return !tr.fAllSolid && !tr.fStartSolid && tr.flFraction == 1;
    };
    if (!p.crouched && !ahead.LengthSq() && !p.blend) return;
    const bool standing = clear(false, ahead);
    const bool want = WantCrouch(p.crouched || p.blend > 0, ahead.LengthSq() > 0, standing,
                   !standing && !p.crouched && clear(true, ahead));
    const float step = p.seconds > 0 ? std::max(0.001f,gpGlobals->frametime) / p.seconds : 1.f;
    float next = std::clamp(p.blend + (want ? step : -step),0.f,1.f);
    if (next == p.blend) return;
    p.blend = next;
    lo.z = p.originalMins.z + shift * next;
    hi.z += (shift - 36) * next;
    g_engfuncs.pfnSetSize(ent, lo, hi);
    Vector origin = ent->v.origin;
    origin.z = feet.z - lo.z;
    g_engfuncs.pfnSetOrigin(ent, origin);
    if ((next > 0 && next < 1) || want == p.crouched) return;
    if (p.crouched)
    {
        ent->v.flags &= ~FL_DUCKING;
        // A stopped agent may have been removed while waiting for headroom.
        const auto& duck = p.animations[GN_ANIM_CROUCH];
        if (duck.model == ent->v.modelindex && ent->v.sequence == duck.sequence && p.standingSequence >= 0)
        {
            ent->v.sequence = p.standingSequence;
            ent->v.frame = p.standingFrame;
            ent->v.framerate = p.standingRate;
            ent->v.animtime = gpGlobals->time;
        }
        p.standingSequence = -1;
    }
    else
    {
        const auto& idle = p.animations[GN_ANIM_IDLE];
        const bool hasIdle = idle.sequence >= 0 && idle.model == ent->v.modelindex;
        const bool saved = agent && agent->savedSequence >= 0;
        p.standingSequence = hasIdle ? idle.sequence : saved ? agent->savedSequence : ent->v.sequence;
        p.standingFrame = hasIdle ? 0 : saved ? agent->savedFrame : ent->v.frame;
        p.standingRate = hasIdle ? idle.rate : saved ? agent->savedRate : ent->v.framerate;
        ent->v.flags |= FL_DUCKING;
    }
    p.crouched = !p.crouched;
    if (agent) Emit(ENTINDEX(ent), *agent, GN_CROUCH_CHANGED, p.crouched);
}

bool GoldNavModule::SetCrowdOption(edict_t* ent, int option, float value)
{
    if (!std::isfinite(value) || !IsValidEntity(ent) || ENTINDEX(ent) <= gpGlobals->maxClients) return false;
    auto& p = *ParamsFor(ent);
    if (option == 0) p.avoidance = value != 0;
    else if (option == 1 && value >= 0 && value <= 256) p.space = value;
    else if (option == 3 && value >= 0 && value <= 100) p.pathPriority = int(value);
    else if (option == 2 && value >= 0 && value <= 100) p.priority = int(value);
    else return false;
    return true;
}

bool GoldNavModule::SurroundEntity(edict_t* ent, edict_t* target, float radius, float speed, int flags)
{
    if (!std::isfinite(radius) || radius < 1 || radius > 4096 ||
        !FollowEntity(ent,target,speed,4,flags)) return false;
    m_agents.at(ENTINDEX(ent)).radius = radius;
    return true;
}

bool GoldNavModule::JoinFormation(edict_t* ent, edict_t* leader, int shape, int role,
                                  float spacing, float speed, int flags)
{
    if (shape < 1 || shape > 4 || role < 0 || role > 255 || !(spacing >= 36 && spacing <= 256) ||
        !FollowEntity(ent,leader,speed,6,flags | GOLDNAV_MOVE_EXACT)) return false;
    auto& f = m_agents.at(ENTINDEX(ent)).formation;
    f.shape = shape;
    f.role = role;
    f.spacing = spacing;
    return true;
}

void GoldNavModule::UpdateFormations()
{
    std::unordered_map<int,std::vector<int>> groups;
    for (int id : m_updateOrder)
    {
        auto& a = m_agents.at(id);
        if (!a.formation.shape || !a.target || a.removeRequested) continue;
        auto* e = GoldNav_EdictByIndex(id);
        auto* leader = GoldNav_EdictByIndex(a.target);
        if (IsValidEntity(e) && e->serialnumber == a.serial && IsValidEntity(leader) &&
            leader->serialnumber == a.targetSerial) groups[a.target].push_back(id);
    }
    for (auto& group : groups)
    {
        auto* leader = GoldNav_EdictByIndex(group.first);
        const Vec3 center = FromEngine(leader->v.origin) + ComputeEntityHull(leader).feetOffset;
        const float yaw = leader->v.angles.y * 0.01745329252f;
        auto& ids = group.second;
        std::stable_sort(ids.begin(),ids.end(),[this](int a,int b) {
            return m_agents.at(a).formation.role < m_agents.at(b).formation.role;
        });
        bool narrow = false;
        int rank = 0;
        for (int id : ids)
        {
            auto& a = m_agents.at(id);
            auto& f = a.formation;
            f.rank = rank++;
            f.Record(center);
            if (f.shape == 1) continue;
            const auto hull = ComputeEntityHull(GoldNav_EdictByIndex(id)).hull;
            Vec3 desired = center + f.Offset(yaw);
            // Use the walkable corridor, not a sweep against our own moving members.
            const auto& grid = EnsureLayer(LayerOfHull(hull)).Routing();
            const int variant = VariantOfHull(hull);
            auto start = grid.FindNearestNode(center,variant,32,1.5f);
            auto end = grid.FindNearestNode(desired,variant,24,1.5f);
            if (start == kInvalidNodeId || end == kInvalidNodeId ||
                !grid.LineOfSight(start,end,variant,0) || m_risks.Cost(center,desired) < 0 ||
                m_risks.Cost(center,grid.Node(end).pos) < 0)
                narrow = true;
            else a.slotOffset = grid.Node(end).pos - center;
        }
        for (int id : ids)
        {
            auto& a = m_agents.at(id);
            auto& f = a.formation;
            if (narrow) f.narrowUntil = gpGlobals->time + 0.6f;
            bool compact = f.shape != 1 && gpGlobals->time < f.narrowUntil;
            if (compact != f.compact)
            {
                Emit(id,a,GN_FORMATION_COMPACT,compact);
                f.compact = compact;
                a.refresh = 0;
            }
            if (compact || f.shape == 1) a.slotOffset = f.Column(center,yaw)-center;
        }
    }
}

void GoldNavModule::UpdateCrowd()
{
    UpdateFormations();
    // Snapshot positions before moving anyone. Stable ordering also resolves ties in doorways.
    std::vector<CrowdBody> bodies;
    std::unordered_map<int,std::vector<size_t>> groups;
    std::unordered_map<int,int> ladderOwner;
    for (int id : m_updateOrder)
    {
        auto& a = m_agents.at(id);
        a.waitLadder = false;
        a.follow.congested = false;
        a.follow.steering = Vec3();
        a.follow.pace = 1;
        if (a.state != GOLDNAV_STATE_MOVING && a.state != GOLDNAV_STATE_PENDING) continue;
        auto* ent = GoldNav_EdictByIndex(id);
        if (!IsValidEntity(ent) || ent->serialnumber != a.serial) continue;
        const auto* p = ParamsOf(ent);
        const auto hull = ComputeEntityHull(ent);
        const bool avoid = p && p->avoidance >= 0 ? p->avoidance != 0 : (a.radius > 0 || a.formation.shape);
        if (a.radius > 0) groups[a.target].push_back(bodies.size());
        if (a.ladder) ladderOwner[a.ladder] = id;
        bodies.push_back({id, FromEngine(ent->v.origin)+hull.feetOffset, a.velocity,
                          std::max(p ? p->space : 36.0f,GetHullDef(hull.hull).halfWidth*2),
                          p ? p->priority : 0, avoid});
    }
    for (auto& group : groups)
    {
        auto* target = GoldNav_EdictByIndex(group.first);
        if (!IsValidEntity(target)) continue;
        const Vec3 center = FromEngine(target->v.origin) + ComputeEntityHull(target).feetOffset;
        auto& order = group.second;
        // Keep the cyclic order of the agents. Reserve valid positions before releasing a route.
        bool refresh = false;
        for (size_t i : order)
        {
            auto& a = m_agents.at(bodies[i].id);
            if (a.slotCount != order.size() || gpGlobals->time >= a.slotRetry) refresh = true;
        }
        if (!refresh) continue;
        std::sort(order.begin(),order.end(),[&](size_t i,size_t j){
            const Vec3 a = bodies[i].feet-center, b = bodies[j].feet-center;
            return std::atan2(a.y,a.x) < std::atan2(b.y,b.x);
        });
        const float tau = 6.2831853f;
        float sx = 0, sy = 0;
        for (size_t k=0;k<order.size();++k)
        {
            const auto& b = bodies[order[k]];
            const auto& a = m_agents.at(b.id);
            const Vec3 dir = a.slotValid ? a.slotOffset : b.feet-center;
            const float angle = std::atan2(dir.y,dir.x)-tau*k/order.size();
            sx += std::cos(angle);
            sy += std::sin(angle);
        }
        const float base = std::atan2(sy,sx);
        std::vector<std::pair<Vec3,float>> reserved;
        for (size_t k=0;k<order.size();++k)
        {
            const auto& b = bodies[order[k]];
            auto& a = m_agents.at(b.id);
            a.slotCount = order.size();
            a.slotRetry = gpGlobals->time + 0.45f;
            const auto hull = ComputeEntityHull(INDEXENT(b.id)).hull;
            const float angle = base + tau*k/order.size();
            a.slotValid = false;
            for (int attempt=0;attempt<36;++attempt)
            {
                const int j = attempt%12;
                const float theta = angle + ((j%2) ? 1 : -1)*((j+1)/2)*tau/12;
                const float radius = std::max(a.radius,b.space) + (attempt/12)*(b.space+12);
                const Vec3 offset(std::cos(theta)*radius,std::sin(theta)*radius,0);
                bool occupied = false;
                for (auto& slot : reserved)
                {
                    const auto d = slot.first-offset;
                    if (std::max(std::fabs(d.x),std::fabs(d.y)) < (b.space+slot.second)*0.5f)
                        occupied = true;
                }
                if (occupied) continue;
                Vec3 floor;
                if (!DropToFloor(m_navWorld,center+offset+Vec3(0,0,18),hull,54,ProbeConfig(),floor)) continue;
                HullTrace trace;
                m_navWorld.TraceHull(center+Vec3(0,0,1),floor+Vec3(0,0,1),HullIndex::Point,trace);
                if (!trace.Clear()) continue;
                a.slotOffset = floor-center;
                a.slotValid = true;
                reserved.emplace_back(offset,b.space);
                break;
            }
        }
    }
    for (auto& b : bodies)
    {
        if (!b.enabled) continue;
        auto& a = m_agents.at(b.id);
        auto& f = a.follow;
        if (a.holding || !f.active || f.currentIndex >= f.path.size() || f.Action(f.currentIndex)!=Traversal::Walk) continue;
        const size_t next = f.currentIndex+1;
        if (next < a.ladderIds.size() && a.ladderIds[next] && Distance2D(b.feet,f.path[f.currentIndex]) < 70)
        {
            const int ladder = a.ladderIds[next];
            if (!ladderOwner.emplace(ladder,b.id).second && ladderOwner[ladder]!=b.id)
            {
                a.waitLadder = true;
                continue;
            }
        }
        f.congested = bodies.size()>=32 && a.obstacle>0 && IsBeingMoved(a.obstacle);
        const auto steer = AvoidNeighbors(b,bodies,f.path[f.currentIndex],a.speed);
        if (steer.side.LengthSq() > 0)
        {
            auto dir = f.path[f.currentIndex]-b.feet;
            dir.z=0;
            const Vec3 test = b.feet+(dir.Normalized()+steer.side).Normalized()*24;
            // A sweep through a dense crowd can hit other NPCs repeatedly. Consult
            // the floor graph for steering only; GroundMove still traces the real hull.
            auto hull = ComputeEntityHull(INDEXENT(b.id)).hull;
            const auto& grid = Layer(LayerOfHull(hull)).Routing();
            const int variant = VariantOfHull(hull);
            int gx,gy;
            grid.WorldToCell(b.feet,gx,gy);
            auto start = grid.FindNodeInColumn(gx,gy,b.feet.z,8);
            grid.WorldToCell(test,gx,gy);
            auto end = grid.FindNodeInColumn(gx,gy,b.feet.z,8);
            if (start != kInvalidNodeId && end != kInvalidNodeId &&
                grid.LineOfSight(start,end,variant,0) && m_risks.Cost(b.feet,test)>=0)
                f.steering = steer.side;
            else if (bodies.size()<32)
            {
                ProbeConfig probe;
                probe.maxDrop = 0;
                if (ProbeMove(m_navWorld,b.feet,test.x,test.y,hull,probe).kind == ProbeKind::Walk)
                    f.steering = steer.side;
            }
        }
        f.pace = steer.pace;
    }
}

#include "ai.inl"

bool GoldNavModule::FollowEntity(edict_t* ent, edict_t* target, float speed, float distance, int flags)
{
    if (!IsValidEntity(target) || ent == target || ENTINDEX(target) <= 0 ||
        !std::isfinite(speed) || speed <= 0 || !std::isfinite(distance) || distance < 0) return false;
    if (!MoveEntityTo(ent, FromEngine(target->v.origin) + ComputeEntityHull(target).feetOffset,
                      speed, GOLDNAV_HULL_AUTO, flags)) return false;
    auto& a = m_agents.at(ENTINDEX(ent));
    a.radius = 0;
    a.target = ENTINDEX(target);
    a.pursuitSpeed = a.speed;
    a.targetSerial = target->serialnumber;
    a.stopDistance = distance;
    return true;
}

bool GoldNavModule::UpdateTarget(int id, edict_t* ent, Agent& a, const Vec3& feet, float dt)
{
    auto* target = GoldNav_EdictByIndex(a.target);
    if (!IsValidEntity(target) || target->serialnumber != a.targetSerial ||
        ((target->v.flags & FL_CLIENT) && target->v.deadflag != DEAD_NO))
    {
        Emit(id, a, GN_LOST, a.target);
        a.target = 0;
        FinishAgent(id, ent, a, GOLDNAV_STATE_FAILED);
        return false;
    }
    if (a.follow.Action(a.follow.currentIndex) != Traversal::Walk ||
        (a.mover.initialized && !a.mover.onGround && a.state == GOLDNAV_STATE_MOVING)) return true;
    const Vec3 center = FromEngine(target->v.origin) + ComputeEntityHull(target).feetOffset;
    if (a.radius > 0 && !a.slotValid)
    {
        HaltEntity(ent);
        a.velocity = Vec3();
        a.Animate(ent,false);
        return false;
    }
    Vec3 pos = center + (a.radius > 0 || a.formation.shape ? a.slotOffset : Vec3());
    if (a.horizon>0 && Distance2D(feet,center)>a.stopDistance)
    {
        Vec3 v=FromEngine(target->v.velocity);
        auto it=m_agents.find(a.target);
        if (it!=m_agents.end() && it->second.serial==a.targetSerial && IsBeingMoved(a.target))
            v=it->second.velocity;
        v.z=0;
        float lead=MeetingTime(center-feet,v,a.speed,a.horizon);
        if (lead>0)
        {
            const auto projected=center+v*lead;
            TraceResult tr{};
            Vector end=target->v.origin+Vector(v.x*lead,v.y*lead,0);
            g_engfuncs.pfnTraceLine(target->v.origin,end,ignore_monsters,target,&tr);
            if (tr.flFraction==1 && !tr.fStartSolid) pos=projected;
        }
    }
    const float dist = Distance(feet, pos);
    // Match the leader instead of repeatedly stopping and accelerating at the radius.
    a.pursuitSpeed = a.speed;
    const float gap = dist - a.stopDistance;
    if (gap < a.speed * 0.4f && std::fabs(feet.z-pos.z) <= ConfigStepSize())
        a.pursuitSpeed = std::min(a.speed, std::max(18.0f, gap * 5.0f));
    if (gap <= (a.holding ? 8.0f : 0.5f))
    {
        if (!a.holding)
        {
            HaltEntity(ent);
            a.follow = FollowState();
            a.holding = true;
            a.velocity = Vec3();
            a.state = GOLDNAV_STATE_MOVING;
        }
        if (a.radius > 0 && !(a.flags & GOLDNAV_MOVE_NO_TURN))
        {
            FollowStep idle;
            idle.feet = feet;
            idle.facing = (center-feet).Normalized();
            ApplyFollowStep(ent,ComputeEntityHull(ent),idle,a.mover,true,dt);
        }
        a.Animate(ent, false);
        return false;
    }
    a.refresh -= dt;
    a.retry -= dt;
    if (a.retry > 0) return false;
    if (a.holding || (a.refresh <= 0 && (Distance(a.goal, pos) > 12 || !a.follow.active)))
    {
        const Vec3 lead = FromEngine(target->v.velocity) * std::min(0.18f, dist / a.speed);
        a.goal = pos;
        if (dist > a.stopDistance + 64 && lead.Length() <= 64)
        {
            HullTrace trace;
            m_navWorld.TraceHull(pos, pos + lead, ComputeEntityHull(ent).hull, trace);
            if (trace.Clear()) a.goal = pos + lead;
        }
        a.goalSeeded = a.startSeeded = false;
        a.refresh = 0.2f;
        a.holding = false;
        a.state = GOLDNAV_STATE_PENDING;
    }
    return true;
}

bool GoldNavModule::GetMotion(edict_t* ent, Vector* velocity, Vector* next, float* remaining, int* bits) const
{
    if (!velocity || !next || !bits) return false;
    *velocity = *next = Vector(0,0,0);
    if (remaining) *remaining = 0;
    *bits = 0;
    if (!IsValidEntity(ent)) return false;
    auto it = m_agents.find(ENTINDEX(ent));
    if (it == m_agents.end() || it->second.serial != ent->serialnumber) return false;
    const Agent& a = it->second;
    *bits = (a.jumping ? 1 : 0) | (a.ladder ? 2 : 0) |
            (a.stuckUntil > gpGlobals->time ? 4 : 0) | (a.velocity.LengthSq() > 0.01f ? 8 : 0);
    *velocity = Vector(a.velocity.x,a.velocity.y,a.velocity.z);
    const auto& f = a.follow;
    if (!f.active || f.currentIndex >= f.path.size()) return false;
    const auto& p = f.path[f.currentIndex];
    *next = Vector(p.x,p.y,p.z);
    if (remaining)
    {
        *remaining = Distance(a.lastFeet,p);
        for (size_t i=f.currentIndex+1; i<f.path.size(); ++i)
            *remaining += Distance(f.path[i-1],f.path[i]);
        if (a.target) *remaining = std::max(0.0f,*remaining-a.stopDistance);
    }
    return true;
}

void GoldNavModule::GetStats(int* counts, float* avg) const
{
    if (!counts || !avg) return;
    std::fill(counts,counts+5,0);
    for (const auto& entry : m_agents)
    {
        const auto& a = entry.second;
        if (a.state == GOLDNAV_STATE_MOVING && !a.holding) ++counts[0];
        if (a.state == GOLDNAV_STATE_PENDING) ++counts[1];
        if (a.target) ++counts[2];
    }
    for (const auto& layer : m_layers) counts[3] += static_cast<int>(layer.Routing().NodeCount());
    counts[4] = m_paths;
    *avg = m_frames ? static_cast<float>(m_frameMs / m_frames) : 0;
}

void GoldNavModule::SetEntityJumpHeight(edict_t* ent, float height)
{
    if (EntityParams* params = ParamsFor(ent))
    {
        params->jumpHeight = height > 0.0f ? height : 0.0f;
    }
}

void GoldNavModule::SetEntityMaxDrop(edict_t* ent, float height)
{
    if (EntityParams* params = ParamsFor(ent))
    {
        params->maxDrop = height;
    }
}

// --- Поиск пути ---

PlanConfig GoldNavModule::MakePlanConfig(int flags, const edict_t* ent) const
{
    PlanConfig config;
    config.risks = &m_risks;
    config.probe.stepHeight = ConfigStepSize();
    config.probe.maxDrop = ConfigMaxDrop();
    config.cost.allowDrops = (flags & GOLDNAV_MOVE_NO_DROP) == 0;
    config.cost.maxJump = JumpHeightOf(ent);
    if (ent) config.ladders = m_ladders;

    const EntityParams* params = ParamsOf(ent);
    if (params) config.jumpLength = params->jumpLength;
    if (params && params->maxDrop >= 0.0f)
    {
        config.cost.maxDrop = params->maxDrop;
    }
    return config;
}

PlanResult GoldNavModule::PlanCached(const NavGrid& grid, const RouteKey& key, const PlanConfig& config)
{
    m_routes.Resize(ConfigRouteCache());
    PlanResult plan;
    if (m_routes.Lookup(key,grid,m_navWorld,config,gpGlobals->time,plan)) return plan;
    plan = m_planner.Plan(grid,&m_navWorld,key.from,key.to,key.hull,config);
    m_routes.Put(key,plan,grid.Revision(),gpGlobals->time);
    return plan;
}

bool GoldNavModule::FindPath(const Vec3& from, const Vec3& to, int hullType, std::vector<Vec3>& outPath)
{
    outPath.clear();
    if (!m_active)
    {
        return false;
    }

    const HullIndex hull = ClampHullIndex(hullType);
    NavLayerData& layer = EnsureLayer(LayerOfHull(hull));
    if (!layer.initialDone)
    {
        return false;
    }

    PlanConfig config = MakePlanConfig(0, nullptr);
    config.allowPartial = false;

    ++m_paths;
    PlanResult plan = PlanCached(layer.Routing(),RouteKey::Make(from,to,hull,config),config);
    if (plan.status == PlanStatus::NoStartNode || plan.status == PlanStatus::NoGoalNode)
    {
        // Рядом со стартом/целью навмеша нет — досеиваем туда; следующий запрос
        // (когда генерация дойдёт) уже найдёт путь.
        layer.generator.AddSeed(plan.status == PlanStatus::NoStartNode ? from : to);
        return false;
    }
    if (plan.status != PlanStatus::Found)
    {
        return false;
    }

    outPath.swap(plan.points);
    return true;
}

// --- Агенты ---

GoldNavModule::Agent* GoldNavModule::BeginAgent(edict_t* ent, int& outIndex)
{
    if (!m_active || !IsValidEntity(ent))
    {
        return nullptr;
    }

    outIndex = ENTINDEX(ent);
    if (outIndex <= 0)
    {
        return nullptr;
    }
    if (outIndex <= gpGlobals->maxClients || (ent->v.flags & FL_CLIENT))
    {
        // Игроков двигает их собственный код движения (usercmd/pmove) — подмена origin
        // на сервере ломала бы клиентское предсказание. Для ботов используйте
        // GoldNav_FindPath и ведите их своими командами.
        static bool warned = false;
        if (!warned)
        {
            warned = true;
            GOLDNAV_LOG_WARN("players/bots cannot be moved by GoldNav (entity #%d); use FindPath for them", outIndex);
        }
        return nullptr;
    }

    // Пока entity стояла, она сама числилась препятствием в навмеше. Теперь её ведём мы —
    // освобождаем её место и сразу (в пределах пары миллисекунд) перепроверяем узлы
    // вокруг, иначе путь пришлось бы искать "из-под ящика".
    DirtyBox freed;
    if (m_tracker.ForceRemove(outIndex, m_obstacles, freed))
    {
        InvalidateRegion(freed);
        for (NavLayerData& data : m_layers)
        {
            if (data.started && data.initialDone)
            {
                data.generator.Tick(3.0);
            }
        }
    }

    Agent& agent = m_agents[outIndex];
    // A following plugin may refresh its goal several times a second.
    const bool continuing = agent.serial == ent->serialnumber && agent.state == GOLDNAV_STATE_MOVING &&
                            agent.hasLastFeet && agent.mover.onGround;
    const Vec3 carry = continuing ? agent.follow.velocity : Vec3();
    if (agent.serial == ent->serialnumber && agent.special) ent->v.flags &= ~FL_ONGROUND;
    if (agent.serial == ent->serialnumber) agent.Animate(ent, false);
    const int previous = continuing && agent.runModel == ent->v.modelindex ? agent.runSequence : -1;
    const float phase = agent.runFrame;
    const double queued = agent.serial == ent->serialnumber && agent.state == GOLDNAV_STATE_PENDING ? agent.queuedAt : -1;
    agent = Agent();
    agent.queuedAt = queued;
    agent.request = ++m_request;
    agent.previousSequence = previous;
    agent.runFrame = phase;
    agent.follow.velocity = carry;
    agent.serial = ent->serialnumber;
    return &agent;
}

bool GoldNavModule::MoveEntityTo(edict_t* ent, const Vec3& goal, float speed, int hullType, int flags)
{
    // A moving target can change during a jump or a climb. Finish the crossing first.
    if (IsValidEntity(ent))
    {
        auto it = m_agents.find(ENTINDEX(ent));
        if (it != m_agents.end() && it->second.serial == ent->serialnumber &&
            it->second.state == GOLDNAV_STATE_MOVING &&
            it->second.follow.Action(it->second.follow.currentIndex) != Traversal::Walk)
        {
            Agent& current = it->second;
            current.formation = Formation();
            current.tactic = Tactic();
            current.retreat = Retreat();
            current.patrol = Patrol();
            current.target = 0;
            current.request = ++m_request;
            current.started = false;
            current.goal = goal;
            current.speed = speed > 1 ? speed : 1;
            current.flags = flags;
            current.hullType = hullType;
            current.goalSeeded = current.startSeeded = false;
            current.replanOnLanding = true;
            current.Animate(ent, false);
            current.runSequence = -1;
            return true;
        }
    }
    int index = 0;
    Agent* agent = BeginAgent(ent, index);
    if (!agent)
    {
        return false;
    }

    agent->goal = goal;
    agent->speed = speed > 1.0f ? speed : 1.0f;
    agent->hullType = hullType;
    agent->flags = flags;
    agent->state = GOLDNAV_STATE_PENDING;
    return true;
}

void GoldNavModule::SetEntityPath(edict_t* ent, const std::vector<Vec3>& path, float speed)
{
    if (path.empty())
    {
        return;
    }

    int index = 0;
    Agent* agent = BeginAgent(ent, index);
    if (!agent)
    {
        return;
    }

    agent->goal = path.back();
    agent->speed = speed > 1.0f ? speed : 1.0f;
    agent->hullType = GOLDNAV_HULL_AUTO;
    agent->flags = 0;
    agent->follow.SetPath(path);
    agent->follow.jumpHeight = JumpHeightOf(ent);
    agent->state = GOLDNAV_STATE_MOVING;
}

void GoldNavModule::StopEntity(edict_t* ent)
{
    if (!ent)
    {
        return;
    }

    const int index = ENTINDEX(ent);
    const auto it = m_agents.find(index);
    if (it == m_agents.end())
    {
        return;
    }

    if (it->second.serial != ent->serialnumber) return;
    UpdatePosture(ent, &it->second, false);
    it->second.Animate(ent, false);
    if (it->second.state == GOLDNAV_STATE_MOVING)
    {
        HaltEntity(ent);
        if (it->second.mover.initialized && !it->second.mover.onGround)
        {
            ent->v.flags &= ~FL_ONGROUND;
        }
    }

    if (m_updating)
    {
        // Нас позвали из обработчика Touch/колбэка посреди обхода агентов — удалять
        // запись сейчас нельзя, на неё могут держать ссылку выше по стеку.
        it->second.state = GOLDNAV_STATE_IDLE;
        it->second.follow.Reset();
        it->second.removeRequested = true;
    }
    else
    {
        m_agents.erase(it);
    }
}

int GoldNavModule::GetEntityState(edict_t* ent) const
{
    if (!ent)
    {
        return GOLDNAV_STATE_IDLE;
    }

    const auto it = m_agents.find(ENTINDEX(ent));
    if (it == m_agents.end() || it->second.serial != ent->serialnumber)
    {
        return GOLDNAV_STATE_IDLE;
    }
    return it->second.state;
}

void GoldNavModule::CollectActivePaths(std::vector<std::vector<Vec3>>& outPaths) const
{
    outPaths.clear();
    for (const auto& entry : m_agents)
    {
        const Agent& agent = entry.second;
        if (agent.state != GOLDNAV_STATE_MOVING || !agent.follow.active)
        {
            continue;
        }

        edict_t* ent = INDEXENT(entry.first);
        if (!IsValidEntity(ent))
        {
            continue;
        }

        std::vector<Vec3> points;
        points.push_back(FromEngine(ent->v.origin) + ComputeEntityHull(ent).feetOffset);
        for (size_t i = agent.follow.currentIndex; i < agent.follow.path.size(); ++i)
        {
            points.push_back(agent.follow.path[i]);
        }
        outPaths.push_back(points);
    }
}

void GoldNavModule::FinishAgent(int entIndex, edict_t* ent, Agent& agent, int state)
{
    if (agent.crossing.kind && state == GOLDNAV_STATE_ARRIVED && ent)
    {
        agent.crossing.phase=1;
        agent.state=GOLDNAV_STATE_MOVING;
        agent.follow.Reset();
        HaltEntity(ent);
        agent.Animate(ent,false);
        return;
    }
    agent.crossing=Crossing();
    if (ent) UpdatePosture(ent, &agent, false);
    if (ent) agent.Animate(ent, false);
    agent.state = state;
    agent.follow.Reset();
    if (ent)
    {
        HaltEntity(ent);
        // Бросили entity в воздухе — снимаем "стою на земле", чтобы её уронил движок
        // (пока вели, флаг держали мы сами, см. entity_follow_bridge.h).
        if (agent.mover.initialized && !agent.mover.onGround)
        {
            ent->v.flags &= ~FL_ONGROUND;
        }
    }
    agent.velocity = Vec3();
    agent.jumping = agent.airborne = false;
    agent.ladder = 0;
    if (agent.tactic.target)
    {
        auto& t = agent.tactic;
        if (state == GOLDNAV_STATE_ARRIVED && ent)
        {
            auto* enemy = GoldNav_EdictByIndex(t.target);
            const auto hull = ComputeEntityHull(ent);
            const Vec3 feet = FromEngine(ent->v.origin) + hull.feetOffset;
            if (IsValidEntity(enemy) && enemy->serialnumber == t.serial)
            {
                t.center = FromEngine(enemy->v.origin) + ComputeEntityHull(enemy).feetOffset;
                t.eye = t.center + Vec3(0,0,0.9f*(enemy->v.maxs.z-enemy->v.mins.z));
                if (!IsCovered(m_navWorld,t.eye,feet,GetHullDef(hull.hull).height))
                {
                    t.Reset();
                    agent.state = GOLDNAV_STATE_PENDING;
                    return;
                }
            }
            else
            {
                Emit(entIndex,agent,GN_COVER_RESULT,0);
                agent.tactic = Tactic();
                agent.state = GOLDNAV_STATE_FAILED;
                Emit(entIndex,agent,-1,agent.state);
                return;
            }
            t.holding = true;
            t.checkAt = 0;
            agent.state = GOLDNAV_STATE_MOVING;
            agent.holding = true;
            agent.pendingTime = 0;
            Emit(entIndex,agent,GN_COVER_RESULT,1);
            return;
        }
        Emit(entIndex,agent,GN_COVER_RESULT,0);
        agent.tactic = Tactic();
    }
    if (agent.retreat.threat)
    {
        const auto& r = agent.retreat;
        auto* threat = GoldNav_EdictByIndex(r.threat);
        if (state == GOLDNAV_STATE_ARRIVED && ent && IsValidEntity(threat) && threat->serialnumber == r.serial)
        {
            float range = Distance2D(FromEngine(ent->v.origin),FromEngine(threat->v.origin));
            if (range < r.desired && (r.strict || range <= r.initial + 4)) state = GOLDNAV_STATE_FAILED;
        }
        else state = GOLDNAV_STATE_FAILED;
        agent.state = state;
        Emit(entIndex,agent,GN_RETREAT_RESULT,state == GOLDNAV_STATE_ARRIVED);
        agent.retreat = Retreat();
    }
    if (!agent.patrol.stops.empty())
    {
        if (state == GOLDNAV_STATE_ARRIVED)
        {
            agent.patrol.Arrive();
            Emit(entIndex, agent, GN_PATROL_POINT, agent.patrol.index);
            agent.state = GOLDNAV_STATE_PENDING;
            agent.follow.velocity = Vec3();
            agent.pendingTime = 0;
            agent.replans = 0;
            return;
        }
        agent.patrol = Patrol();
    }
    if (agent.target)
    {
        agent.pendingTime = 0;
        agent.retry = 0.5f;
        agent.state = GOLDNAV_STATE_PENDING;
        agent.replans = 0;
        return;
    }
    Emit(entIndex, agent, -1, state);
}

void GoldNavModule::TryPlan(edict_t* ent, Agent& agent, const EntityHullInfo& hull)
{
    const double start = PlatformNowMs();
    if (!m_budget.Admit(agent.queuedAt,start))
    {
        agent.velocity = Vec3();
        return;
    }
    const int before = m_paths;
    PlanAgent(ent,agent,hull);
    m_budget.Charge(PlatformNowMs()-start,static_cast<unsigned>(m_paths-before));
}

void GoldNavModule::PlanAgent(edict_t* ent, Agent& agent, const EntityHullInfo& hull)
{
    const int entIndex = ENTINDEX(ent);

    // Каким хуллом планировать: заданным явно или тем, которым entity реально
    // сталкивается с миром.
    HullIndex planHull = hull.hull;
    if (agent.hullType >= 0 && agent.hullType < static_cast<int>(HullIndex::Count))
    {
        planHull = static_cast<HullIndex>(agent.hullType);
    }

    const auto* posture = ParamsOf(ent);
    if (posture && posture->autoCrouch && agent.hullType == GOLDNAV_HULL_AUTO)
        planHull = HullIndex::Ducking;
    NavLayerData& layer = EnsureLayer(LayerOfHull(planHull));
    // Граф ещё строится или прямо сейчас обновляется (дверь, ящик) — ждём согласованного
    // состояния: это доли секунды, а путь по наполовину обновлённому графу был бы случайным.
    if (!layer.initialDone || !layer.generator.IsIdle())
    {
        agent.state = GOLDNAV_STATE_PENDING;
        return;
    }

    const Vec3 feet = FromEngine(ent->v.origin) + hull.feetOffset;

    PlanConfig config = MakePlanConfig(agent.flags, ent);
    RiskZones personal;
    const bool adaptive = posture && posture->memory.Apply(personal,m_risks,gpGlobals->time);
    if (adaptive) config.risks=&personal;
    config.speed = agent.speed;
    config.gravity = ConfigGravity() * (ent->v.gravity > 0 ? ent->v.gravity : 1);
    auto& tactic = agent.tactic;
    if (tactic.target && !tactic.chosen)
    {
        const float height = std::max(1.f,GetHullDef(hull.hull).height);
        const Vec3 candidate = tactic.Candidate(tactic.sample);
        ++tactic.sample;
        auto node = layer.Routing().FindNearestNode(candidate,VariantOfHull(planHull),64,2);
        if (node != kInvalidNodeId)
        {
            Vec3 pos = layer.Routing().Node(node).pos;
            if ((Distance(pos,feet) <= tactic.radius && IsCovered(m_navWorld,tactic.eye,pos,height)))
            {
                config.allowPartial = false;
                ++m_paths;
                auto plan = m_planner.Plan(layer.Routing(),&m_navWorld,feet,pos,planHull,config);
                tactic.Consider(plan,m_risks,m_navWorld,height);
            }
        }
        if (tactic.sample < 24) return;
        if (tactic.best == 1e30f)
        {
            FinishAgent(entIndex,ent,agent,GOLDNAV_STATE_FAILED);
            return;
        }
        tactic.chosen = true;
        agent.goal = tactic.goal;
        return;
    }
    auto& retreat = agent.retreat;
    if (retreat.threat && !retreat.chosen)
    {
        auto* threat = GoldNav_EdictByIndex(retreat.threat);
        if (!IsValidEntity(threat) || threat->serialnumber != retreat.serial)
        {
            FinishAgent(entIndex,ent,agent,GOLDNAV_STATE_FAILED);
            return;
        }
        if (!retreat.sample)
        {
            retreat.origin = feet;
            retreat.danger = FromEngine(threat->v.origin);
            retreat.initial = Distance2D(feet,retreat.danger);
        }
        // At most one reachability test per agent per frame.
        config.allowPartial = false;
        Vec3 candidate = retreat.Candidate(retreat.sample++);
        auto node = layer.Routing().FindNearestNode(candidate,VariantOfHull(planHull),96,2);
        if (node != kInvalidNodeId)
        {
            ++m_paths;
            auto path = m_planner.Plan(layer.Routing(),&m_navWorld,feet,layer.Routing().Node(node).pos,planHull,config);
            retreat.Consider(path,m_risks);
        }
        if (retreat.sample < 14) return;
        if (retreat.best == -1e30f)
        {
            FinishAgent(entIndex,ent,agent,GOLDNAV_STATE_FAILED);
            return;
        }
        retreat.chosen = true;
        agent.goal = retreat.destination;
        return;
    }
    if (config.jumpLength > 0 && !agent.goalSeeded)
    {
        agent.goalSeeded = true;
        layer.generator.AddSeed(agent.goal);
        if (!layer.generator.IsIdle()) return;
    }
    ++m_paths;
    PlanResult plan = adaptive ? m_planner.Plan(layer.Routing(),&m_navWorld,feet,agent.goal,planHull,config)
        : PlanCached(layer.Routing(),RouteKey::Make(feet,agent.goal,planHull,config,
        FromEngine(ent->v.mins),FromEngine(ent->v.maxs),agent.flags,posture && posture->autoCrouch),config);
    if (plan.status != PlanStatus::Found && gpGlobals->time < agent.passageDeadline)
    {
        agent.passageRetry = gpGlobals->time + 0.25f;
        agent.state = GOLDNAV_STATE_PENDING;
        return;
    }
    agent.passageDeadline = agent.passageRetry = 0;

    if (plan.status == PlanStatus::NoStartNode || plan.status == PlanStatus::NoGoalNode)
    {
        // Навмеш сюда не дошёл (entity заспавнили на изолированном островке, цель в
        // неисследованной зоне) — досеиваем и ждём, пока генератор дорастит граф.
        bool& seeded = (plan.status == PlanStatus::NoStartNode) ? agent.startSeeded : agent.goalSeeded;
        if (!seeded)
        {
            seeded = true;
            layer.generator.AddSeed(plan.status == PlanStatus::NoStartNode ? feet : agent.goal);
        }

        if (layer.generator.IsIdle())
        {
            GOLDNAV_LOG_WARN("entity #%d: no navmesh near %s (%.0f %.0f %.0f)", entIndex,
                             plan.status == PlanStatus::NoStartNode ? "start" : "goal",
                             plan.status == PlanStatus::NoStartNode ? feet.x : agent.goal.x,
                             plan.status == PlanStatus::NoStartNode ? feet.y : agent.goal.y,
                             plan.status == PlanStatus::NoStartNode ? feet.z : agent.goal.z);
            FinishAgent(entIndex, ent, agent, GOLDNAV_STATE_FAILED);
        }
        else
        {
            agent.state = GOLDNAV_STATE_PENDING;
        }
        return;
    }

    if (plan.status == PlanStatus::Partial && !agent.goalSeeded)
    {
        // Цель недостижима по текущему графу. Возможно, граф туда просто ещё не дорос —
        // один раз досеиваем от цели и перепланируем, когда генератор закончит.
        agent.goalSeeded = true;
        layer.generator.AddSeed(agent.goal);
        if (!layer.generator.IsIdle())
        {
            agent.state = GOLDNAV_STATE_PENDING;
            return;
        }
    }

    if (!plan.HasPath() || (plan.status == PlanStatus::Partial && (agent.flags & GOLDNAV_MOVE_EXACT)))
    {
        FinishAgent(entIndex, ent, agent, GOLDNAV_STATE_FAILED);
        return;
    }

    agent.replanOnLanding = false;
    agent.follow.SetPath(plan.points);
    agent.follow.actions.swap(plan.actions);
    agent.ladderIds.swap(plan.ladderIds);
    if (agent.started) Emit(entIndex, agent, GN_REPLANNED);
    agent.follow.jumpHeight = config.cost.maxJump;
    agent.state = GOLDNAV_STATE_MOVING;
    agent.pendingTime = 0.0f;
}

void GoldNavModule::UpdateAgent(int entIndex, Agent& agent, float frameTime)
{
    if (agent.state != GOLDNAV_STATE_PENDING && agent.state != GOLDNAV_STATE_MOVING)
    {
        return;
    }

    edict_t* ent = INDEXENT(entIndex);
    if (!IsValidEntity(ent) || ent->serialnumber != agent.serial)
    {
        // Entity удалили (или слот уже занят другой) — молча забываем.
        agent.state = GOLDNAV_STATE_IDLE;
        agent.removeRequested = true;
        return;
    }

    EntityHullInfo hull = ComputeEntityHull(ent);
    const Vec3 feet = FromEngine(ent->v.origin) + hull.feetOffset;

    if (agent.crossing.kind && Cross(ent,agent,frameTime)) return;
    if (agent.special) return SpecialStep(ent,agent,frameTime);
    auto& t = agent.tactic;
    if (t.target && !agent.airborne && agent.follow.Action(agent.follow.currentIndex) == Traversal::Walk)
    {
        auto* enemy = GoldNav_EdictByIndex(t.target);
        const float now = gpGlobals->time;
        if (!IsValidEntity(enemy) || enemy->serialnumber != t.serial ||
            (!t.holding && now >= t.deadline))
        {
            FinishAgent(entIndex,ent,agent,GOLDNAV_STATE_FAILED);
            return;
        }
        if (!t.sample || now >= t.checkAt)
        {
            t.checkAt = now + 0.2f;
            Vec3 center = FromEngine(enemy->v.origin) + ComputeEntityHull(enemy).feetOffset;
            Vec3 eye = center + Vec3(0,0,0.9f*(enemy->v.maxs.z-enemy->v.mins.z));
            t.center = center;
            bool invalid = !IsCovered(m_navWorld,eye,t.holding ? feet : t.goal,GetHullDef(hull.hull).height);
            if (t.chosen && (invalid || m_risks.Cost(t.goal,t.goal) < 0))
            {
                if (t.holding) t.deadline = now + t.timeout;
                t.Reset();
                agent.holding = false;
                agent.state = GOLDNAV_STATE_PENDING;
                agent.follow.Reset();
                agent.startSeeded = agent.goalSeeded = false;
            }
            if (!t.sample) t.origin = feet;
            t.eye = eye;
        }
        if (t.holding) { agent.state = GOLDNAV_STATE_MOVING; return; }
    }
    if (agent.retreat.threat && !agent.airborne &&
        agent.follow.Action(agent.follow.currentIndex) == Traversal::Walk)
    {
        auto& r = agent.retreat;
        auto* source = GoldNav_EdictByIndex(r.threat);
        if (!IsValidEntity(source) || source->serialnumber != r.serial)
        {
            FinishAgent(entIndex,ent,agent,GOLDNAV_STATE_FAILED);
            return;
        }
        Vec3 danger = FromEngine(source->v.origin);
        if (Distance2D(feet,danger) >= r.desired)
        {
            FinishAgent(entIndex,ent,agent,GOLDNAV_STATE_ARRIVED);
            return;
        }
        if (r.sample && Distance2D(danger,r.danger) > 64)
        {
            r.chosen = false;
            r.sample = 0;
            r.best = -1e30f;
            agent.state = GOLDNAV_STATE_PENDING;
            agent.follow.Reset();
        }
    }
    auto& patrol = agent.patrol;
    if (!patrol.stops.empty() && !agent.airborne &&
        agent.follow.Action(agent.follow.currentIndex) == Traversal::Walk)
    {
        bool waiting = patrol.waiting;
        switch (patrol.Tick(frameTime))
        {
            case Patrol::Hold:
                if (agent.state == GOLDNAV_STATE_MOVING)
                {
                    HaltEntity(ent);
                    agent.follow.Reset();
                    agent.velocity = agent.follow.velocity = Vec3();
                    agent.state = GOLDNAV_STATE_PENDING;
                    agent.Animate(ent, false);
                    UpdatePosture(ent, &agent, false);
                }
                return;
            case Patrol::Done:
                patrol = Patrol();
                FinishAgent(entIndex, ent, agent, GOLDNAV_STATE_ARRIVED);
                return;
            case Patrol::Move:
                if (waiting)
                {
                    agent.goal = patrol.stops[patrol.index].feet;
                    agent.startSeeded = agent.goalSeeded = false;
                }
                break;
        }
    }
    if (agent.target && !UpdateTarget(entIndex, ent, agent, feet, frameTime)) return;

    if (agent.waitLadder)
    {
        agent.velocity = Vec3();
        agent.Animate(ent,false);
        return;
    }
    // Entity переставили извне (телепорт, плагин) — наше представление о её
    // положении и путь больше не годятся.
    if (agent.hasLastFeet && Distance(feet, agent.lastFeet) > kTeleportDistance)
    {
        agent.mover = MoverState();
        if (agent.state == GOLDNAV_STATE_MOVING)
        {
            agent.state = GOLDNAV_STATE_PENDING;
            agent.follow.Reset();
        }
    }

    if (agent.state == GOLDNAV_STATE_PENDING)
    {
        agent.pendingTime += frameTime;
        if (agent.pendingTime > kPendingTimeout)
        {
            GOLDNAV_LOG_WARN("entity #%d: gave up waiting for a path", entIndex);
            FinishAgent(entIndex, ent, agent, GOLDNAV_STATE_FAILED);
            return;
        }

        if (gpGlobals->time >= agent.passageRetry) TryPlan(ent, agent, hull);
        if (agent.state != GOLDNAV_STATE_MOVING)
        {
            agent.Animate(ent, false);
            agent.lastFeet = feet;
            agent.hasLastFeet = true;
            return;
        }
    }

    // --- Движение ---
    PathFollowerConfig& followerConfig = m_follower.Config();
    const auto* limits = ParamsOf(ent);
    followerConfig.accelerationLimit = limits ? limits->acceleration : 0;
    followerConfig.brakingLimit = limits ? limits->braking : 0;
    followerConfig.mover.stepHeight = ConfigStepSize();
    followerConfig.mover.gravity = ConfigGravity() * (ent->v.gravity != 0.0f ? ent->v.gravity : 1.0f);

    if (!agent.started)
    {
        Emit(entIndex, agent, GN_STARTED);
        agent.started = true;
    }


    if (!agent.airborne)
    {
        const bool wasCrouched = limits && limits->crouched;
        UpdatePosture(ent, &agent, true);
        if (limits && limits->blend > 0 && limits->blend < 1)
        {
            agent.velocity = Vec3();
            agent.Animate(ent,false);
            return;
        }
        if (limits && limits->crouched != wasCrouched)
            hull = ComputeEntityHull(ent);
    }
    EntityMoveTracer tracer(ent, hull.feetOffset);
    const float speed = agent.target && agent.follow.Action(agent.follow.currentIndex) == Traversal::Walk
        ? agent.pursuitSpeed : agent.speed;
    const FollowStep step = m_follower.Update(agent.follow, tracer, agent.mover, feet, speed, frameTime);

    if (m_risks.Cost(feet, step.feet) < 0)
    {
        agent.velocity = Vec3();
        agent.mover = MoverState();
        agent.follow.Reset();
        if (++agent.replans > kMaxReplans)
            FinishAgent(entIndex, ent, agent, GOLDNAV_STATE_FAILED);
        else
            agent.state = GOLDNAV_STATE_PENDING;
        return;
    }
    if (step.result != FollowResult::NoPath)
    {
        ApplyFollowStep(ent, hull, step, agent.mover, !(limits && limits->face) && (agent.flags & GOLDNAV_MOVE_NO_TURN) == 0, frameTime);
    }
    const auto& f = agent.follow;
    const size_t idx = f.currentIndex;
    const bool climbing = f.Action(idx) == Traversal::Ladder;
    if (climbing && !agent.ladder && idx < agent.ladderIds.size())
    {
        agent.ladder = agent.ladderIds[idx];
        Emit(entIndex, agent, GN_LADDER_ON, agent.ladder);
    }
    if (agent.ladder && !climbing)
    {
        Emit(entIndex, agent, GN_LADDER_OFF, agent.ladder);
        agent.ladder = 0;
    }
    if (step.jumped)
    {
        Emit(entIndex, agent, GN_JUMPED);
        agent.jumping = true;
    }
    if (!climbing && !agent.mover.onGround)
    {
        if (!agent.airborne) agent.peak = feet.z;
        agent.airborne = true;
        agent.peak = std::max(agent.peak, step.feet.z);
    }
    else if (agent.airborne && agent.mover.onGround)
    {
        Emit(entIndex, agent, GN_LANDED, 0, std::max(0.0f,agent.peak-step.feet.z));
        agent.airborne = agent.jumping = false;
        agent.landUntil = gpGlobals->time + 0.12f;
    }
    agent.velocity = frameTime > 0 ? (step.feet-feet)*(1/frameTime) : Vec3();
    const int obstacle = step.blocked ? std::max(0,step.blockEntity) : step.touchedEntity;
    if (obstacle >= 0 && agent.obstacle != obstacle) Emit(entIndex,agent,GN_OBSTACLE,obstacle);
    agent.obstacle = obstacle;
    if (step.blocked && obstacle > 0 && obstacle < gpGlobals->maxEntities &&
        agent.mover.onGround && !climbing && step.speed < 1 && !step.jumped)
    {
        edict_t* brush = INDEXENT(obstacle);
        if (brush && !brush->free && brush->v.solid == SOLID_BSP && agent.replans < kMaxReplans)
        {
            ++agent.replans;
            agent.sinceReplan = 0;
            agent.state = GOLDNAV_STATE_PENDING;
            agent.passageRetry = gpGlobals->time + 0.35f;
            agent.passageDeadline = gpGlobals->time + 3;
            if (!(agent.flags & GOLDNAV_MOVE_NO_TOUCH))
            {
                if (limits && limits->autoDoors && OpenDoor(ent,brush,80)) return;
                EmulateTouch(ent, obstacle);
            }
            return;
        }
    }
    if (step.result == FollowResult::Stuck)
    {
        if (limits && limits->memory.threshold)
            ParamsFor(ent)->memory.Record(feet,gpGlobals->time);
        agent.stuckUntil = gpGlobals->time + 0.5f;
        Emit(entIndex,agent,GN_STUCK,std::max(0,obstacle));
    }
    const auto* params = ParamsOf(ent);
    int slot = GN_ANIM_IDLE;
    if (climbing) slot = GN_ANIM_CLIMB;
    else if (agent.airborne) slot = step.jumped || agent.velocity.z > 0 ? GN_ANIM_JUMP : GN_ANIM_FALL;
    else if (agent.landUntil > gpGlobals->time && params && params->animations[GN_ANIM_LAND].sequence >= 0)
        slot = GN_ANIM_LAND;
    else if ((ent->v.flags & FL_DUCKING) && params && params->animations[GN_ANIM_CROUCH].sequence >= 0)
        slot = GN_ANIM_CROUCH;
    agent.Animate(ent, step.speed > 1 && step.result == FollowResult::Moving, slot, step.speed, Distance2D(feet,step.feet));
    agent.lastFeet = step.feet;
    agent.hasLastFeet = true;

    agent.sinceReplan += frameTime;
    if (agent.sinceReplan > kReplanForgetTime)
    {
        agent.replans = 0;
    }

    if (agent.replanOnLanding && agent.mover.onGround &&
        agent.follow.Action(agent.follow.currentIndex) == Traversal::Walk)
    {
        agent.state = GOLDNAV_STATE_PENDING;
        return;
    }

    switch (step.result)
    {
        case FollowResult::Moving:
            break;

        case FollowResult::Arrived:
            FinishAgent(entIndex, ent, agent, GOLDNAV_STATE_ARRIVED);
            break;

        case FollowResult::Stuck:
        case FollowResult::OffPath:
        case FollowResult::NoPath:
            if (ConfigDebugDrawEnabled())
            {
                const bool hasTarget = agent.follow.currentIndex < agent.follow.path.size();
                const Vec3 target = hasTarget ? agent.follow.path[agent.follow.currentIndex] : Vec3();
                GOLDNAV_LOG_INFO("entity #%d: replan #%d (%s) at (%.1f %.1f %.1f), waypoint %u/%u (%.1f %.1f %.1f), onGround=%d, blocked=%d by #%d normal (%.2f %.2f %.2f)",
                                 entIndex, agent.replans + 1,
                                 step.result == FollowResult::Stuck ? "stuck" : (step.result == FollowResult::OffPath ? "off path" : "no path"),
                                 step.feet.x, step.feet.y, step.feet.z,
                                 static_cast<unsigned>(agent.follow.currentIndex), static_cast<unsigned>(agent.follow.path.size()),
                                 target.x, target.y, target.z, agent.mover.onGround ? 1 : 0,
                                 step.blocked ? 1 : 0, step.blockEntity, step.blockNormal.x, step.blockNormal.y, step.blockNormal.z);
            }
            ++agent.replans;
            agent.sinceReplan = 0.0f;
            if (agent.replans > kMaxReplans)
            {
                // Не дошли совсем чуть-чуть (цель у самой стены, на ней стоит игрок) —
                // это "пришли", а не провал.
                const bool closeEnough = Distance2D(step.feet, agent.goal) <= kCloseEnoughToGoal &&
                                         std::fabs(step.feet.z - agent.goal.z) <= 48.0f;
                if (!closeEnough)
                {
                    GOLDNAV_LOG_WARN("entity #%d: stuck at (%.0f %.0f %.0f), giving up", entIndex,
                                     step.feet.x, step.feet.y, step.feet.z);
                }
                FinishAgent(entIndex, ent, agent, closeEnough ? GOLDNAV_STATE_ARRIVED : GOLDNAV_STATE_FAILED);
            }
            else
            {
                agent.state = GOLDNAV_STATE_PENDING;
                TryPlan(ent, agent, hull);
            }
            break;
    }

    // Touch — в самом конце: обработчик в игровой DLL/плагине может вызвать наши же
    // натусы (остановить эту entity, отправить её в другое место) или удалить её.
    agent.touchCooldown -= frameTime;
    if (step.touchedEntity > 0 && agent.touchCooldown <= 0.0f && (agent.flags & GOLDNAV_MOVE_NO_TOUCH) == 0)
    {
        agent.touchCooldown = kTouchInterval;
        EmulateTouch(ent, step.touchedEntity);
    }
}

void GoldNavModule::OnStartFrame(float frameTime)
{
    if (!m_active)
    {
        return;
    }

    const double tick = PlatformNowMs();
    m_budget.Begin(ConfigPathBudget());
    if (gpGlobals && m_risks.Expire(gpGlobals->time)) { m_routes.Clear(); m_navChanged = true; }
    for (auto& pair : m_params)
    {
        auto& p = pair.second;
        if (!p.face && !p.crouched && !p.blend) continue;
        auto* ent = GoldNav_EdictByIndex(pair.first);
        if (IsValidEntity(ent) && ent->serialnumber == pair.second.serial)
        {
            Orient(ent,p,frameTime);
            if (!IsBeingMoved(pair.first)) UpdatePosture(ent, nullptr, false);
        }
    }
    UpdateDynamicObjects();
    TickGeneration();

    if (m_navChanged)
    {
        m_navChanged = false;
        for (auto& entry : m_agents)
        {
            if (entry.second.special || entry.second.state != GOLDNAV_STATE_MOVING) continue;
            if (entry.second.follow.Action(entry.second.follow.currentIndex) != Traversal::Walk)
            {
                entry.second.replanOnLanding = true;
            }
            else
            {
                entry.second.state = GOLDNAV_STATE_PENDING; // перепланирует в этом же кадре
                entry.second.pendingTime = 0.0f;
            }
        }
    }

    if (!m_agents.empty())
    {
        // Обходим по снимку ключей: Touch-обработчики могут добавлять агентов
        // (перехеширование таблицы инвалидирует итераторы, но не ссылки на элементы).
        m_updateOrder.clear();
        for (const auto& entry : m_agents)
        {
            m_updateOrder.push_back(entry.first);
        }

        std::sort(m_updateOrder.begin(),m_updateOrder.end());
        UpdateCrowd();
        for (int id : m_updateOrder)
        {
            auto& a = m_agents.at(id);
            auto p = m_params.find(id);
            int base = p!=m_params.end() && p->second.serial==a.serial ? p->second.pathPriority : 50;
            a.rank = a.state == GOLDNAV_STATE_PENDING ? PathBudget::Priority(base,a.target!=0,a.queuedAt,tick) : -1;
        }
        std::stable_sort(m_updateOrder.begin(),m_updateOrder.end(),[this](int x,int y) {
            return m_agents.at(x).rank > m_agents.at(y).rank;
        });
        m_updating = true;
        for (int entIndex : m_updateOrder)
        {
            const auto it = m_agents.find(entIndex);
            if (it != m_agents.end())
            {
                UpdateAgent(entIndex, it->second, frameTime);
            }
        }
        m_updating = false;

        for (auto it = m_agents.begin(); it != m_agents.end(); )
        {
            if (it->second.removeRequested)
            {
                it = m_agents.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    m_frameMs += PlatformNowMs() - tick;
    ++m_frames;
    if (!m_finished.empty())
    {
        // Колбэки — после обхода: обработчик вправе тут же отправить entity дальше.
        std::vector<FinishedEvent> events;
        events.swap(m_finished);
        for (const auto& e : events)
        {
            auto it = m_agents.find(e.entityIndex);
            auto* ent = GoldNav_EdictByIndex(e.entityIndex);
            if (!IsValidEntity(ent) || ent->serialnumber != e.serial ||
                it == m_agents.end() || it->second.request != e.request) continue;
            if (e.event < 0) { if (m_callback) m_callback(e.entityIndex, e.other); }
            else if (m_event) m_event(e.entityIndex, e.event, e.other, e.value);
        }
    }
}

} // namespace goldnav

// --- Публичный C API (см. goldnav_api.h) ---

using namespace goldnav;

namespace {

bool WritePath(const std::vector<Vec3>& path, Vector* outPath, int outPathMaxLen, int* outPathLen)
{
    const int count = std::min(static_cast<int>(path.size()), outPathMaxLen);
    for (int i = 0; i < count; ++i)
    {
        outPath[i] = Vector(path[i].x, path[i].y, path[i].z);
    }
    if (outPathLen) *outPathLen = count;
    return count > 0;
}

} // namespace

bool GoldNav_FindPath(const Vector* from, const Vector* to,
                       Vector* outPath, int outPathMaxLen, int* outPathLen,
                       int hullType)
{
    if (outPathLen) *outPathLen = 0;
    if (!from || !to || !outPath || outPathMaxLen <= 0)
    {
        return false;
    }

    std::vector<Vec3> path;
    if (!GoldNavModule::Instance().FindPath(Vec3(from->x, from->y, from->z), Vec3(to->x, to->y, to->z),
                                            hullType == GOLDNAV_HULL_AUTO ? GOLDNAV_HULL_STANDING : hullType, path))
    {
        return false;
    }
    return WritePath(path, outPath, outPathMaxLen, outPathLen);
}

bool GoldNav_FindPathToEntity(edict_t* entity, const Vector* from,
                               Vector* outPath, int outPathMaxLen, int* outPathLen,
                               int hullType)
{
    if (outPathLen) *outPathLen = 0;
    if (!entity || entity->free)
    {
        return false;
    }

    const Vector to = entity->v.origin;
    return GoldNav_FindPath(from, &to, outPath, outPathMaxLen, outPathLen, hullType);
}

bool GoldNav_MoveEntityTo(edict_t* entity, const Vector* goal, float speed, int hullType, int flags)
{
    if (!entity || !goal)
    {
        return false;
    }
    return GoldNavModule::Instance().MoveEntityTo(entity, Vec3(goal->x, goal->y, goal->z), speed, hullType, flags);
}

void GoldNav_MoveEntityAlongPath(edict_t* entity, const Vector* path, int pathLen, float speed)
{
    if (!entity || !path || pathLen <= 0)
    {
        return;
    }

    std::vector<Vec3> vpath;
    vpath.reserve(static_cast<size_t>(pathLen));
    for (int i = 0; i < pathLen; ++i)
    {
        vpath.emplace_back(path[i].x, path[i].y, path[i].z);
    }

    GoldNavModule::Instance().SetEntityPath(entity, vpath, speed);
}

void GoldNav_StopFollowing(edict_t* entity)
{
    GoldNavModule::Instance().StopEntity(entity);
}

void GoldNav_SetEventCallback(GoldNavEventCallback cb) { GoldNavModule::Instance().SetEventCallback(cb); }
bool GoldNav_RetreatFrom(edict_t* ent, edict_t* threat, float distance, float speed, bool strict, int flags)
{ return GoldNavModule::Instance().RetreatFrom(ent, threat, distance, speed, strict, flags); }

bool GoldNav_SeekCover(edict_t* ent, edict_t* target, float radius, float timeout, float speed, int flags)
{ return GoldNavModule::Instance().SeekCover(ent, target, radius, timeout, speed, flags); }

bool GoldNav_Editor(edict_t* viewer, int operation, const Vector* a, const Vector* b, float radius)
{
    if (!a || !b || operation<0 || operation>ResizeZone) return false;
    return GoldNavModule::Instance().EditMap({operation,FromEngine(*a),FromEngine(*b),radius},viewer);
}

bool GoldNav_JoinFormation(edict_t* ent, edict_t* leader, int shape, int role, float spacing, float speed, int flags)
{ return GoldNavModule::Instance().JoinFormation(ent, leader, shape, role, spacing, speed, flags); }

bool GoldNav_PatrolStart(edict_t* e, const Vector* points, const float* waits, int count, float speed, int mode, int flags)
{ return GoldNavModule::Instance().PatrolStart(e,points,waits,count,speed,mode,flags); }

bool GoldNav_PatrolPause(edict_t* e, bool paused)
{ return GoldNavModule::Instance().PatrolPause(e,paused); }

bool GoldNav_SetAcceleration(edict_t* e, float accel, float brake)
{ return GoldNavModule::Instance().SetAcceleration(e, accel, brake); }

bool GoldNav_SetAutoCrouch(edict_t* e, bool enabled)
{ return GoldNavModule::Instance().SetAutoCrouch(e, enabled); }

bool GoldNav_SetCrowdOption(edict_t* e,int option,float value)
{ return GoldNavModule::Instance().SetCrowdOption(e,option,value); }
bool GoldNav_SurroundEntity(edict_t* e,edict_t* target,float radius,float speed,int flags)
{ return GoldNavModule::Instance().SurroundEntity(e,target,radius,speed,flags); }
bool GoldNav_FollowEntity(edict_t* e, edict_t* target, float speed, float radius, int flags)
{ return GoldNavModule::Instance().FollowEntity(e,target,speed,radius,flags); }
bool GoldNav_SetAnimation(edict_t* e, int slot, int seq, const char* name, float rate)
{ return GoldNavModule::Instance().SetAnimation(e,slot,seq,name,rate); }
bool GoldNav_GetMotion(edict_t* e, Vector* v, Vector* p, float* left, int* bits)
{ return GoldNavModule::Instance().GetMotion(e,v,p,left,bits); }
void GoldNav_GetStats(int* counts, float* avg) { GoldNavModule::Instance().GetStats(counts,avg); }

int GoldNav_SetRisk(int id, const Vector* center, float radius, float penalty, bool blocked, float ttl)
{
    return GoldNavModule::Instance().SetRisk(id, center, radius, penalty, blocked, ttl);
}

void GoldNav_SetEntityJumpLength(edict_t* entity, float length)
{
    GoldNavModule::Instance().SetEntityJumpLength(entity, length);
}

void GoldNav_SetRunSequence(edict_t* entity, int sequence)
{
    GoldNavModule::Instance().SetRunSequence(entity, sequence);
}

void GoldNav_SetEntityJumpHeight(edict_t* entity, float height)
{
    GoldNavModule::Instance().SetEntityJumpHeight(entity, height);
}

void GoldNav_SetEntityMaxDrop(edict_t* entity, float height)
{
    GoldNavModule::Instance().SetEntityMaxDrop(entity, height);
}

int GoldNav_GetEntityState(edict_t* entity)
{
    return GoldNavModule::Instance().GetEntityState(entity);
}

bool GoldNav_IsNavMeshReady(void)
{
    return GoldNavModule::Instance().IsReady();
}

bool GoldNav_IsHullReady(int hullType)
{
    return GoldNavModule::Instance().IsHullReady(hullType == GOLDNAV_HULL_AUTO ? GOLDNAV_HULL_STANDING : hullType);
}

int GoldNav_GetVersion(void)
{
    constexpr int kMajor = 1;
    constexpr int kMinor = 8;
    constexpr int kPatch = 1;
    return kMajor * 10000 + kMinor * 100 + kPatch;
}

void GoldNav_SetMoveCallback(GoldNavMoveCallback callback)
{
    GoldNavModule::Instance().SetMoveCallback(callback);
}

edict_t* GoldNav_EdictByIndex(int index)
{
    if (!gpGlobals || index < 0 || index >= gpGlobals->maxEntities)
    {
        return nullptr;
    }
    edict_t* ent = INDEXENT(index);
    if (!ent || ent->free)
    {
        return nullptr;
    }
    return ent;
}

bool GoldNav_SmoothCrouch(edict_t* entity, float seconds)
{ return GoldNavModule::Instance().SmoothCrouch(entity, seconds); }

bool GoldNav_AutoAnimation(edict_t* entity, bool enabled)
{ return GoldNavModule::Instance().AutoAnimation(entity, enabled); }

bool GoldNav_Strafe(edict_t* entity, edict_t* target)
{ return GoldNavModule::Instance().Strafe(entity, target); }

bool GoldNav_Vault(edict_t* entity, const Vector* landing, float height, float speed)
{ return GoldNavModule::Instance().Vault(entity, landing, height, speed); }

bool GoldNav_SwimTo(edict_t* entity, const Vector* goal, float speed)
{ return GoldNavModule::Instance().SwimTo(entity, goal, speed); }

bool GoldNav_SyncGait(edict_t* entity, bool enabled)
{ return GoldNavModule::Instance().SyncGait(entity, enabled); }

bool GoldNav_OpenDoor(edict_t* entity, edict_t* door, float reach)
{ return GoldNavModule::Instance().OpenDoor(entity, door, reach); }

bool GoldNav_PressButton(edict_t* entity, edict_t* button, float reach)
{ return GoldNavModule::Instance().PressButton(entity, button, reach); }

bool GoldNav_BreakObstacle(edict_t* entity, edict_t* obstacle, float reach)
{ return GoldNavModule::Instance().BreakObstacle(entity, obstacle, reach); }

bool GoldNav_RideLift(edict_t* entity, edict_t* lift, const Vector* exitPoint, float timeout, float speed)
{ return GoldNavModule::Instance().RideLift(entity, lift, exitPoint, timeout, speed); }

bool GoldNav_ViaTeleport(edict_t* entity, edict_t* trigger, const Vector* goal, float speed, float timeout)
{ return GoldNavModule::Instance().ViaTeleport(entity, trigger, goal, speed, timeout); }

bool GoldNav_ViaLink(edict_t* entity, const Vector* entry, const Vector* destination, const Vector* goal, int action, float speed, float timeout)
{ return GoldNavModule::Instance().ViaLink(entity, entry, destination, goal, action, speed, timeout); }

bool GoldNav_AutoDoors(edict_t* entity, bool enabled)
{ return GoldNavModule::Instance().AutoDoors(entity, enabled); }

bool GoldNav_Intercept(edict_t* entity, edict_t* target, float speed, float horizon, float stop)
{ return GoldNavModule::Instance().Intercept(entity, target, speed, horizon, stop); }

bool GoldNav_Adaptive(edict_t* entity, bool enabled, int threshold, float ttl, float penalty)
{ return GoldNavModule::Instance().Adaptive(entity, enabled, threshold, ttl, penalty); }
