// GoldNavModule — синглтон, владеющий слоями навмеша, генераторами, планировщиком и
// "агентами" (entity, которых GoldNav сейчас ведёт). Единственная точка входа для
// metamod/hooks.cpp и для реализации публичного C API (см. goldnav_module.cpp).
#pragma once

#include <vector>
#include <string>
#include <unordered_map>

#include <extdll.h>

#include "goldnav_api.h"
#include "navmesh/nav_grid.h"
#include "navmesh/nav_generator.h"
#include "navmesh/nav_path_planner.h"
#include "pathfollower/path_follower.h"
#include "pathfollower/patrol.h"
#include "pathfollower/awareness.h"
#include "pathfollower/formation.h"
#include "navmesh/retreat.h"
#include "navmesh/tactics.h"
#include "navmesh/route_cache.h"
#include "navmesh/editor.h"
#include "navmesh/path_budget.h"
#include "metamod/engine_collision_world.h"
#include "metamod/obstacle_tracker.h"
#include "navmesh/obstacle_set.h"

namespace goldnav {

struct NavLayerData
{
    NavGrid grid;
    std::unique_ptr<NavGrid> overlay;
    const NavGrid& Routing() const { return overlay ? *overlay : grid; }
    NavMeshGenerator generator;
    bool started = false;     // генерация запускалась
    bool initialDone = false; // первичная заливка от спавнов завершена
    bool wasBusy = false;
    bool loaded = false;
    uint32_t geometry = 0;
    double startedAtMs = 0.0;
};

class GoldNavModule
{
public:
    static GoldNavModule& Instance();

    void OnServerActivate();
    void OnServerDeactivate();
    void OnStartFrame(float frameTime);

    bool IsReady() const { return Layer(NavLayer::Medium).initialDone; }
    bool IsHullReady(int hullType);

    bool FindPath(const Vec3& from, const Vec3& to, int hullType, std::vector<Vec3>& outPath);

    bool MoveEntityTo(edict_t* ent, const Vec3& goal, float speed, int hullType, int flags);
    void SetEntityPath(edict_t* ent, const std::vector<Vec3>& path, float speed);
    void StopEntity(edict_t* ent);
    int GetEntityState(edict_t* ent) const;

    void SetEventCallback(GoldNavEventCallback callback) { m_event = callback; }
    bool SmoothCrouch(edict_t* entity, float seconds);
    bool AutoAnimation(edict_t* entity, bool enabled);
    bool Strafe(edict_t* entity, edict_t* target);
    bool Vault(edict_t* entity, const Vector* landing, float height, float speed);
    bool SwimTo(edict_t* entity, const Vector* goal, float speed);
    bool SyncGait(edict_t* entity, bool enabled);
    bool OpenDoor(edict_t* entity, edict_t* door, float reach);
    bool PressButton(edict_t* entity, edict_t* button, float reach);
    bool BreakObstacle(edict_t* entity, edict_t* obstacle, float reach);
    bool RideLift(edict_t* entity, edict_t* lift, const Vector* exitPoint, float timeout, float speed);
    bool ViaTeleport(edict_t* entity, edict_t* trigger, const Vector* goal, float speed, float timeout);
    bool ViaLink(edict_t* entity, const Vector* entry, const Vector* destination, const Vector* goal, int action, float speed, float timeout);
    bool AutoDoors(edict_t* entity, bool enabled);
    bool Intercept(edict_t* entity, edict_t* target, float speed, float horizon, float stop);
    bool Adaptive(edict_t* entity, bool enabled, int threshold, float ttl, float penalty);
    bool RetreatFrom(edict_t* ent, edict_t* threat, float distance, float speed, bool strict, int flags);
    bool SeekCover(edict_t* ent, edict_t* target, float radius, float timeout, float speed, int flags);
    bool JoinFormation(edict_t* ent, edict_t* leader, int shape, int role, float spacing, float speed, int flags);
    bool PatrolStart(edict_t*, const Vector*, const float*, int, float, int, int);
    bool PatrolPause(edict_t*, bool);
    bool SetAcceleration(edict_t*, float, float);
    bool SetAutoCrouch(edict_t*, bool);
    bool SetCrowdOption(edict_t*, int, float);
    bool SurroundEntity(edict_t*, edict_t*, float, float, int);
    bool FollowEntity(edict_t*, edict_t*, float, float, int);
    bool SetAnimation(edict_t*, int, int, const char*, float);
    bool GetMotion(edict_t*, Vector*, Vector*, float*, int*) const;
    void GetStats(int*, float*) const;
    void SetMoveCallback(GoldNavMoveCallback callback) { m_callback = callback; }

    int SetRisk(int id, const Vector* center, float radius, float penalty, bool blocked, float ttl);
    void SetEntityJumpLength(edict_t* ent, float length);
    void SetRunSequence(edict_t* ent, int sequence);
    void SetEntityJumpHeight(edict_t* ent, float height);
    void SetEntityMaxDrop(edict_t* ent, float height);

    const PathBudget& Budget() const { return m_budget; }
    const RouteCache& Routes() const { return m_routes; }
    size_t ObstacleCount() const { return m_obstacles.Count(); }
    size_t TrackedObjectCount() const { return m_tracker.TrackedCount(); }

    void RequestRebuild();
    void ClearDiskCache();
    bool EditMap(const Edit& change, edict_t* viewer = nullptr, bool refresh = false);
    const RiskZones& Risks() const { return m_risks; }
    uint32_t MapChecksum() const { return m_bsp; }

    const NavLayerData& Layer(NavLayer layer) const { return m_layers[static_cast<size_t>(layer)]; }

    // Для отладочной отрисовки: оставшиеся точки путей всех идущих entity.
    void CollectActivePaths(std::vector<std::vector<Vec3>>& outPaths) const;
    size_t AgentCount() const { return m_agents.size(); }

private:
    GoldNavModule() = default;

    struct Animation {
        int sequence = -1, model = 0;
        float fps = 0, rate = 1, groundSpeed = 0;
    };
    struct Crossing
    {
        enum Kind { None, Link, Teleport, Lift } kind = None;
        int object = 0, serial = 0, phase = 0, action = 0;
        Vec3 destination, goal;
        float deadline = 0;
    };
    struct Agent
    {
        int serial = 0; // edict_t::serialnumber на момент запроса: защита от переиспользования слота
        int state = GOLDNAV_STATE_IDLE;
        float horizon=0;
        Crossing crossing;
        int special = 0;
        std::vector<Vector> waypoints;
        Formation formation;
        Tactic tactic;
        Retreat retreat;
        double queuedAt = -1, rank = -1;
        Patrol patrol;
        Vec3 goal;
        float speed = 0.0f;
        int hullType = GOLDNAV_HULL_AUTO;
        int flags = 0;

        unsigned request = 0;
        int target = 0, targetSerial = 0;
        float radius = 0;
        Vec3 slotOffset;
        bool slotValid = false, waitLadder = false;
        size_t slotCount = 0;
        float slotRetry = 0;
        float stopDistance = 0, refresh = 0, retry = 0, pursuitSpeed = 0;
        bool holding = false, started = false;
        std::vector<int> ladderIds;
        int ladder = 0, obstacle = -1;
        float peak = 0, stuckUntil = 0, landUntil = 0;
        bool jumping = false, airborne = false;
        Vec3 velocity;
        int runSequence = -1;
        float passageDeadline = 0, passageRetry = 0;
        bool replanOnLanding = false;
        float sequenceRate = 0, runStride = 0;
        float runFrame = 0;
        int previousSequence = -1;
        int runModel = 0;
        int savedSequence = -1;
        float savedRate = 0, savedFrame = 0;
        void Animate(edict_t* ent, bool running, int slot = GN_ANIM_IDLE, float speed = 0, float travel = 0);
        int playing = -1;
        FollowState follow;
        MoverState mover;
        Vec3 lastFeet;
        bool hasLastFeet = false;

        bool startSeeded = false;
        bool goalSeeded = false;
        int replans = 0;
        float sinceReplan = 0.0f;
        float pendingTime = 0.0f;
        float touchCooldown = 0.0f;
        bool removeRequested = false;
    };

    // Индивидуальные способности entity (см. GoldNav_SetEntityJumpHeight/MaxDrop).
    struct EntityParams
    {
        int serial = 0;
        float seconds = 0, blend = 0;
        int face = 0, faceSerial = 0;
        int syncGait = -1;
        bool automatic[GN_ANIM_COUNT]{};
        PassageMemory memory;
        bool autoDoors = false;
        bool autoCrouch = false, crouched = false;
        Vector originalMins, originalMaxs;
        int standingSequence = -1;
        float standingRate = 0, standingFrame = 0;
        Animation animations[GN_ANIM_COUNT];
        int avoidance = -1, priority = 0, pathPriority = 50;
        float acceleration = 0, braking = 0;
        float space = 36;
        float jumpLength = 0;
        float jumpHeight = 0.0f;
        float maxDrop = -1.0f; // < 0 — общий предел
    };

    struct FinishedEvent
    {
        int entityIndex, serial;
        unsigned request;
        int event, other;
        float value;
    };

    void Orient(edict_t*, EntityParams&, float);
    void SpecialStep(edict_t*, Agent&, float);
    bool Cross(edict_t*, Agent&, float);
    void UpdatePosture(edict_t*, Agent*, bool walking);
    void UpdateFormations();
    void UpdateCrowd();
    void Emit(int id, const Agent&, int event, int other = 0, float value = 0);
    bool UpdateTarget(int id, edict_t*, Agent&, const Vec3&, float);
    unsigned m_request = 0;
    int m_paths = 0;
    double m_frameMs = 0;
    unsigned m_frames = 0;
    GoldNavEventCallback m_event = nullptr;
    std::vector<Ladder> m_ladders;
    NavLayerData& LayerMutable(NavLayer layer) { return m_layers[static_cast<size_t>(layer)]; }
    NavLayerData& EnsureLayer(NavLayer layer);
    void StartLayer(NavLayerData& data, NavLayer layer);
    void TickGeneration();

    PlanConfig MakePlanConfig(int flags, const edict_t* ent) const;
    const EntityParams* ParamsOf(const edict_t* ent) const;
    EntityParams* ParamsFor(edict_t* ent);
    float JumpHeightOf(const edict_t* ent) const;
    bool IsBeingMoved(int entIndex) const;
    void InvalidateRegion(const DirtyBox& box);
    void UpdateDynamicObjects();
    void UpdateAgent(int entIndex, Agent& agent, float frameTime);
    void TryPlan(edict_t*, Agent&, const EntityHullInfo&);
    void PlanAgent(edict_t* ent, Agent& agent, const EntityHullInfo& hull);
    void FinishAgent(int entIndex, edict_t* ent, Agent& agent, int state);

    Agent* BeginAgent(edict_t* ent, int& outIndex);
    static bool IsValidEntity(const edict_t* ent);

    NavLayerData m_layers[static_cast<size_t>(NavLayer::Count)];
    EngineCollisionWorld m_world;                     // карта и brush-энтити (трассы движка)
    ObstacleSet m_obstacles;                          // коробки стоящих entity
    ObstacleWorld m_navWorld{ m_world, m_obstacles }; // то, что видит навмеш: карта + коробки
    ObstacleTracker m_tracker;
    std::vector<DirtyBox> m_dirty;
    RiskZones m_risks;
    bool m_navChanged = false;
    std::unordered_map<int, EntityParams> m_params;   // ключ — ENTINDEX
    PathBudget m_budget;
    RouteCache m_routes;
    PlanResult PlanCached(const NavGrid&, const RouteKey&, const PlanConfig&);
    NavPathPlanner m_planner;
    PathFollower m_follower;

    std::unordered_map<int, Agent> m_agents; // ключ — ENTINDEX
    std::vector<int> m_updateOrder;
    std::vector<FinishedEvent> m_finished;
    bool m_updating = false;
    Editor m_editor;
    bool m_editorInitialized = false;
    std::string m_editFile;
    std::string m_cachePrefix;
    uint32_t m_bsp = 0;
    bool m_rebuilding = false;
    std::string GridFile(NavLayer layer) const;
    void InitMapFiles();
    bool m_active = false;
    GoldNavMoveCallback m_callback = nullptr;
};

} // namespace goldnav
