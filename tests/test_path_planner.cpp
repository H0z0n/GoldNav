#include "micro_test.h"
#include "fixtures/nav_sim.h"

using namespace goldnav;
using namespace goldnav_test;

// Проверяет, что по каждому отрезку пути хулл физически проходит (пробником шага).
static bool PathIsPhysicallyWalkable(const BoxWorld& world, const Vec3& from, const std::vector<Vec3>& points,
                                     HullIndex hull)
{
    ProbeConfig probe;
    Vec3 pos = from;
    for (const Vec3& point : points)
    {
        const ProbeResult step = ProbeMove(world, pos, point.x, point.y, hull, probe);
        if (!step.Reached())
        {
            return false;
        }
        pos = step.feet;
    }
    return true;
}

static float PathLength(const Vec3& from, const std::vector<Vec3>& points)
{
    float length = 0.0f;
    Vec3 prev = from;
    for (const Vec3& p : points)
    {
        length += Distance(prev, p);
        prev = p;
    }
    return length;
}

static void Test_OpenRoom_StraightLine()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(0, 0, 10) });

    NavPathPlanner planner;
    const Vec3 from(-200, -150, 0);
    const Vec3 to(180, 90, 0);
    const PlanResult plan = planner.Plan(grid, &world, from, to, HullIndex::Standing, PlanConfig());

    GN_CHECK(plan.status == PlanStatus::Found);
    GN_CHECK(!plan.points.empty());
    // На пустом месте путь почти прямой: не длиннее прямой больше чем на 10%.
    GN_CHECK(PathLength(from, plan.points) <= Distance(from, to) * 1.10f);
    // И состоит из пары точек, а не из сотни клеток.
    GN_CHECK(plan.points.size() <= 4);
    // Заканчивается ровно в запрошенной точке.
    GN_CHECK(Distance2D(plan.points.back(), to) < 0.5f);
    GN_CHECK(PathIsPhysicallyWalkable(world, from, plan.points, HullIndex::Standing));
}

static void Test_AroundWall_GoesThroughGapWithClearance()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    world.AddSolid(Vec3(-8, -256, 0), Vec3(8, 96, 256)); // проход при y от 96 до 256

    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(-128, 0, 10) });

    NavPathPlanner planner;
    const Vec3 from(-128, -100, 0);
    const Vec3 to(128, -100, 0);
    const PlanResult plan = planner.Plan(grid, &world, from, to, HullIndex::Standing, PlanConfig());

    GN_CHECK(plan.status == PlanStatus::Found);
    GN_CHECK(PathIsPhysicallyWalkable(world, from, plan.points, HullIndex::Standing));

    // Путь проходит через проём, а не сквозь стену.
    float maxY = -1e9f;
    for (const Vec3& p : plan.points) maxY = std::max(maxY, p.y);
    GN_CHECK(maxY > 96.0f + 16.0f);

    // Огибает торец стены с запасом, а не впритирку: хулл касался бы угла при y = 112.
    GN_CHECK(maxY >= 96.0f + 16.0f + 16.0f);

    // И при этом не делает крюк через дальнюю стену.
    GN_CHECK(maxY < 200.0f);
}

static void Test_Unreachable_ReturnsPartialNearGoal()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    // Замкнутая будка вокруг цели.
    world.AddSolid(Vec3(100, -60, 0), Vec3(108, 60, 256));
    world.AddSolid(Vec3(200, -60, 0), Vec3(208, 60, 256));
    world.AddSolid(Vec3(100, -60, 0), Vec3(208, -52, 256));
    world.AddSolid(Vec3(100, 52, 0), Vec3(208, 60, 256));

    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(-128, 0, 10), Vec3(154, 0, 10) });

    NavPathPlanner planner;
    const Vec3 from(-128, 0, 0);
    const Vec3 to(154, 0, 0);
    const PlanResult plan = planner.Plan(grid, &world, from, to, HullIndex::Standing, PlanConfig());

    GN_CHECK(plan.status == PlanStatus::Partial);
    GN_CHECK(!plan.points.empty());
    if (!plan.points.empty())
    {
        // Подошли к будке вплотную со стороны старта.
        GN_CHECK(Distance2D(plan.points.back(), to) < 100.0f);
        GN_CHECK(plan.points.back().x < 100.0f);
    }
}

static void Test_NoNavNearStart()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    world.AddSolid(Vec3(-8, -256, 0), Vec3(8, 256, 256));

    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(-128, 0, 10) });

    NavPathPlanner planner;
    const PlanResult plan = planner.Plan(grid, &world, Vec3(128, 0, 0), Vec3(-128, 0, 0), HullIndex::Standing, PlanConfig());
    GN_CHECK(plan.status == PlanStatus::NoStartNode);
}

static void Test_StartNode_IsNotPickedThroughWall()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    world.AddSolid(Vec3(-2, -256, 0), Vec3(2, 256, 256)); // тонкая глухая стена

    NavGrid grid;
    // Навмеш только слева от стены.
    BuildNav(world, grid, HullIndex::Standing, { Vec3(-128, 0, 10) });

    // Точечная entity справа у самой стены: ближайшие узлы — за стеной, идти к ним нельзя.
    NavPathPlanner planner;
    const uint32_t start = planner.FindStartNode(grid, &world, Vec3(20, 0, 0), HullIndex::Standing, PlanConfig());
    GN_CHECK(start == kInvalidNodeId);
}

static void Test_PrefersDryAndSafeRoute()
{
    BoxWorld world;
    AddRoom(world, 256.0f);
    // Прямая дорога идёт через глубокую воду, обход посуху чуть длиннее.
    world.AddVolume(Vec3(-40, -256, 0), Vec3(40, 60, 64), NavContents::Water);

    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(-128, 0, 10) });

    NavPathPlanner planner;
    const PlanResult plan = planner.Plan(grid, &world, Vec3(-128, 0, 0), Vec3(128, 0, 0), HullIndex::Standing, PlanConfig());
    GN_CHECK(plan.status == PlanStatus::Found);

    float maxY = -1e9f;
    for (const Vec3& p : plan.points) maxY = std::max(maxY, p.y);
    GN_CHECK(maxY > 60.0f); // обошли воду
}

static void Test_MultiLevel_GoalOnUpperFloor()
{
    BoxWorld world;
    AddRoom(world, 256.0f, 512.0f);
    // Второй этаж над правой половиной, лестница снизу вверх вдоль X.
    world.AddSolid(Vec3(64, -256, 120), Vec3(256, 256, 128));
    for (int i = 0; i < 16; ++i)
    {
        world.AddSolid(Vec3(-192.0f + 16.0f * i, 100, 0), Vec3(64, 200, 8.0f * (i + 1)));
    }

    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, { Vec3(-200, -100, 10) });

    NavPathPlanner planner;
    // Цель на втором этаже, прямо над точкой первого этажа.
    const PlanResult upstairs = planner.Plan(grid, &world, Vec3(150, -100, 0), Vec3(150, -100, 128),
                                             HullIndex::Standing, PlanConfig());
    GN_CHECK(upstairs.status == PlanStatus::Found);
    if (!upstairs.points.empty())
    {
        GN_CHECK(std::fabs(upstairs.points.back().z - 128.0f) < 1.0f);
    }

    // Та же точка XY, но цель на первом этаже — никуда подниматься не надо.
    const PlanResult downstairs = planner.Plan(grid, &world, Vec3(100, -100, 0), Vec3(150, -100, 0),
                                               HullIndex::Standing, PlanConfig());
    GN_CHECK(downstairs.status == PlanStatus::Found);
    if (!downstairs.points.empty())
    {
        GN_CHECK(std::fabs(downstairs.points.back().z) < 1.0f);
        GN_CHECK(PathLength(Vec3(100, -100, 0), downstairs.points) < 80.0f);
    }
}

static void Test_GapOrDetour()
{
    BoxWorld world;
    world.AddSolid(Vec3(-256,-256,-32), Vec3(-64,256,0));
    world.AddSolid(Vec3(64,-256,-32), Vec3(256,256,0));
    world.AddSolid(Vec3(-64,160,-32), Vec3(64,256,0));
    const Vec3 from(-168,8,0), to(168,8,0);
    const auto hull = HullIndex::Standing;
    NavGrid grid;
    BuildNav(world, grid, hull, {from, to});
    PlanConfig config;
    config.cost.maxJump = 45;
    auto run = [&](float length) {
        config.jumpLength = length;
        return SimulateMove(world, grid, from, to, hull, 200, 0.02f, 10, 1, config);
    };
    const auto jump = run(112);
    GN_CHECK(jump.arrived && jump.maxZ > 44 && jump.maxZ < 46 && jump.minZ > -1);
    const auto detour = run(111);
    GN_CHECK(detour.arrived && detour.maxZ < 1 && detour.minZ > -1);
    GN_CHECK(detour.time > jump.time);
    const auto disabled = run(0);
    GN_CHECK(disabled.arrived && disabled.maxZ < 1);
    config.cost.maxJump = 0;
    const auto noHeight = run(128);
    GN_CHECK(noHeight.arrived && noHeight.maxZ < 1);
    config.cost.maxJump = 45;
    world.AddSolid(Vec3(-40,-256,90), Vec3(40,256,120));
    const auto blocked = run(128);
    GN_CHECK(blocked.arrived && blocked.maxZ < 1);
}

static void Test_LadderBothWays()
{
    BoxWorld world;
    world.AddSolid(Vec3(-192,-96,-32), Vec3(192,96,0));
    world.AddSolid(Vec3(0,-96,0), Vec3(192,96,192));
    const Vec3 low(-120,8,0), high(120,8,192);
    NavGrid grid;
    const auto hull = HullIndex::Standing;
    BuildNav(world, grid, hull, {low, high});
    PlanConfig config;
    config.cost.allowDrops = false;
    config.ladders.push_back({Vec3(-6,-16,0), Vec3(0,16,192)});
    const auto up = SimulateMove(world, grid, low, high, hull, 180, 0.02f, 10, 1, config);
    GN_CHECK(up.arrived && Distance(up.finalFeet,high) < 3);
    const auto down = SimulateMove(world, grid, high, low, hull, 180, 0.02f, 10, 1, config);
    GN_CHECK(down.arrived && Distance(down.finalFeet,low) < 3);
}

static void Test_RiskZones()
{
    BoxWorld world;
    AddRoom(world, 256);
    NavGrid grid;
    BuildNav(world, grid, HullIndex::Standing, {Vec3(0,0,10)});
    NavPathPlanner planner;
    PlanConfig config;
    RiskZones zones;
    config.risks = &zones;
    Vec3 a(-180,0,0), b(180,0,0);
    auto plan = [&]() { return planner.Plan(grid, &world, a, b, HullIndex::Standing, config); };
    int id = zones.Set(0, {}, 65, 500, false, 0, 0);
    GN_CHECK(id > 0);
    auto safe = plan();
    GN_CHECK(safe.status == PlanStatus::Found);
    for (auto p : safe.points)
    {
        GN_CHECK(zones.Cost(a, p) == 0);
        a = p;
    }
    a = Vec3(-120,0,0);
    GN_CHECK(zones.Set(id, {}, 1, 0, true, 0, 0) == id);
    GN_CHECK(zones.Cost(a,b) < 0);
    GN_CHECK(zones.Set(id, {}, 250, 0, true, 2, 1) == id);
    GN_CHECK(plan().status != PlanStatus::Found);
    GN_CHECK(!zones.Expire(2) && zones.Expire(3));
    GN_CHECK(plan().status == PlanStatus::Found);
    GN_CHECK(!zones.Remove(id));
    int wall = zones.Set(0, Vec3(), 245, 0, true, 0, 0);
    GN_CHECK(planner.Plan(grid, &world, Vec3(-200,-170,0), Vec3(200,170,0),
                          HullIndex::Standing, config).status != PlanStatus::Found);
    GN_CHECK(zones.Remove(wall));
    int next = zones.Set(0, {}, 30, 0, true, 0, 3);
    GN_CHECK(next != id && zones.Remove(next) && zones.Cost(a,b) == 0);
    GN_CHECK(!zones.Set(0, {}, -1, 0, true, 0, 0));
}

static void RunAllTests()
{
    GN_RUN(Test_RiskZones);
    GN_RUN(Test_GapOrDetour);
    GN_RUN(Test_LadderBothWays);
    GN_RUN(Test_OpenRoom_StraightLine);
    GN_RUN(Test_AroundWall_GoesThroughGapWithClearance);
    GN_RUN(Test_Unreachable_ReturnsPartialNearGoal);
    GN_RUN(Test_NoNavNearStart);
    GN_RUN(Test_StartNode_IsNotPickedThroughWall);
    GN_RUN(Test_PrefersDryAndSafeRoute);
    GN_RUN(Test_MultiLevel_GoalOnUpperFloor);
}

GN_TEST_MAIN()
