#include "nav_path_planner.h"

#include <algorithm>
#include <cmath>
#include "pathfinder/path_smoother.h"

namespace goldnav {

namespace {
constexpr float kNodeMatchTolerance = 9.0f;
constexpr size_t kStartCandidates = 12;

// Additional edges are local to this search: hull and abilities vary by entity.
class TravelGraph : public NavGraphView
{
public:
    TravelGraph(const NavGrid& grid, const ICollisionWorld* world, HullIndex hull, const PlanConfig& cfg)
        : NavGraphView(grid, VariantOfHull(hull), cfg.cost), grid_(grid), world_(world),
          hull_(hull), cfg_(cfg), bit_(VariantBit(VariantOfHull(hull)))
    {
        if (world_)
            for (const Ladder& ladder : cfg.ladders)
                ConnectLadder(ladder);
    }

    Traversal Action(uint32_t from, uint32_t to, int& ladder) const
    {
        const auto& node = grid_.Node(from);
        for (int d = 0; d < kNavDirCount; ++d)
            if ((node.edgeMask[d] & bit_) && node.edgeTarget[d] == to)
                return Traversal::Walk;
        auto range = ladders_.equal_range(from);
        for (auto it = range.first; it != range.second; ++it)
            if (it->second.node == to) { ladder = it->second.entity; return Traversal::Ladder; }
        return Traversal::Gap;
    }

    void GetNeighbors(uint32_t id, NeighborList& out) const override
    {
        Collect(id, out);
        if (!cfg_.risks) return;
        int kept = 0;
        for (int i = 0; i < out.count; ++i)
        {
            Neighbor edge = out.items[i];
            float cost = cfg_.risks->Cost(NodePosition(id), NodePosition(edge.nodeId));
            if (cost < 0) continue;
            edge.cost += cost;
            out.items[kept++] = edge;
        }
        out.count = kept;
    }

    void Collect(uint32_t id, NeighborList& out) const
    {
        NavGraphView::GetNeighbors(id, out);
        auto range = ladders_.equal_range(id);
        for (auto it = range.first; it != range.second; ++it)
            out.Push(it->second.node, Distance(NodePosition(id), NodePosition(it->second.node)) * 1.25f);

        if (id >= grid_.NodeCount() || !world_ || cfg_.jumpLength < 2 * grid_.CellSize() || cfg_.cost.maxJump <= 0) return;
        const auto& a = grid_.Node(id);
        for (int d = 0; d < kNavDirCount; ++d)
        {
            if ((a.edgeMask[d] & bit_) && a.edgeType[d] != kEdgeDrop) continue;
            const int dx = kNavDirDx[d], dy = kNavDirDy[d];
            const float stride = grid_.CellSize() * (NavDirIsDiagonal(d) ? 1.41421356f : 1.0f);
            // Only jump over missing support, never use a gap to bypass a wall.
            Vec3 next = a.pos + Vec3(dx * grid_.CellSize(), dy * grid_.CellSize(), 1);
            if (!Clear(next, next - Vec3(0, 0, cfg_.probe.stepHeight + 2))) continue;
            for (int n = 2; n * stride <= cfg_.jumpLength; ++n)
            {
                uint32_t dest = grid_.FindNodeInColumn(a.gx + dx*n, a.gy + dy*n, a.pos.z, cfg_.probe.stepHeight);
                if (dest == kInvalidNodeId) continue;
                const auto& b = grid_.Node(dest);
                if (!(b.variantMask & bit_) || (b.flags & kNodeDeepWater)) break;
                const float height = GapArcHeight(a.pos, b.pos, cfg_.cost.maxJump);
                if (height <= std::fabs(b.pos.z - a.pos.z) * 0.25f) break;
                Vec3 prev = a.pos;
                bool clear = true;
                for (int i = 1; i <= kArcSamples; ++i)
                {
                    const Vec3 p = JumpPosition(a.pos, b.pos, height, static_cast<float>(i) / kArcSamples);
                    if (!Clear(prev, p)) { clear = false; break; }
                    prev = p;
                }
                if (clear)
                {
                    const float duration = GapDuration(height, cfg_.gravity);
                    out.Push(dest, std::max(Distance(a.pos, b.pos), duration * cfg_.speed));
                }
                break;
            }
        }
    }

private:
    bool Clear(const Vec3& a, const Vec3& b) const
    {
        HullTrace trace;
        world_->TraceHull(a, b, hull_, trace);
        return trace.Clear();
    }

    void ConnectLadder(const Ladder& ladder)
    {
        const Vec3 mid = (ladder.mins + ladder.maxs) * 0.5f;
        const Vec3 size = ladder.maxs - ladder.mins;
        const Vec3 axis = size.x < size.y ? Vec3(1,0,0) : Vec3(0,1,0);
        const float reach = GetHullDef(hull_).halfWidth + grid_.CellSize() + 12;
        std::vector<uint32_t> lows, highs;
        const int variant = VariantOfHull(hull_);
        grid_.FindNearbyNodes(Vec3(mid.x, mid.y, ladder.mins.z), variant, reach + 36, 1, 64, lows);
        grid_.FindNearbyNodes(Vec3(mid.x, mid.y, ladder.maxs.z), variant, reach + 36, 1, 64, highs);
        for (auto low : lows)
        {
            const Vec3 a = NodePosition(low);
            if (std::fabs(a.z - ladder.mins.z) > 36 || Distance2D(a, mid) > reach) continue;
            for (auto high : highs)
            {
                const Vec3 b = NodePosition(high);
                if (b.z - a.z <= cfg_.probe.stepHeight || std::fabs(b.z - ladder.maxs.z) > 36 ||
                    Distance2D(b, mid) > reach || Dot(a-mid, axis) * Dot(b-mid, axis) > 0) continue;
                const Vec3 bend(a.x, a.y, b.z);
                if (!Clear(a, bend) || !Clear(bend, b)) continue;
                ladders_.emplace(low, Exit{high, ladder.entity});
                ladders_.emplace(high, Exit{low, ladder.entity});
                return;
            }
        }
    }

    const NavGrid& grid_;
    const ICollisionWorld* world_;
    HullIndex hull_;
    const PlanConfig& cfg_;
    uint8_t bit_;
    struct Exit { uint32_t node; int entity; };
    std::unordered_multimap<uint32_t, Exit> ladders_;
};
} // namespace

uint32_t NavPathPlanner::FindStartNode(const NavGrid& grid, const ICollisionWorld* world, const Vec3& fromFeet,
                                       HullIndex hull, const PlanConfig& config)
{
    const int variant = VariantOfHull(hull);

    // Entity может висеть в воздухе или стоять на ступеньке — берём пол под ней.
    Vec3 floor = fromFeet;
    if (world)
    {
        Vec3 dropped;
        if (DropToFloor(*world, fromFeet, hull, 256.0f, config.probe, dropped))
        {
            floor = dropped;
        }
    }

    grid.FindNearbyNodes(floor, variant, config.startSearchRadius, 2.0f, kStartCandidates, m_candidates);
    if (config.risks)
        m_candidates.erase(std::remove_if(m_candidates.begin(), m_candidates.end(), [&](uint32_t id) {
            return config.risks->Cost(fromFeet, grid.Node(id).pos) < 0;
        }), m_candidates.end());
    if (m_candidates.empty())
    {
        return kInvalidNodeId;
    }
    if (!world)
    {
        return m_candidates.front();
    }

    for (uint32_t id : m_candidates)
    {
        const NavNode& node = grid.Node(id);
        const ProbeResult probe = ProbeMove(*world, floor, node.pos.x, node.pos.y, hull, config.probe);
        if (probe.Reached() && std::fabs(probe.feet.z - node.pos.z) <= kNodeMatchTolerance)
        {
            return id;
        }
    }

    // Ни до одного не дошли пробником (например, entity слегка застряла в геометрии).
    // Узел в своей же клетке на своей высоте всё равно годится: "ходок" сам вытолкнет.
    const NavNode& nearest = grid.Node(m_candidates.front());
    if (Distance2D(nearest.pos, floor) <= grid.CellSize() &&
        std::fabs(nearest.pos.z - floor.z) <= config.probe.stepHeight)
    {
        return m_candidates.front();
    }
    return kInvalidNodeId;
}

PlanResult NavPathPlanner::Plan(const NavGrid& grid, const ICollisionWorld* world, const Vec3& fromFeet,
                                const Vec3& to, HullIndex hull, const PlanConfig& config)
{
    PlanResult result;
    if (config.risks && (config.risks->Cost(fromFeet, fromFeet) < 0 ||
                         config.risks->Cost(to, to) < 0)) return result;

    if (grid.NodeCount() == 0 || LayerOfHull(hull) != grid.Layer())
    {
        result.status = PlanStatus::NoStartNode;
        return result;
    }

    const int variant = VariantOfHull(hull);

    result.startNode = FindStartNode(grid, world, fromFeet, hull, config);
    if (result.startNode == kInvalidNodeId)
    {
        result.status = PlanStatus::NoStartNode;
        return result;
    }

    result.goalNode = grid.FindNearestNode(to, variant, config.goalSearchRadius, 1.5f);
    if (result.goalNode == kInvalidNodeId)
    {
        result.status = PlanStatus::NoGoalNode;
        return result;
    }

    const TravelGraph view(grid, world, hull, config);
    AStarOptions options;
    options.allowPartial = config.allowPartial;
    options.maxExpansions = config.maxExpansions;

    const AStarResult search = m_astar.Search(view, result.startNode, result.goalNode, m_nodePath, options);
    if (search == AStarResult::NotFound || m_nodePath.empty())
    {
        result.status = PlanStatus::NoPath;
        return result;
    }

    result.status = (search == AStarResult::Found) ? PlanStatus::Found : PlanStatus::Partial;
    result.endNode = m_nodePath.back();

    // --- Сглаживание ---
    // Срезанный отрезок не должен подходить к стенам ближе, чем это делал сырой путь
    // на том же участке, но и не обязан держаться дальше smoothWallDist: на открытом
    // месте путь идёт с запасом от углов, в узком коридоре — как есть.
    const std::vector<uint32_t>& nodes = m_nodePath;
    std::vector<int> ladderIds(nodes.size());
    std::vector<Traversal> actions(nodes.size(), Traversal::Walk);
    for (size_t i = 1; i < nodes.size(); ++i)
        actions[i] = view.Action(nodes[i-1], nodes[i], ladderIds[i]);
    const DirectPathPredicate canGoDirect = [&](size_t from, size_t toIndex) {
        for (size_t i = from + 1; i <= toIndex; ++i)
            if (actions[i] != Traversal::Walk) return false;
        if (config.risks && config.risks->Cost(grid.Node(nodes[from]).pos, grid.Node(nodes[toIndex]).pos) != 0)
            return false;
        uint8_t rawMin = kMaxWallDist;
        uint8_t rawFlags = grid.Node(nodes[toIndex]).flags;
        for (size_t i = from + 1; i < toIndex; ++i)
        {
            const NavNode& node = grid.Node(nodes[i]);
            rawMin = std::min(rawMin, node.wallDist[variant]);
            rawFlags |= node.flags;
        }
        const uint8_t required = std::max<uint8_t>(1, std::min(rawMin, config.smoothWallDist));
        // A* обошёл воду — значит и срезать через неё нельзя. Если же сырой путь сам
        // идёт по воде (иначе никак), запрещать её при срезании бессмысленно.
        const uint8_t avoid = static_cast<uint8_t>((kNodeWater | kNodeDeepWater) & ~rawFlags);
        return grid.LineOfSight(nodes[from], nodes[toIndex], variant, required, avoid);
    };

    const std::vector<size_t> kept = SmoothPathIndices(nodes.size(), canGoDirect, config.smoothLookahead);

    result.points.reserve(kept.size() + 1);
    for (size_t i = 0; i < kept.size(); ++i)
    {
        // Стартовый узел пропускаем: entity уже рядом с ним, и возврат к центру
        // клетки выглядел бы как рывок назад. Оставляем его, только если он вплотную
        // к стене — тогда срезать мимо него рискованно.
        if (i == 0 && kept.size() > 1 &&
            (!config.risks || config.risks->Cost(fromFeet, grid.Node(nodes[kept[1]]).pos) == 0) && actions[1] == Traversal::Walk && grid.Node(nodes[0]).wallDist[variant] >= 1)
        {
            continue;
        }
        const size_t index = kept[i];
        const Vec3 target = grid.Node(nodes[index]).pos;
        if (actions[index] == Traversal::Ladder)
        {
            const Vec3 start = result.points.back();
            const Vec3 low = start.z < target.z ? start : target;
            result.points.emplace_back(low.x, low.y, std::max(start.z, target.z));
            result.ladderIds.push_back(ladderIds[index]);
            result.actions.push_back(Traversal::Ladder);
        }
        result.points.push_back(target);
        result.ladderIds.push_back(ladderIds[index]);
        result.actions.push_back(actions[index]);
    }

    // --- Точная конечная точка ---
    if (result.status == PlanStatus::Found && world)
    {
        const NavNode& goal = grid.Node(result.goalNode);
        if (Distance2D(goal.pos, to) <= grid.CellSize() * 1.5f)
        {
            const ProbeResult probe = ProbeMove(*world, goal.pos, to.x, to.y, hull, config.probe);
            if ((!config.risks || config.risks->Cost(goal.pos, probe.feet) >= 0) && probe.kind == ProbeKind::Walk && Distance2D(probe.feet, goal.pos) > 1.0f)
            {
                if (result.points.size() == 1 && result.startNode == result.goalNode &&
                    (!config.risks || config.risks->Cost(fromFeet, probe.feet) == 0))
                {
                    result.points.clear(); // мы уже в клетке цели — идём сразу в точку
                }
                result.points.push_back(probe.feet);
            }
        }
    }

    if (result.points.empty())
    {
        result.points.push_back(grid.Node(result.endNode).pos);
    }

    result.actions.resize(result.points.size(), Traversal::Walk);
    return result;
}

} // namespace goldnav
