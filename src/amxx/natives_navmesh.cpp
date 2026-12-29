#include "natives_navmesh.h"

// amxxmodule.h — главный заголовок AMXX SDK (public/sdk). USE_METAMOD НЕ определён
// (см. moduleconfig.h) — этот модуль не хукает Metamod/движок сам, поэтому не имеет
// своего g_engfuncs; для entity index -> edict_t* используется GoldNav_EdictByIndex
// из goldnav_mm (единственное место с реальным доступом к движку).
#include <amxxmodule.h>

// Из goldnav_api.h нужны только типы HLSDK (Vector/edict_t) и константы. goldnav_amxx
// НЕ линкуется на goldnav_mm: функции GoldNav_* ищутся в уже загруженном goldnav_mm
// при первом вызове натива (см. BindApi ниже).
#include "core/goldnav_api.h"

#include <vector>

#if !defined(_WIN32)
    #include <dlfcn.h>
#endif
// На Windows windows.h уже подключён через extdll.h (goldnav_api.h).

namespace goldnav {

namespace {

// Причина отказа от линковки на goldnav_mm: AMXX загружает модули РАНЬШЕ, чем Metamod
// подключает goldnav_mm, и не знает, где на конкретном сервере лежит goldnav_mm.so —
// при DT_NEEDED-зависимости dlopen() модуля падал (воспроизведено на живом сервере).
// Вместо этого функции берутся через dlsym/GetProcAddress из уже загруженного
// goldnav_mm в момент первого вызова натива.
struct GoldNavApi
{
    decltype(&GoldNav_SmoothCrouch) SmoothCrouch = nullptr;
    decltype(&GoldNav_AutoAnimation) AutoAnimation = nullptr;
    decltype(&GoldNav_Strafe) Strafe = nullptr;
    decltype(&GoldNav_Vault) Vault = nullptr;
    decltype(&GoldNav_SwimTo) SwimTo = nullptr;
    decltype(&GoldNav_SyncGait) SyncGait = nullptr;
    decltype(&GoldNav_OpenDoor) OpenDoor = nullptr;
    decltype(&GoldNav_PressButton) PressButton = nullptr;
    decltype(&GoldNav_BreakObstacle) BreakObstacle = nullptr;
    decltype(&GoldNav_RideLift) RideLift = nullptr;
    decltype(&GoldNav_ViaTeleport) ViaTeleport = nullptr;
    decltype(&GoldNav_ViaLink) ViaLink = nullptr;
    decltype(&GoldNav_AutoDoors) AutoDoors = nullptr;
    decltype(&GoldNav_Intercept) Intercept = nullptr;
    decltype(&GoldNav_Adaptive) Adaptive = nullptr;
    decltype(&GoldNav_RetreatFrom) RetreatFrom = nullptr;
    decltype(&GoldNav_SeekCover) SeekCover = nullptr;
    decltype(&GoldNav_Editor) Editor = nullptr;
    decltype(&GoldNav_JoinFormation) JoinFormation = nullptr;
    decltype(&GoldNav_PatrolStart) PatrolStart = nullptr;
    decltype(&GoldNav_PatrolPause) PatrolPause = nullptr;
    decltype(&GoldNav_SetAcceleration) SetAcceleration = nullptr;
    decltype(&GoldNav_SetAutoCrouch) SetAutoCrouch = nullptr;
    decltype(&GoldNav_SetCrowdOption) SetCrowdOption = nullptr;
    decltype(&GoldNav_SurroundEntity) SurroundEntity = nullptr;
    decltype(&GoldNav_FollowEntity) FollowEntity = nullptr;
    decltype(&GoldNav_GetMotion) GetMotion = nullptr;
    decltype(&GoldNav_SetAnimation) SetAnimation = nullptr;
    decltype(&GoldNav_SetEventCallback) SetEventCallback = nullptr;
    decltype(&GoldNav_GetStats) GetStats = nullptr;
    bool (*FindPath)(const Vector*, const Vector*, Vector*, int, int*, int) = nullptr;
    bool (*FindPathToEntity)(edict_t*, const Vector*, Vector*, int, int*, int) = nullptr;
    bool (*MoveEntityTo)(edict_t*, const Vector*, float, int, int) = nullptr;
    void (*MoveEntityAlongPath)(edict_t*, const Vector*, int, float) = nullptr;
    void (*StopFollowing)(edict_t*) = nullptr;
    int (*GetEntityState)(edict_t*) = nullptr;
    void (*SetRunSequence)(edict_t*, int) = nullptr;
    int (*SetRisk)(int, const Vector*, float, float, bool, float) = nullptr;
    void (*SetEntityJumpLength)(edict_t*, float) = nullptr;
    void (*SetEntityJumpHeight)(edict_t*, float) = nullptr;
    void (*SetEntityMaxDrop)(edict_t*, float) = nullptr;
    bool (*IsNavMeshReady)() = nullptr;
    bool (*IsHullReady)(int) = nullptr;
    void (*SetMoveCallback)(GoldNavMoveCallback) = nullptr;
    edict_t* (*EdictByIndex)(int) = nullptr;
};

GoldNavApi g_api;
bool g_apiBound = false;
int g_fwdMoveFinished = -1;

#if defined(_WIN32)
void* ResolveSymbol(const char* name)
{
    HMODULE module = GetModuleHandleA("goldnav_mm.dll");
    if (!module)
    {
        module = GetModuleHandleA("libgoldnav_mm.dll"); // mingw-сборка добавляет префикс lib
    }
    return module ? reinterpret_cast<void*>(GetProcAddress(module, name)) : nullptr;
}
#else
void* ResolveSymbol(const char* name)
{
    static void* handle = nullptr;
    if (!handle)
    {
        // RTLD_NOLOAD: только найти уже загруженный Metamod-ом goldnav_mm (по SONAME
        // "goldnav_mm.so", независимо от директории), ничего не загружая самим.
        handle = dlopen("goldnav_mm.so", RTLD_NOW | RTLD_NOLOAD);
    }
    return handle ? dlsym(handle, name) : nullptr;
}
#endif

template <typename T>
bool Resolve(T& target, const char* name)
{
    target = reinterpret_cast<T>(ResolveSymbol(name));
    return target != nullptr;
}

// Вызывается goldnav_mm, когда ведение entity закончилось -> forward в плагины.
void OnMoveFinished(int entityIndex, int state)
{
    if (g_fwdMoveFinished >= 0)
    {
        MF_ExecuteForward(g_fwdMoveFinished, static_cast<cell>(entityIndex), static_cast<cell>(state));
    }
}

int g_break = -1;
int g_events[GN_EVENT_COUNT];
const char* const g_names[GN_EVENT_COUNT] = {
    "goldnav_move_started",
    "goldnav_jump_started",
    "goldnav_landed",
    "goldnav_ladder_started",
    "goldnav_ladder_finished",
    "goldnav_stuck",
    "goldnav_path_recalculated",
    "goldnav_target_lost",
    "goldnav_obstacle_detected",
    "goldnav_crouch_changed",
    "goldnav_patrol_point",
    "goldnav_retreat_result",
    "goldnav_cover_result",
    "goldnav_formation_compact", "goldnav_link_started"
};
bool g_registered = false;

void OnEvent(int id, int type, int other, float value)
{
    if (!g_registered || type < 0 || type >= GN_EVENT_COUNT || g_events[type] < 0) return;
    if (type == GN_STARTED || type == GN_JUMPED || type == GN_REPLANNED)
        MF_ExecuteForward(g_events[type], static_cast<cell>(id));
    else
        MF_ExecuteForward(g_events[type], static_cast<cell>(id), type == GN_LANDED ? amx_ftoc(value) : static_cast<cell>(other));
}

bool BindApi()
{
    if (g_apiBound)
    {
        return true;
    }

    GoldNavApi api;
    bool ok = true;
    ok = Resolve(api.SmoothCrouch, "GoldNav_SmoothCrouch") && ok;
    ok = Resolve(api.AutoAnimation, "GoldNav_AutoAnimation") && ok;
    ok = Resolve(api.Strafe, "GoldNav_Strafe") && ok;
    ok = Resolve(api.Vault, "GoldNav_Vault") && ok;
    ok = Resolve(api.SwimTo, "GoldNav_SwimTo") && ok;
    ok = Resolve(api.SyncGait, "GoldNav_SyncGait") && ok;
    ok = Resolve(api.OpenDoor, "GoldNav_OpenDoor") && ok;
    ok = Resolve(api.PressButton, "GoldNav_PressButton") && ok;
    ok = Resolve(api.BreakObstacle, "GoldNav_BreakObstacle") && ok;
    ok = Resolve(api.RideLift, "GoldNav_RideLift") && ok;
    ok = Resolve(api.ViaTeleport, "GoldNav_ViaTeleport") && ok;
    ok = Resolve(api.ViaLink, "GoldNav_ViaLink") && ok;
    ok = Resolve(api.AutoDoors, "GoldNav_AutoDoors") && ok;
    ok = Resolve(api.Intercept, "GoldNav_Intercept") && ok;
    ok = Resolve(api.Adaptive, "GoldNav_Adaptive") && ok;
    ok = Resolve(api.RetreatFrom, "GoldNav_RetreatFrom") && ok;
    ok = Resolve(api.SeekCover, "GoldNav_SeekCover") && ok;
    ok = Resolve(api.Editor,"GoldNav_Editor") && ok;
    ok = Resolve(api.JoinFormation, "GoldNav_JoinFormation") && ok;
    ok = Resolve(api.PatrolStart, "GoldNav_PatrolStart") && ok;
    ok = Resolve(api.PatrolPause, "GoldNav_PatrolPause") && ok;
    ok = Resolve(api.SetAcceleration, "GoldNav_SetAcceleration") && ok;
    ok = Resolve(api.SetAutoCrouch, "GoldNav_SetAutoCrouch") && ok;
    ok = Resolve(api.SetCrowdOption, "GoldNav_SetCrowdOption") && ok;
    ok = Resolve(api.SurroundEntity, "GoldNav_SurroundEntity") && ok;
    ok = Resolve(api.FollowEntity, "GoldNav_FollowEntity") && ok;
    ok = Resolve(api.GetMotion, "GoldNav_GetMotion") && ok;
    ok = Resolve(api.SetAnimation, "GoldNav_SetAnimation") && ok;
    ok = Resolve(api.SetEventCallback, "GoldNav_SetEventCallback") && ok;
    ok = Resolve(api.GetStats, "GoldNav_GetStats") && ok;
    ok = Resolve(api.FindPath, "GoldNav_FindPath") && ok;
    ok = Resolve(api.FindPathToEntity, "GoldNav_FindPathToEntity") && ok;
    ok = Resolve(api.MoveEntityTo, "GoldNav_MoveEntityTo") && ok;
    ok = Resolve(api.MoveEntityAlongPath, "GoldNav_MoveEntityAlongPath") && ok;
    ok = Resolve(api.StopFollowing, "GoldNav_StopFollowing") && ok;
    ok = Resolve(api.GetEntityState, "GoldNav_GetEntityState") && ok;
    ok = Resolve(api.SetRunSequence, "GoldNav_SetRunSequence") && ok;
    ok = Resolve(api.SetRisk, "GoldNav_SetRisk") && ok;
    ok = Resolve(api.SetEntityJumpLength, "GoldNav_SetEntityJumpLength") && ok;
    ok = Resolve(api.SetEntityJumpHeight, "GoldNav_SetEntityJumpHeight") && ok;
    ok = Resolve(api.SetEntityMaxDrop, "GoldNav_SetEntityMaxDrop") && ok;
    ok = Resolve(api.IsNavMeshReady, "GoldNav_IsNavMeshReady") && ok;
    ok = Resolve(api.IsHullReady, "GoldNav_IsHullReady") && ok;
    ok = Resolve(api.SetMoveCallback, "GoldNav_SetMoveCallback") && ok;
    ok = Resolve(api.EdictByIndex, "GoldNav_EdictByIndex") && ok;
    if (!ok)
    {
        return false;
    }

    g_api = api;
    g_apiBound = true;
    g_api.SetEventCallback(OnEvent);
    g_api.SetMoveCallback(OnMoveFinished);
    return true;
}

// Для натусов, которые не могут вернуть осмысленный результат без goldnav_mm.
bool RequireApi(AMX* amx, const char* nativeName)
{
    if (BindApi())
    {
        return true;
    }
    MF_LogError(amx, AMX_ERR_NATIVE,
                "%s: goldnav_mm is not loaded by Metamod, or its version does not match goldnav_amxx "
                "(check plugins.ini / `meta list`)", nativeName);
    return false;
}

edict_t* RequireEntity(AMX* amx, const char* nativeName, cell index)
{
    edict_t* entity = g_api.EdictByIndex(static_cast<int>(index));
    if (!entity)
    {
        MF_LogError(amx, AMX_ERR_NATIVE, "%s: invalid entity index %d", nativeName, static_cast<int>(index));
    }
    return entity;
}

Vector ReadVector(AMX* amx, cell param)
{
    cell* addr = MF_GetAmxAddr(amx, param);
    return Vector(amx_ctof(addr[0]), amx_ctof(addr[1]), amx_ctof(addr[2]));
}

// Верхний предел длины пути на один вызов — соответствует NavMesh::kMaxPathLength.
constexpr int kNativeMaxPathLength = 256;

// Общая часть find_path/find_path_to_entity: вызвать поиск и разложить путь в плоский
// cell-массив x0,y0,z0, x1,y1,z1, ...
template <typename TSearch>
cell RunPathSearch(AMX* amx, cell outPathParam, cell maxLenParam, cell outLenParam, TSearch search)
{
    cell* outLenAddr = MF_GetAmxAddr(amx, outLenParam);
    *outLenAddr = 0;

    const int requested = static_cast<int>(maxLenParam);
    const int maxLen = requested > kNativeMaxPathLength ? kNativeMaxPathLength : requested;
    if (maxLen <= 0)
    {
        return 0;
    }

    std::vector<Vector> path(static_cast<size_t>(maxLen));
    int actualLen = 0;
    if (!search(path.data(), maxLen, &actualLen))
    {
        return 0;
    }

    cell* outPathAddr = MF_GetAmxAddr(amx, outPathParam);
    for (int i = 0; i < actualLen; ++i)
    {
        outPathAddr[i * 3 + 0] = amx_ftoc(path[static_cast<size_t>(i)].x);
        outPathAddr[i * 3 + 1] = amx_ftoc(path[static_cast<size_t>(i)].y);
        outPathAddr[i * 3 + 2] = amx_ftoc(path[static_cast<size_t>(i)].z);
    }
    *outLenAddr = actualLen;
    return 1;
}

// native bool:goldnav_find_path(const Float:from[3], const Float:to[3], Float:outPath[], maxLen, &outLen, hull = GOLDNAV_HULL_STANDING);
// outPath — ПЛОСКИЙ массив длиной maxLen*3, НЕ Float[][3]: 2D-массивы как параметры
// натусов в Pawn устроены через таблицу смещений, плоский массив этого избегает.
cell AMX_NATIVE_CALL native_goldnav_find_path(AMX* amx, cell* params)
{
    enum { arg_from = 1, arg_to, arg_outpath, arg_maxlen, arg_outlen, arg_hull };

    if (!RequireApi(amx, "goldnav_find_path"))
    {
        *MF_GetAmxAddr(amx, params[arg_outlen]) = 0;
        return 0;
    }

    const Vector from = ReadVector(amx, params[arg_from]);
    const Vector to = ReadVector(amx, params[arg_to]);
    const int hull = static_cast<int>(params[arg_hull]);

    return RunPathSearch(amx, params[arg_outpath], params[arg_maxlen], params[arg_outlen],
                         [&](Vector* out, int maxLen, int* outLen) {
                             return g_api.FindPath(&from, &to, out, maxLen, outLen, hull);
                         });
}

// native bool:goldnav_find_path_to_entity(entity, const Float:from[3], Float:outPath[], maxLen, &outLen, hull = GOLDNAV_HULL_STANDING);
cell AMX_NATIVE_CALL native_goldnav_find_path_to_entity(AMX* amx, cell* params)
{
    enum { arg_entity = 1, arg_from, arg_outpath, arg_maxlen, arg_outlen, arg_hull };

    *MF_GetAmxAddr(amx, params[arg_outlen]) = 0;
    if (!RequireApi(amx, "goldnav_find_path_to_entity"))
    {
        return 0;
    }

    edict_t* entity = RequireEntity(amx, "goldnav_find_path_to_entity", params[arg_entity]);
    if (!entity)
    {
        return 0;
    }

    const Vector from = ReadVector(amx, params[arg_from]);
    const int hull = static_cast<int>(params[arg_hull]);

    return RunPathSearch(amx, params[arg_outpath], params[arg_maxlen], params[arg_outlen],
                         [&](Vector* out, int maxLen, int* outLen) {
                             return g_api.FindPathToEntity(entity, &from, out, maxLen, outLen, hull);
                         });
}

// native bool:goldnav_move_to(entity, const Float:goal[3], Float:speed = 200.0, hull = GOLDNAV_HULL_AUTO, flags = 0, run_sequence = -1);
cell AMX_NATIVE_CALL native_goldnav_move_to(AMX* amx, cell* params)
{
    enum { arg_entity = 1, arg_goal, arg_speed, arg_hull, arg_flags, arg_sequence };

    if (!RequireApi(amx, "goldnav_move_to"))
    {
        return 0;
    }

    edict_t* entity = RequireEntity(amx, "goldnav_move_to", params[arg_entity]);
    if (!entity)
    {
        return 0;
    }

    const Vector goal = ReadVector(amx, params[arg_goal]);
    const bool started = g_api.MoveEntityTo(entity, &goal, amx_ctof(params[arg_speed]),
                              static_cast<int>(params[arg_hull]), static_cast<int>(params[arg_flags]));
    if (started && params[0] >= arg_sequence * static_cast<cell>(sizeof(cell)) && params[arg_sequence] >= 0)
        g_api.SetRunSequence(entity, params[arg_sequence]);
    return started ? 1 : 0;
}

// native goldnav_move_along_path(entity, const Float:path[], pathLen, Float:speed);
// path — плоский массив длиной pathLen*3 (см. комментарий над find_path).
cell AMX_NATIVE_CALL native_goldnav_move_along_path(AMX* amx, cell* params)
{
    enum { arg_entity = 1, arg_path, arg_pathlen, arg_speed };

    if (!RequireApi(amx, "goldnav_move_along_path"))
    {
        return 0;
    }

    edict_t* entity = RequireEntity(amx, "goldnav_move_along_path", params[arg_entity]);
    if (!entity)
    {
        return 0;
    }

    const int pathLen = static_cast<int>(params[arg_pathlen]);
    if (pathLen <= 0 || pathLen > 4096)
    {
        return 0;
    }

    cell* pathAddr = MF_GetAmxAddr(amx, params[arg_path]);
    std::vector<Vector> path(static_cast<size_t>(pathLen));
    for (int i = 0; i < pathLen; ++i)
    {
        path[static_cast<size_t>(i)] = Vector(
            amx_ctof(pathAddr[i * 3 + 0]),
            amx_ctof(pathAddr[i * 3 + 1]),
            amx_ctof(pathAddr[i * 3 + 2]));
    }

    g_api.MoveEntityAlongPath(entity, path.data(), pathLen, amx_ctof(params[arg_speed]));
    return 1;
}

// native goldnav_stop_following(entity);
cell AMX_NATIVE_CALL native_goldnav_stop_following(AMX* amx, cell* params)
{
    enum { arg_entity = 1 };

    if (!RequireApi(amx, "goldnav_stop_following"))
    {
        return 0;
    }

    // Entity могли уже удалить — это не ошибка: останавливать просто нечего.
    edict_t* entity = g_api.EdictByIndex(static_cast<int>(params[arg_entity]));
    if (!entity)
    {
        return 0;
    }

    g_api.StopFollowing(entity);
    return 1;
}

// native goldnav_set_jump_height(entity, Float:height);
cell AMX_NATIVE_CALL native_goldnav_set_jump_height(AMX* amx, cell* params)
{
    if (!RequireApi(amx, "goldnav_set_jump_height"))
    {
        return 0;
    }
    edict_t* entity = RequireEntity(amx, "goldnav_set_jump_height", params[1]);
    if (!entity)
    {
        return 0;
    }
    g_api.SetEntityJumpHeight(entity, amx_ctof(params[2]));
    return 1;
}

// native goldnav_set_jump_length(entity, Float:length);
cell AMX_NATIVE_CALL native_goldnav_set_jump_length(AMX* amx, cell* params)
{
    if (!RequireApi(amx, "goldnav_set_jump_length"))
    {
        return 0;
    }
    edict_t* entity = RequireEntity(amx, "goldnav_set_jump_length", params[1]);
    if (!entity)
    {
        return 0;
    }
    g_api.SetEntityJumpLength(entity, amx_ctof(params[2]));
    return 1;
}

// native goldnav_set_max_drop(entity, Float:height);
cell AMX_NATIVE_CALL native_goldnav_set_max_drop(AMX* amx, cell* params)
{
    if (!RequireApi(amx, "goldnav_set_max_drop"))
    {
        return 0;
    }
    edict_t* entity = RequireEntity(amx, "goldnav_set_max_drop", params[1]);
    if (!entity)
    {
        return 0;
    }
    g_api.SetEntityMaxDrop(entity, amx_ctof(params[2]));
    return 1;
}

// native goldnav_get_state(entity);
cell AMX_NATIVE_CALL native_goldnav_get_state(AMX* /*amx*/, cell* params)
{
    enum { arg_entity = 1 };

    if (!BindApi())
    {
        return GOLDNAV_STATE_IDLE;
    }

    edict_t* entity = g_api.EdictByIndex(static_cast<int>(params[arg_entity]));
    return entity ? g_api.GetEntityState(entity) : GOLDNAV_STATE_IDLE;
}

// native bool:goldnav_is_ready(hull = GOLDNAV_HULL_STANDING);
cell AMX_NATIVE_CALL native_goldnav_is_ready(AMX* /*amx*/, cell* params)
{
    // Без goldnav_mm (ещё не загружен/не подключён) — просто "не готов", не ошибка:
    // плагины опрашивают этот натив перед использованием остальных.
    if (!BindApi())
    {
        return 0;
    }

    // Старые плагины вызывают goldnav_is_ready() без аргументов.
    const int argCount = static_cast<int>(params[0] / sizeof(cell));
    if (argCount < 1)
    {
        return g_api.IsNavMeshReady() ? 1 : 0;
    }
    return g_api.IsHullReady(static_cast<int>(params[1])) ? 1 : 0;
}

template<int option>
cell AMX_NATIVE_CALL CrowdOption(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_set_avoidance")) return 0;
    return g_api.SetCrowdOption(g_api.EdictByIndex(p[1]),option,option==1 ? amx_ctof(p[2]) : float(p[2]));
}

cell AMX_NATIVE_CALL Surround(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_surround_entity")) return 0;
    return g_api.SurroundEntity(g_api.EdictByIndex(p[1]),g_api.EdictByIndex(p[2]),
                               amx_ctof(p[3]),amx_ctof(p[4]),p[5]);
}

cell AMX_NATIVE_CALL Follow(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_follow_entity")) return 0;
    return g_api.FollowEntity(g_api.EdictByIndex(p[1]),g_api.EdictByIndex(p[2]),
                              amx_ctof(p[3]),amx_ctof(p[4]),p[5]);
}

template<bool named>
cell AMX_NATIVE_CALL Animation(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_set_animation")) return 0;
    int len = 0;
    const char* name = named ? MF_GetAmxString(amx,p[3],0,&len) : nullptr;
    return g_api.SetAnimation(g_api.EdictByIndex(p[1]),p[2],named ? -1 : p[3],name,amx_ctof(p[4]));
}

template<int query>
cell AMX_NATIVE_CALL Motion(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_get_motion")) return 0;
    Vector v, next;
    float left;
    int bits;
    auto* e = g_api.EdictByIndex(p[1]);
    bool hasNext = g_api.GetMotion(e,&v,&next,query == 3 ? &left : nullptr,&bits);
    if constexpr (query < 2)
    {
        cell* out = MF_GetAmxAddr(amx,p[2]);
        const Vector& src = query == 0 ? v : next;
        for (int i=0;i<3;++i) out[i] = amx_ftoc(src[i]);
        return query == 0 ? e != nullptr : hasNext;
    }
    else if constexpr (query == 2)
    {
        float speed = v.Length();
        return amx_ftoc(speed);
    }
    else if constexpr (query == 3) return amx_ftoc(left);
    else return (bits >> (query-4)) & 1;
}

cell AMX_NATIVE_CALL Stats(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_get_stats")) return 0;
    int n[5];
    float ms;
    g_api.GetStats(n,&ms);
    for (int i=0;i<5;++i) *MF_GetAmxAddr(amx,p[i+1]) = n[i];
    *MF_GetAmxAddr(amx,p[6]) = amx_ftoc(ms);
    return 1;
}

cell AMX_NATIVE_CALL SetRisk(AMX* amx, cell* p)
{
    if (!RequireApi(amx, "goldnav_set_risk") || p[0] < 6 * int(sizeof(cell))) return 0;
    const Vector center = ReadVector(amx, p[2]);
    return g_api.SetRisk(p[1], &center, amx_ctof(p[3]), amx_ctof(p[4]), p[5] != 0, amx_ctof(p[6]));
}

cell AMX_NATIVE_CALL RemoveRisk(AMX* amx, cell* p)
{
    return RequireApi(amx, "goldnav_remove_risk") && p[0] >= int(sizeof(cell)) &&
           g_api.SetRisk(p[1], nullptr, 0, 0, false, 0);
}

cell AMX_NATIVE_CALL AutoCrouch(AMX* amx, cell* p)
{
    return RequireApi(amx, "goldnav_set_auto_crouch") && p[0] >= 2 * int(sizeof(cell)) &&
           g_api.SetAutoCrouch(g_api.EdictByIndex(p[1]), p[2] != 0);
}

cell AMX_NATIVE_CALL Acceleration(AMX* amx, cell* p)
{
    return RequireApi(amx, "goldnav_set_acceleration") && p[0] >= 3 * int(sizeof(cell)) &&
           g_api.SetAcceleration(g_api.EdictByIndex(p[1]), amx_ctof(p[2]), amx_ctof(p[3]));
}

cell AMX_NATIVE_CALL StartPatrol(AMX* amx, cell* p)
{
    if (!RequireApi(amx, "goldnav_patrol") || p[0] < 7 * int(sizeof(cell)) || p[4] < 1 || p[4] > 128)
        return 0;
    auto* xyz = MF_GetAmxAddr(amx, p[2]);
    auto* times = MF_GetAmxAddr(amx, p[3]);
    std::vector<Vector> points(p[4]);
    std::vector<float> waits(p[4]);
    for (int i = 0; i < p[4]; ++i)
    {
        points[i] = Vector(amx_ctof(xyz[3*i]),amx_ctof(xyz[3*i+1]),amx_ctof(xyz[3*i+2]));
        waits[i] = amx_ctof(times[i]);
    }
    return g_api.PatrolStart(g_api.EdictByIndex(p[1]),points.data(),waits.data(),p[4],amx_ctof(p[5]),p[6],p[7]);
}

cell AMX_NATIVE_CALL PausePatrol(AMX* amx, cell* p)
{
    return RequireApi(amx, "goldnav_patrol_pause") && p[0] >= 2 * int(sizeof(cell)) &&
           g_api.PatrolPause(g_api.EdictByIndex(p[1]),p[2] != 0);
}

cell AMX_NATIVE_CALL NativeSmoothCrouch(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_smooth_crouch") || p[0] < 2 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1]))) return 0;
    return g_api.SmoothCrouch(g_api.EdictByIndex(p[1]), amx_ctof(p[2]));
}

cell AMX_NATIVE_CALL NativeAutoAnimation(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_auto_animation") || p[0] < 2 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1]))) return 0;
    return g_api.AutoAnimation(g_api.EdictByIndex(p[1]), p[2] != 0);
}

cell AMX_NATIVE_CALL NativeStrafe(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_strafe") || p[0] < 2 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1])) || (p[2] && !g_api.EdictByIndex(p[2]))) return 0;
    return g_api.Strafe(g_api.EdictByIndex(p[1]), p[2] ? g_api.EdictByIndex(p[2]) : nullptr);
}

cell AMX_NATIVE_CALL NativeVault(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_vault") || p[0] < 4 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1]))) return 0;
    const Vector landing = ReadVector(amx,p[2]);
    return g_api.Vault(g_api.EdictByIndex(p[1]), &landing, amx_ctof(p[3]), amx_ctof(p[4]));
}

cell AMX_NATIVE_CALL NativeSwimTo(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_swim_to") || p[0] < 3 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1]))) return 0;
    const Vector goal = ReadVector(amx,p[2]);
    return g_api.SwimTo(g_api.EdictByIndex(p[1]), &goal, amx_ctof(p[3]));
}

cell AMX_NATIVE_CALL NativeSyncGait(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_sync_gait") || p[0] < 2 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1]))) return 0;
    return g_api.SyncGait(g_api.EdictByIndex(p[1]), p[2] != 0);
}

cell AMX_NATIVE_CALL NativeOpenDoor(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_open_door") || p[0] < 3 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1])) || (p[2] && !g_api.EdictByIndex(p[2]))) return 0;
    return g_api.OpenDoor(g_api.EdictByIndex(p[1]), g_api.EdictByIndex(p[2]), amx_ctof(p[3]));
}

cell AMX_NATIVE_CALL NativePressButton(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_press_button") || p[0] < 3 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1])) || (p[2] && !g_api.EdictByIndex(p[2]))) return 0;
    return g_api.PressButton(g_api.EdictByIndex(p[1]), g_api.EdictByIndex(p[2]), amx_ctof(p[3]));
}

cell AMX_NATIVE_CALL NativeBreakObstacle(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_break_obstacle") || p[0] < 3 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1])) || (p[2] && !g_api.EdictByIndex(p[2]))) return 0;
    if (!g_registered || g_break<0 || !g_api.BreakObstacle(g_api.EdictByIndex(p[1]), g_api.EdictByIndex(p[2]), amx_ctof(p[3]))) return 0;
    MF_ExecuteForward(g_break,p[1],p[2]);
    return 1;
}

cell AMX_NATIVE_CALL NativeRideLift(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_ride_lift") || p[0] < 5 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1])) || (p[2] && !g_api.EdictByIndex(p[2]))) return 0;
    const Vector exitPoint = ReadVector(amx,p[3]);
    return g_api.RideLift(g_api.EdictByIndex(p[1]), g_api.EdictByIndex(p[2]), &exitPoint, amx_ctof(p[4]), amx_ctof(p[5]));
}

cell AMX_NATIVE_CALL NativeViaTeleport(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_via_teleport") || p[0] < 5 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1])) || (p[2] && !g_api.EdictByIndex(p[2]))) return 0;
    const Vector goal = ReadVector(amx,p[3]);
    return g_api.ViaTeleport(g_api.EdictByIndex(p[1]), g_api.EdictByIndex(p[2]), &goal, amx_ctof(p[4]), amx_ctof(p[5]));
}

cell AMX_NATIVE_CALL NativeViaLink(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_via_link") || p[0] < 7 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1]))) return 0;
    const Vector entry = ReadVector(amx,p[2]);
    const Vector destination = ReadVector(amx,p[3]);
    const Vector goal = ReadVector(amx,p[4]);
    return g_api.ViaLink(g_api.EdictByIndex(p[1]), &entry, &destination, &goal, p[5], amx_ctof(p[6]), amx_ctof(p[7]));
}

cell AMX_NATIVE_CALL NativeAutoDoors(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_auto_doors") || p[0] < 2 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1]))) return 0;
    return g_api.AutoDoors(g_api.EdictByIndex(p[1]), p[2] != 0);
}

cell AMX_NATIVE_CALL NativeIntercept(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_intercept") || p[0] < 5 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1])) || (p[2] && !g_api.EdictByIndex(p[2]))) return 0;
    return g_api.Intercept(g_api.EdictByIndex(p[1]), g_api.EdictByIndex(p[2]), amx_ctof(p[3]), amx_ctof(p[4]), amx_ctof(p[5]));
}

cell AMX_NATIVE_CALL NativeAdaptive(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_adaptive") || p[0] < 5 * int(sizeof(cell)) || (p[1] && !g_api.EdictByIndex(p[1]))) return 0;
    return g_api.Adaptive(g_api.EdictByIndex(p[1]), p[2] != 0, p[3], amx_ctof(p[4]), amx_ctof(p[5]));
}

cell AMX_NATIVE_CALL NativeRetreatFrom(AMX* amx, cell* p)
{
    if (!RequireApi(amx, "goldnav_retreat") || p[0] < 6 * int(sizeof(cell))) return 0;
    return g_api.RetreatFrom(g_api.EdictByIndex(p[1]), g_api.EdictByIndex(p[2]), amx_ctof(p[3]), amx_ctof(p[4]), p[5] != 0, p[6]);
}

cell AMX_NATIVE_CALL NativeSeekCover(AMX* amx, cell* p)
{
    if (!RequireApi(amx, "goldnav_seek_cover") || p[0] < 6 * int(sizeof(cell))) return 0;
    return g_api.SeekCover(g_api.EdictByIndex(p[1]), g_api.EdictByIndex(p[2]), amx_ctof(p[3]), amx_ctof(p[4]), amx_ctof(p[5]), p[6]);
}

cell AMX_NATIVE_CALL NativeJoinFormation(AMX* amx, cell* p)
{
    if (!RequireApi(amx, "goldnav_formation") || p[0] < 7 * int(sizeof(cell))) return 0;
    return g_api.JoinFormation(g_api.EdictByIndex(p[1]), g_api.EdictByIndex(p[2]), p[3], p[4], amx_ctof(p[5]), amx_ctof(p[6]), p[7]);
}

cell AMX_NATIVE_CALL NativeEditor(AMX* amx, cell* p)
{
    if (!RequireApi(amx,"goldnav_editor") || p[0] < 5 * int(sizeof(cell))) return 0;
    Vector a=ReadVector(amx,p[3]), b=ReadVector(amx,p[4]);
    auto* viewer=g_api.EdictByIndex(p[1]);
    return viewer && g_api.Editor(viewer,p[2],&a,&b,amx_ctof(p[5]));
}

AMX_NATIVE_INFO g_NavmeshNatives[] = {
    {"goldnav_editor",NativeEditor},
    {"goldnav_formation", NativeJoinFormation},
    {"goldnav_seek_cover", NativeSeekCover},
    {"goldnav_retreat", NativeRetreatFrom},
    {"goldnav_smooth_crouch", NativeSmoothCrouch},
    {"goldnav_auto_animation", NativeAutoAnimation},
    {"goldnav_strafe", NativeStrafe},
    {"goldnav_vault", NativeVault},
    {"goldnav_swim_to", NativeSwimTo},
    {"goldnav_sync_gait", NativeSyncGait},
    {"goldnav_open_door", NativeOpenDoor},
    {"goldnav_press_button", NativePressButton},
    {"goldnav_break_obstacle", NativeBreakObstacle},
    {"goldnav_ride_lift", NativeRideLift},
    {"goldnav_via_teleport", NativeViaTeleport},
    {"goldnav_via_link", NativeViaLink},
    {"goldnav_auto_doors", NativeAutoDoors},
    {"goldnav_intercept", NativeIntercept},
    {"goldnav_adaptive", NativeAdaptive},
    {"goldnav_patrol", StartPatrol},
    {"goldnav_patrol_pause", PausePatrol},
    {"goldnav_set_acceleration", Acceleration},
    {"goldnav_set_auto_crouch", AutoCrouch},
    {"goldnav_set_risk", SetRisk},
    {"goldnav_remove_risk", RemoveRisk},
    { "goldnav_set_avoidance", CrowdOption<0> },
    { "goldnav_set_personal_space", CrowdOption<1> },
    { "goldnav_set_path_priority", CrowdOption<3> },
    { "goldnav_set_avoidance_priority", CrowdOption<2> },
    { "goldnav_surround_entity", Surround },
    { "goldnav_follow_entity", Follow },
    { "goldnav_set_animation", Animation<false> },
    { "goldnav_set_animation_name", Animation<true> },
    { "goldnav_get_stats", Stats },
    { "goldnav_get_velocity", Motion<0> },
    { "goldnav_get_next_point", Motion<1> },
    { "goldnav_get_speed", Motion<2> },
    { "goldnav_get_remaining_distance", Motion<3> },
    { "goldnav_is_jumping", Motion<4> },
    { "goldnav_is_climbing", Motion<5> },
    { "goldnav_is_stuck", Motion<6> },
    { "goldnav_is_moving", Motion<7> },
    { "goldnav_find_path",           native_goldnav_find_path },
    { "goldnav_find_path_to_entity", native_goldnav_find_path_to_entity },
    { "goldnav_move_to",             native_goldnav_move_to },
    { "goldnav_move_along_path",     native_goldnav_move_along_path },
    { "goldnav_stop_following",      native_goldnav_stop_following },
    { "goldnav_get_state",           native_goldnav_get_state },
    { "goldnav_set_jump_length",     native_goldnav_set_jump_length },
    { "goldnav_set_jump_height",     native_goldnav_set_jump_height },
    { "goldnav_set_max_drop",        native_goldnav_set_max_drop },
    { "goldnav_is_ready",            native_goldnav_is_ready },
    { nullptr, nullptr },
};

} // namespace

void RegisterNavmeshNatives()
{
    MF_AddNatives(g_NavmeshNatives);
}

void RegisterNavmeshForwards()
{
    for (int i = 0; i < GN_EVENT_COUNT; ++i)
        g_events[i] = (i == GN_STARTED || i == GN_JUMPED || i == GN_REPLANNED)
            ? MF_RegisterForward(g_names[i], ET_IGNORE, FP_CELL, FP_DONE)
            : MF_RegisterForward(g_names[i], ET_IGNORE, FP_CELL, FP_CELL, FP_DONE);
    g_break = MF_RegisterForward("goldnav_break_requested",ET_IGNORE,FP_CELL,FP_CELL,FP_DONE);
    g_registered = true;
    // forward goldnav_move_finished(entity, state);
    g_fwdMoveFinished = MF_RegisterForward("goldnav_move_finished", ET_IGNORE, FP_CELL, FP_CELL, FP_DONE);
}

void InvalidateNavmeshForwards()
{
    g_registered = false;
    g_fwdMoveFinished = -1;
}

void ShutdownNavmeshNatives()
{
    g_registered = false;
    g_fwdMoveFinished = -1;
    if (g_apiBound && g_api.SetMoveCallback)
    {
        // goldnav_mm переживает этот модуль — не оставляем ему указатель в выгруженный код.
        g_api.SetEventCallback(nullptr);
        g_api.SetMoveCallback(nullptr);
    }
    g_apiBound = false;
}

} // namespace goldnav
