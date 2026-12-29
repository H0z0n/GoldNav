// Обновление 1.1: динамические препятствия, прыжки, плавность.
#include "micro_test.h"
#include "pathfollower/awareness.h"
#include "navmesh/editor.h"
#include "navmesh/path_budget.h"
#include "navmesh/disk_cache.h"
#include <cstdio>
#include "navmesh/route_cache.h"
#include "pathfollower/formation.h"
#include "navmesh/tactics.h"
#include "navmesh/retreat.h"
#include "pathfollower/patrol.h"
#include "navmesh/dirty_box.h"
#include "navmesh/nav_hull_defs.h"
#include "fixtures/nav_sim.h"
#include "navmesh/obstacle_set.h"

using namespace goldnav;
using namespace goldnav_test;

static NavGenConfig JumpConfig(float maxJump)
{
    NavGenConfig config;
    config.maxJump = maxJump;
    return config;
}

// "Ходок", который видит и карту, и динамические препятствия.
class ObstacleTracer : public IMoveTracer
{
public:
    ObstacleTracer(const ICollisionWorld& world, HullIndex hull) : m_world(world), m_hull(hull) {}
    void Trace(const Vec3& from, const Vec3& to, HullTrace& out) override { m_world.TraceHull(from, to, m_hull, out); }
private:
    const ICollisionWorld& m_world;
    HullIndex m_hull;
};

struct Walk
{
    bool arrived = false;
    Vec3 feet;
    float time = 0.0f;
    float maxSide = 0.0f;
    float maxTurnPerStep = 0.0f; // наибольший излом направления за один шаг, градусы
    int jumps = 0;
};

static Walk WalkTo(const ICollisionWorld& world, const NavGrid& grid, Vec3 feet, const Vec3& to,
                   float jumpHeight = 0.0f, float speed = 200.0f)
{
    Walk result;
    NavPathPlanner planner;
    PlanConfig config;
    config.cost.maxJump = jumpHeight;
    PathFollower follower;
    ObstacleTracer tracer(world, HullIndex::Standing);
    FollowState follow;
    follow.jumpHeight = jumpHeight;
    MoverState mover;

    int plans = 0;
    auto plan = [&]() {
        if (++plans > 6) return false;
        const PlanResult p = planner.Plan(grid, &world, feet, to, HullIndex::Standing, config);
        if (!p.HasPath()) return false;
        follow.SetPath(p.points);
        return true;
    };
    if (!plan()) { result.feet = feet; return result; }

    Vec3 lastDir;
    const float dt = 0.02f;
    while (result.time < 40.0f)
    {
        const FollowStep step = follower.Update(follow, tracer, mover, feet, speed, dt);
        const Vec3 moved(step.feet.x - feet.x, step.feet.y - feet.y, 0.0f);
        if (moved.Length2D() > speed * dt * 0.5f)
        {
            const Vec3 dir = moved.Normalized();
            if (lastDir.LengthSq() > 0.5f)
            {
                const float c = std::max(-1.0f, std::min(1.0f, Dot(dir, lastDir)));
                result.maxTurnPerStep = std::max(result.maxTurnPerStep, std::acos(c) * 57.2958f);
            }
            lastDir = dir;
        }
        feet = step.feet;
        result.time += dt;
        result.maxSide = std::max(result.maxSide, std::fabs(feet.y));
        if (step.jumped) ++result.jumps;
        if (step.result == FollowResult::Arrived) { result.arrived = true; break; }
        if (step.result != FollowResult::Moving && !plan()) break;
    }
    result.feet = feet;
    return result;
}

// ---------- прыжки ----------

static void Test_JumpEdges_AreBuiltOnlyUpToMaxJump()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    world.AddSolid(Vec3(64, -256, 0), Vec3(256, 256, 40)); // уступ 40: шагом не взять

    NavGrid noJump;
    BuildNav(world, noJump, HullIndex::Standing, { Vec3(-128, 0, 10) });
    GN_CHECK(noJump.FindNearestNode(Vec3(128, 0, 40), 1, 16.0f) == kInvalidNodeId);

    NavGrid lowJump;
    BuildNav(world, lowJump, HullIndex::Standing, { Vec3(-128, 0, 10) }, JumpConfig(32.0f));
    GN_CHECK(lowJump.FindNearestNode(Vec3(128, 0, 40), 1, 16.0f) == kInvalidNodeId);

    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(-128, 0, 10) }, JumpConfig(64.0f));
    GN_CHECK(grid.FindNearestNode(Vec3(128, 0, 40), 1, 16.0f) != kInvalidNodeId);

    int jumps = 0;
    for (uint32_t id = 0; id < grid.NodeCount(); ++id)
    {
        for (int dir = 0; dir < kNavDirCount; ++dir)
        {
            if (grid.Node(id).edgeType[dir] != kEdgeJump) continue;
            ++jumps;
            GN_CHECK(!NavDirIsDiagonal(dir));
            GN_CHECK(std::fabs(NavDecodeHeight(grid.Node(id).edgeHeight[dir]) - 40.0f) <= 2.0f);
        }
    }
    GN_CHECK(jumps > 0);
}

static void Test_JumpHeight_IsPerEntity()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    world.AddSolid(Vec3(64, -256, 0), Vec3(256, 256, 40));
    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(-128, 0, 10) }, JumpConfig(64.0f));

    NavPathPlanner planner;
    const Vec3 from(-128, 0, 0), to(160, 0, 40);

    PlanConfig cannot; // по умолчанию entity не прыгает
    GN_CHECK(planner.Plan(grid, &world, from, to, HullIndex::Standing, cannot).status == PlanStatus::Partial);

    PlanConfig weak;
    weak.cost.maxJump = 30.0f;
    GN_CHECK(planner.Plan(grid, &world, from, to, HullIndex::Standing, weak).status == PlanStatus::Partial);

    PlanConfig strong;
    strong.cost.maxJump = 45.0f;
    GN_CHECK(planner.Plan(grid, &world, from, to, HullIndex::Standing, strong).status == PlanStatus::Found);
}

static void Test_Follower_JumpsOntoLedge()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    world.AddSolid(Vec3(64, -256, 0), Vec3(256, 256, 40));
    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(-128, 0, 10) }, JumpConfig(64.0f));

    const Vec3 to(170, 30, 40);
    const Walk walk = WalkTo(world, grid, Vec3(-150, -20, 0.03125f), to, 45.0f);
    GN_CHECK(walk.arrived);
    GN_CHECK(Distance2D(walk.feet, to) < 3.0f);
    GN_CHECK(std::fabs(walk.feet.z - 40.0f) < 1.0f);
    GN_CHECK(walk.jumps >= 1 && walk.jumps <= 2);

    // Тот же маршрут без умения прыгать: подходит к уступу и останавливается внизу.
    const Walk grounded = WalkTo(world, grid, Vec3(-150, -20, 0.03125f), to, 0.0f);
    GN_CHECK(grounded.jumps == 0);
    GN_CHECK(std::fabs(grounded.feet.z) < 1.0f);
}

static void Test_MaxDrop_IsPerEntity()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    world.AddSolid(Vec3(0, -256, 0), Vec3(256, 256, 100));
    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(128, 0, 110) });

    NavPathPlanner planner;
    const Vec3 from(128, 0, 100), to(-128, 0, 0);

    PlanConfig brave;
    GN_CHECK(planner.Plan(grid, &world, from, to, HullIndex::Standing, brave).status == PlanStatus::Found);

    PlanConfig careful;
    careful.cost.maxDrop = 60.0f;
    GN_CHECK(planner.Plan(grid, &world, from, to, HullIndex::Standing, careful).status == PlanStatus::Partial);
}

// ---------- динамические препятствия ----------

static void Test_ObstacleSet_ClipsTraces()
{
    BoxWorld base;
    AddRoom(base, 256.0f);
    ObstacleSet set;
    ObstacleWorld world(base, set);

    HullTrace tr;
    world.TraceHull(Vec3(-100, 0, 1), Vec3(100, 0, 1), HullIndex::Standing, tr);
    GN_CHECK(tr.Clear());

    set.Set(7, Vec3(-10, -10, 0), Vec3(10, 10, 40));
    world.TraceHull(Vec3(-100, 0, 1), Vec3(100, 0, 1), HullIndex::Standing, tr);
    GN_CHECK(tr.Hit());
    GN_CHECK(tr.entity == 7);
    GN_CHECK(std::fabs(tr.endPos.x - (-26.0f)) < 0.1f); // грань -10 минус полуширина хулла 16
    GN_CHECK(tr.normal.x < -0.9f);

    world.TraceHull(Vec3(0, 0, 1), Vec3(0, 0, 1), HullIndex::Standing, tr);
    GN_CHECK(tr.startSolid);
    GN_CHECK(world.PointContents(Vec3(0, 0, 10)) == NavContents::Solid);

    GN_CHECK(set.Remove(7));
    GN_CHECK(!set.Remove(7));
    world.TraceHull(Vec3(-100, 0, 1), Vec3(100, 0, 1), HullIndex::Standing, tr);
    GN_CHECK(tr.Clear());
}

static void Test_PlacedBox_IsAvoided_AndFreedWhenRemoved()
{
    BoxWorld base;
    AddRoom(base, 256.0f);
    ObstacleSet set;
    ObstacleWorld world(base, set);

    NavGrid grid;
    NavMeshGenerator generator;
    generator.Begin(grid, world, NavLayer::Medium, NavGenConfig());
    generator.AddSeed(Vec3(0, 0, 10));
    generator.RunToCompletion();
    const size_t nodesBefore = grid.NodeCount();

    const Vec3 from(-200, 0, 0.03125f), to(200, 0, 0);

    const Walk direct = WalkTo(world, grid, from, to);
    GN_CHECK(direct.arrived);
    GN_CHECK(direct.maxSide < 8.0f); // по прямой

    // Ставим ящик 64x64 прямо на дороге.
    const Vec3 boxMins(-32, -32, 0), boxMaxs(32, 32, 64);
    set.Set(5, boxMins, boxMaxs);
    GN_CHECK(generator.InvalidateRegion(boxMins, boxMaxs) > 0);
    GN_CHECK(!generator.IsIdle());
    generator.RunToCompletion();

    GN_CHECK(grid.NodeCount() == nodesBefore);                                   // лишних узлов не появилось
    GN_CHECK(grid.FindNearestNode(Vec3(8, 8, 0), 1, 20.0f) == kInvalidNodeId);  // под ящиком навмеша больше нет

    NavPathPlanner planner;
    const PlanResult around = planner.Plan(grid, &world, from, to, HullIndex::Standing, PlanConfig());
    GN_CHECK(around.status == PlanStatus::Found);

    const Walk detour = WalkTo(world, grid, from, to);
    GN_CHECK(detour.arrived);
    GN_CHECK(detour.maxSide > 48.0f);  // обошли ящик (32 + полуширина хулла 16)
    GN_CHECK(detour.maxSide < 110.0f); // с небольшим запасом, без крюка

    // Ящик убрали — путь снова прямой.
    GN_CHECK(set.Remove(5));
    generator.InvalidateRegion(boxMins, boxMaxs);
    generator.RunToCompletion();
    GN_CHECK(grid.FindNearestNode(Vec3(8, 8, 0), 1, 20.0f) != kInvalidNodeId);

    const Walk again = WalkTo(world, grid, from, to);
    GN_CHECK(again.arrived);
    GN_CHECK(again.maxSide < 8.0f);
}

static void Test_Door_ClosedBlocks_OpenLetsThrough()
{
    // Стена с проёмом; "дверь" — коробка в проёме (в боевом коде её видит движковая
    // трасса, здесь её роль играет ObstacleSet — механизм обновления графа тот же).
    BoxWorld base;
    AddRoom(base, 256.0f);
    base.AddSolid(Vec3(-8, -256, 0), Vec3(8, -32, 256));
    base.AddSolid(Vec3(-8, 32, 0), Vec3(8, 256, 256));
    ObstacleSet set;
    ObstacleWorld world(base, set);

    const Vec3 doorMins(-4, -32, 0), doorMaxs(4, 32, 128);
    set.Set(9, doorMins, doorMaxs); // закрыта на момент генерации

    NavGrid grid;
    NavMeshGenerator generator;
    generator.Begin(grid, world, NavLayer::Medium, NavGenConfig());
    generator.AddSeed(Vec3(-128, 0, 10));
    generator.RunToCompletion();

    // За закрытой дверью заливка ничего не нашла.
    GN_CHECK(grid.FindNearestNode(Vec3(128, 0, 0), 1, 16.0f) == kInvalidNodeId);

    // Дверь открылась: участок перепроверяется, заливка проходит в соседнюю комнату.
    set.Remove(9);
    generator.InvalidateRegion(doorMins, doorMaxs);
    generator.RunToCompletion();
    GN_CHECK(grid.FindNearestNode(Vec3(128, 0, 0), 1, 16.0f) != kInvalidNodeId);

    const Vec3 from(-150, 100, 0.03125f), to(150, -100, 0);
    const Walk through = WalkTo(world, grid, from, to);
    GN_CHECK(through.arrived);

    // Закрылась снова: прохода нет, идём "как можно ближе" и остаёмся на своей стороне.
    set.Set(9, doorMins, doorMaxs);
    generator.InvalidateRegion(doorMins, doorMaxs);
    generator.RunToCompletion();

    NavPathPlanner planner;
    GN_CHECK(planner.Plan(grid, &world, from, to, HullIndex::Standing, PlanConfig()).status == PlanStatus::Partial);
}

static void Test_NodeOnTopOfRemovedBox_Dies()
{
    BoxWorld base;
    AddRoom(base, 256.0f);
    ObstacleSet set;
    ObstacleWorld world(base, set);

    // Низкий помост (16) — на него заходят обычным шагом.
    const Vec3 mins(-48, -48, 0), maxs(48, 48, 16);
    set.Set(3, mins, maxs);

    NavGrid grid;
    NavMeshGenerator generator;
    generator.Begin(grid, world, NavLayer::Medium, NavGenConfig());
    generator.AddSeed(Vec3(-200, 0, 10));
    generator.RunToCompletion();

    const uint32_t onTop = grid.FindNearestNode(Vec3(8, 8, 16), 1, 6.0f);
    GN_CHECK(onTop != kInvalidNodeId);

    set.Remove(3);
    generator.InvalidateRegion(mins, maxs);
    generator.RunToCompletion();

    // Узел "в воздухе" умер, на его месте — узел на полу.
    GN_CHECK(grid.Node(onTop).variantMask == 0);
    const uint32_t onFloor = grid.FindNearestNode(Vec3(8, 8, 0), 1, 6.0f);
    GN_CHECK(onFloor != kInvalidNodeId && onFloor != onTop);

    const Walk walk = WalkTo(world, grid, Vec3(-200, 0, 0.03125f), Vec3(200, 0, 0));
    GN_CHECK(walk.arrived);
}

// ---------- плавность ----------

static void Test_Turns_AreSmoothArcs()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    world.AddSolid(Vec3(-8, -256, 0), Vec3(8, 96, 256)); // обход торца стены: два поворота

    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(-128, 0, 10) });

    const Vec3 to(128, -100, 0);
    const Walk walk = WalkTo(world, grid, Vec3(-128, -100, 0.03125f), to);
    GN_CHECK(walk.arrived);
    GN_CHECK(Distance2D(walk.feet, to) < 3.0f);

    // Ни одного резкого излома: направление движения за шаг (0.02 с) меняется плавно.
    // Без инерции здесь были бы изломы по 40-90 градусов.
    GN_CHECK(walk.maxTurnPerStep < 12.0f);
}

static void Test_Acceleration_RampsUpFromStandstill()
{
    BoxWorld world;
    AddRoom(world, 512.0f);
    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(0, 0, 10) });

    NavPathPlanner planner;
    PathFollower follower;
    BoxMoveTracer tracer(world, HullIndex::Standing);
    FollowState follow;
    MoverState mover;
    Vec3 feet(-400, 0, 0.03125f);
    follow.SetPath(planner.Plan(grid, &world, feet, Vec3(400, 0, 0), HullIndex::Standing, PlanConfig()).points);

    const float speed = 200.0f, dt = 0.02f;
    const FollowStep first = follower.Update(follow, tracer, mover, feet, speed, dt);
    GN_CHECK(first.speed < speed * 0.25f); // первый шаг — не с места в карьер

    feet = first.feet;
    float reached = 0.0f;
    for (int i = 0; i < 25; ++i) // полсекунды
    {
        const FollowStep step = follower.Update(follow, tracer, mover, feet, speed, dt);
        feet = step.feet;
        reached = step.speed;
    }
    GN_CHECK(std::fabs(reached - speed) < speed * 0.03f); // вышли ровно на заданную скорость
}

static void Test_LocalChanges()
{
    DirtyBox door{Vec3(-5,-24,0), Vec3(5,24,96)};
    GN_CHECK(door.Intersects(Vec3(-100,0,0), Vec3(100,0,0)));
    GN_CHECK(!door.Intersects(Vec3(-100,90,0), Vec3(100,90,0)));
    GN_CHECK(!door.Intersects(Vec3(-100,0,150), Vec3(100,0,150)));
    DirtyBox lift{Vec3(-64,-64,100), Vec3(64,64,108)};
    GN_CHECK(lift.Intersects(Vec3(0,0,108), Vec3(0,0,108)));
    GN_CHECK(!lift.Intersects(Vec3(0,0,0), Vec3(0,0,0)));
}

static void Test_Awareness()
{
    GN_CHECK(MeetingTime({100,0,0},{50,0,0},100,4)==2);
    GN_CHECK(MeetingTime({100,0,0},{150,0,0},100,4)==0);
    GN_CHECK(MeetingTime({100,0,0},{-100,0,0},100,4)==0.5f);
    GN_CHECK(MeetingTime({100,0,0},{0,0,0},100,0.25f)==0.25f);
    PassageMemory memory;
    RiskZones shared,local;
    memory.threshold=2;
    memory.ttl=10;
    memory.penalty=100;
    memory.Record({0,0,0},1);
    GN_CHECK(!memory.Apply(local,shared,1));
    memory.Record({12,0,0},2);
    GN_CHECK(memory.Apply(local,shared,3));
    GN_CHECK(local.Cost({0,0,0},{50,0,0})>0);
    GN_CHECK(shared.Cost({0,0,0},{50,0,0})==0);
    GN_CHECK(!memory.Apply(local,shared,12));
}

static void Test_Posture()
{
    GN_CHECK(PostureMinZ(-36.f, true) == -18.f);
    GN_CHECK(PostureMinZ(-36.f, false) == -36.f);
    GN_CHECK(PostureMinZ(0.f, true) == 0.f);
    GN_CHECK(PostureMinZ(-12.f, true) == -12.f);
    GN_CHECK(WantCrouch(false, true, false, true));
    GN_CHECK(!WantCrouch(false, true, false, false));
    GN_CHECK(!WantCrouch(true, true, true, true));
    GN_CHECK(WantCrouch(true, false, false, true));
    GN_CHECK(!WantCrouch(true, false, true, true));
}

static void Test_PhysicalSpeed()
{
    BoxWorld world;
    AddRoom(world, 512);
    BoxMoveTracer tracer(world, HullIndex::Standing);
    PathFollower follower;
    follower.Config().accelerationLimit = 200;
    follower.Config().brakingLimit = 400;
    FollowState follow;
    MoverState mover;
    Vec3 feet(0,0,0.03125f);
    follow.SetPath({Vec3(400,0,0)});
    bool arrived = false, reversed = false, braking = false;
    for (int i = 0; i < 400; ++i)
    {
        if (i == 30) follow.SetPath({Vec3(-300,0,0)});
        float before = follow.velocity.x;
        auto step = follower.Update(follow, tracer, mover, feet, 200, 0.02f);
        feet = step.feet;
        if (!i) GN_CHECK(std::fabs(step.speed - 4) < 0.1f);
        if (step.result == FollowResult::Arrived) { arrived = true; break; }
        if (i == 30) GN_CHECK(follow.velocity.x > 0 && follow.velocity.x < before);
        if (follow.velocity.x < -100) reversed = true;
        if (reversed && follow.velocity.x > -80) braking = true;
        GN_CHECK(std::fabs(follow.velocity.x - before) <= 8.1f);
    }
    GN_CHECK(arrived && reversed && braking && std::fabs(feet.x + 300) <= 2);
}

static void Test_Patrol()
{
    Patrol p;
    p.stops = {{{}, 1}, {{}, 0}, {{}, 0}};
    p.Arrive();
    p.paused = true;
    GN_CHECK(p.Tick(5) == Patrol::Hold && p.remaining == 1);
    p.paused = false;
    GN_CHECK(p.Tick(0.5f) == Patrol::Hold);
    GN_CHECK(p.Tick(0.5f) == Patrol::Move && p.index == 1);
    p.Arrive();
    GN_CHECK(p.Tick(0) == Patrol::Move && p.index == 2);
    p.Arrive();
    GN_CHECK(p.Tick(0) == Patrol::Done);
    p.mode = 2;
    for (int i : {1,0,1,2}) {
        p.Arrive();
        GN_CHECK(p.Tick(1) == Patrol::Move && p.index == i);
    }
    p.mode = 1;
    p.Arrive();
    GN_CHECK(p.Tick(0) == Patrol::Move && p.index == 0);
}

static void Test_Retreat()
{
    Retreat r;
    r.danger = Vec3(-20,0,0);
    r.initial = 20;
    r.desired = 160;
    RiskZones risks;
    PlanResult path;
    path.points = {r.Candidate(3)};
    GN_CHECK(!r.Consider(path,risks));
    path.status = PlanStatus::Found;
    risks.Set(0,Vec3(80,0,0),20,500,false,0,0);
    GN_CHECK(r.Consider(path,risks));
    path.points = {Vec3(0,120,0)};
    GN_CHECK(r.Consider(path,risks));
    r.strict = true;
    GN_CHECK(!r.Consider(path,risks));
    path.points = {Vec3(-10,0,0)};
    GN_CHECK(!r.Consider(path,risks));
}

static void Test_Cover()
{
    BoxWorld base;
    AddRoom(base,512);
    ObstacleSet set;
    ObstacleWorld world(base,set);
    Tactic t;
    t.eye = Vec3(-100,0,64);
    t.radius = 240;
    Vec3 end(100,0,0);
    GN_CHECK(!IsCovered(world,t.eye,end,72));
    set.Set(8,Vec3(-5,-64,0),Vec3(5,64,45));
    GN_CHECK(!IsCovered(world,t.eye,end,72));
    set.Set(8,Vec3(-5,-64,0),Vec3(5,64,100));
    GN_CHECK(IsCovered(world,t.eye,end,72));
    PlanResult plan;
    plan.points = {end};
    t.Consider(plan,RiskZones(),world,72);
    GN_CHECK(t.best == 1e30f);
    plan.status = PlanStatus::Found;
    t.Consider(plan,RiskZones(),world,72);
    GN_CHECK(t.goal.x == 100);
    set.Remove(8);
    GN_CHECK(!IsCovered(world,t.eye,end,72));
}

static void Test_Formation()
{
    Formation f;
    f.spacing = 64;
    f.shape = 1;
    GN_CHECK(f.Offset(0).x == -64);
    f.shape = 2;
    GN_CHECK(f.Offset(0).y == 64);
    f.rank = 1;
    GN_CHECK(f.Offset(0).y == -64);
    f.shape = 3;
    GN_CHECK(f.Offset(0).x == -64 && f.Offset(0).y == -64);
    f.shape = 4;
    GN_CHECK(f.Offset(0).x == 64);
    f.Record(Vec3(0,0,0));
    f.Record(Vec3(80,0,0));
    f.Record(Vec3(80,80,0));
    GN_CHECK(Distance(f.Column(Vec3(80,80,0),0),Vec3(32,0,0)) < 0.01f);
    f.Record(Vec3(800,0,0));
    GN_CHECK(f.trail.size() == 1);
}

static void Test_RouteCache()
{
    BoxWorld world;
    AddRoom(world,256);
    NavGrid grid;
    BuildNav(world,grid,HullIndex::Standing,{Vec3(0,0,10)});
    PlanConfig cfg;
    RouteCache cache;
    auto key = RouteKey::Make(Vec3(-100,0,0),Vec3(100,0,0),HullIndex::Standing,cfg);
    NavPathPlanner planner;
    auto plan = planner.Plan(grid,&world,key.from,key.to,key.hull,cfg);
    cache.Put(key,plan,grid.Revision(),0);
    cache.Invalidate({Vec3(-10,150,0),Vec3(10,160,70)});
    PlanResult out;
    GN_CHECK(cache.Lookup(key,grid,world,cfg,1,out));
    auto other = key;
    other.crouch = true;
    GN_CHECK(!cache.Lookup(other,grid,world,cfg,1,out));
    other = key;
    other.settings[0] += 1;
    GN_CHECK(!cache.Lookup(other,grid,world,cfg,1,out));
    cache.Invalidate({Vec3(-10,-20,0),Vec3(10,20,80)});
    GN_CHECK(cache.Size()==0);
    cache.Put(key,plan,grid.Revision(),1);
    GN_CHECK(!cache.Lookup(key,grid,world,cfg,6,out));
    cache.Put(key,plan,grid.Revision(),6);
    world.AddSolid(Vec3(-5,-20,0),Vec3(5,20,128));
    GN_CHECK(!cache.Lookup(key,grid,world,cfg,7,out));
    cache.Resize(0);
    cache.Put(key,plan,grid.Revision(),7);
    GN_CHECK(cache.Size()==0);
}

static void Test_DiskCache()
{
    GN_CHECK(!ValidMapName("../bad") && ValidMapName("de_dust2"));
    GN_CHECK(Checksum("123456789",9)==0xcbf43926u);
    BoxWorld world;
    AddRoom(world,192);
    NavGrid original,loaded;
    NavGenConfig config;
    NavMeshGenerator gen;
    gen.Begin(original,world,NavLayer::Medium,config);
    gen.AddSeed(Vec3(0,0,10));
    gen.RunToCompletion();
    const char* file="goldnav-unit-grid.gnc";
    GN_CHECK(SaveGrid(file,original,config,42,17));
    GN_CHECK(!LoadGrid(file,loaded,config,41,17));
    GN_CHECK(!LoadGrid(file,loaded,config,42,18));
    GN_CHECK(LoadGrid(file,loaded,config,42,17));
    GN_CHECK(loaded.NodeCount()==original.NodeCount());
    NavPathPlanner planner;
    GN_CHECK(planner.Plan(loaded,&world,Vec3(-120,0,0),Vec3(120,0,0),HullIndex::Standing,PlanConfig()).status==PlanStatus::Found);
    config.cellSize=32;
    GN_CHECK(!LoadGrid(file,loaded,config,42,17));
    config.cellSize=16;
    FILE* f=std::fopen(file,"r+b");
    if (f) { std::fseek(f,-1,SEEK_END); std::fputc(255,f); std::fclose(f); }
    GN_CHECK(!LoadGrid(file,loaded,config,42,17));
    GN_CHECK(SaveGrid(file,original,config,42,17));
    std::remove(file);
}

static void Test_PathBudget()
{
    PathBudget q;
    q.Begin(1);
    double stamp = -1;
    GN_CHECK(q.Admit(stamp,0));
    q.Charge(1.2,1);
    GN_CHECK(!q.Admit(stamp,1) && !q.Admit(stamp,2) && stamp==1);
    GN_CHECK(q.Priority(0,false,stamp,1300)>q.Priority(100,true,-1,1300));
    q.Begin(1);
    GN_CHECK(q.Admit(stamp,20) && q.longest==19 && stamp<0);
    GN_CHECK(q.peak==1.2 && q.paths==1);
}

static void Test_MapEdits()
{
    BoxWorld world;
    AddRoom(world,160);
    NavGrid g;
    BuildNav(world,g,HullIndex::Standing,{Vec3(0,0,10)});
    Vec3 a(8,8,0),b(24,8,0);
    auto id=g.FindNodeInColumn(0,0,0,1);
    GN_CHECK(id!=kInvalidNodeId);
    Editor editor;
    std::unique_ptr<NavGrid> overlay;
    RiskZones risks;
    const char* path="goldnav-unit-edit.gne";
    auto edit=[&](int op,Vec3 p,Vec3 q,float radius=16,int bsp=73) {
        return editor.Execute({op,p,q,radius},g,world,ProbeConfig(),overlay,risks,path,bsp);
    };
    GN_CHECK(edit(Unlink,a,b));
    GN_CHECK(!overlay->Node(id).edgeMask[0] && g.Node(id).edgeMask[0]);
    GN_CHECK(!edit(Link,a,Vec3(88,8,0)));
    GN_CHECK(edit(Link,a,b) && overlay->Node(id).edgeMask[0]);
    GN_CHECK(edit(DeleteNode,a,b) && overlay->Node(id).variantMask==0);
    GN_CHECK(edit(AddNode,a,b) && overlay->Node(id).variantMask==3);
    GN_CHECK(edit(Link,a,b));
    GN_CHECK(edit(DuckOnly,a,b) && overlay->Node(id).variantMask==1);
    GN_CHECK(edit(Undo,a,b) && overlay->Node(id).variantMask==3);
    GN_CHECK(edit(BlockZone,a,b) && risks.Cost(a,a)<0);
    GN_CHECK(edit(Save,a,b));
    GN_CHECK(edit(ResizeZone,a,b,48));
    GN_CHECK(edit(RemoveZone,a,b) && risks.Cost(a,a)==0);
    GN_CHECK(edit(Discard,a,b) && risks.Cost(a,a)<0);
    GN_CHECK(!edit(Load,a,b,16,72));
    GN_CHECK(edit(Load,a,b));
    GN_CHECK(!edit(AddNode,Vec3(1024,1024,0),b));
    std::remove(path);
}

static void RunAllTests()
{
    GN_RUN(Test_MapEdits);
    GN_RUN(Test_PathBudget);
    GN_RUN(Test_DiskCache);
    GN_RUN(Test_RouteCache);
    GN_RUN(Test_Formation);
    GN_RUN(Test_Cover);
    GN_RUN(Test_Retreat);
    GN_RUN(Test_Patrol);
    GN_RUN(Test_PhysicalSpeed);
    GN_RUN(Test_Awareness);
    GN_RUN(Test_Posture);
    GN_RUN(Test_LocalChanges);
    GN_RUN(Test_JumpEdges_AreBuiltOnlyUpToMaxJump);
    GN_RUN(Test_JumpHeight_IsPerEntity);
    GN_RUN(Test_Follower_JumpsOntoLedge);
    GN_RUN(Test_MaxDrop_IsPerEntity);
    GN_RUN(Test_ObstacleSet_ClipsTraces);
    GN_RUN(Test_PlacedBox_IsAvoided_AndFreedWhenRemoved);
    GN_RUN(Test_Door_ClosedBlocks_OpenLetsThrough);
    GN_RUN(Test_NodeOnTopOfRemovedBox_Dies);
    GN_RUN(Test_Turns_AreSmoothArcs);
    GN_RUN(Test_Acceleration_RampsUpFromStandstill);
}

GN_TEST_MAIN()
