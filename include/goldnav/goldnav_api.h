// Публичный C API GoldNav — каноническая версия. То, что подключают ДРУГИЕ
// Metamod-плагины/DLL (либо копируют этот файл, либо ссылаются на него из дерева
// репозитория — src/core/goldnav_api.h делает именно это, чтобы не дублировать
// содержимое; при релизе синхронизировать с docs/public_api.md).
//
// ABI-контракт: только extern "C" функции с сырыми указателями/массивами и явной
// длиной. Это НАМЕРЕННО не std::vector<Vector>& — STL-типы не переносимы через
// границу DLL между разными компиляторами/версиями STL (MSVC/MinGW/разные gcc).
//
// Самодостаточен относительно ДЕРЕВА GOLDNAV: не подключает внутренние заголовки
// GoldNav, чтобы его можно было скопировать в другой проект без остального src/.
// Требует HLSDK на include-path вызывающего (Vector/edict_t).
#pragma once

#include <extdll.h>

// GOLDNAV_BUILDING_SHARED определяется только при сборке самого goldnav_mm
// (см. CMakeLists.txt) — тогда это export, иначе (у потребителей API) import.
#if defined(_WIN32)
    #if defined(GOLDNAV_BUILDING_SHARED)
        #define GOLDNAV_API extern "C" __declspec(dllexport)
    #else
        #define GOLDNAV_API extern "C" __declspec(dllimport)
    #endif
#else
    #if defined(GOLDNAV_BUILDING_SHARED)
        #define GOLDNAV_API extern "C" __attribute__((visibility("default")))
    #else
        #define GOLDNAV_API extern "C"
    #endif
#endif

// --- Хуллы ---
// Движок GoldSource сталкивает entity с картой только четырьмя размерами; навмеш
// строится под них. AUTO — взять тот, которым движок реально сталкивает эту entity.
#define GOLDNAV_HULL_AUTO     (-1)
#define GOLDNAV_HULL_POINT    0   // entity шириной до 8 юнитов (точка в origin)
#define GOLDNAV_HULL_DUCKING  1   // 32x32x36
#define GOLDNAV_HULL_STANDING 2   // 32x32x72
#define GOLDNAV_HULL_LARGE    3   // 64x64x64

// --- Состояние entity, которую ведёт GoldNav (GoldNav_GetEntityState) ---
#define GOLDNAV_STATE_IDLE    0   // GoldNav эту entity не ведёт
#define GOLDNAV_STATE_PENDING 1   // ждёт навмеш/путь (генерация ещё идёт)
#define GOLDNAV_STATE_MOVING  2   // идёт
#define GOLDNAV_STATE_ARRIVED 3   // дошла (или подошла так близко, как возможно)
#define GOLDNAV_STATE_FAILED  4   // пути нет / застряла окончательно

// --- Флаги GoldNav_MoveEntityTo ---
#define GOLDNAV_MOVE_NO_TURN  (1 << 0) // не поворачивать entity (angles.y) по ходу движения
#define GOLDNAV_MOVE_NO_DROP  (1 << 1) // не спрыгивать с уступов выше ступеньки
#define GOLDNAV_MOVE_NO_TOUCH (1 << 2) // не вызывать Touch у entity, в которые упёрлись
#define GOLDNAV_MOVE_EXACT    (1 << 3) // цель недостижима -> FAILED, а не "подойти поближе"

extern "C" {

// Ищет путь между двумя точками. outPath — буфер вызывающего на outPathMaxLen точек;
// в него пишутся точки, по которым идти (положение "ног": XY — центр хулла, Z — пол),
// без стартовой. from/to — произвольные точки: старт привязывается к полу под from,
// цель — к ближайшему проходимому месту.
// false — пути нет, либо навмеш этого хулла ещё не сгенерирован.
GOLDNAV_API bool GoldNav_FindPath(const Vector* from, const Vector* to,
                                   Vector* outPath, int outPathMaxLen, int* outPathLen,
                                   int hullType);

// Путь до текущей позиции произвольного entity.
GOLDNAV_API bool GoldNav_FindPathToEntity(edict_t* entity, const Vector* from,
                                           Vector* outPath, int outPathMaxLen, int* outPathLen,
                                           int hullType);

// Главная функция: отправить entity в точку. GoldNav сам находит путь, ведёт entity
// по нему каждый кадр (ступеньки, обход стен и других entity), перестраивает путь,
// если entity столкнули или она застряла, и останавливает её в цели.
// Если навмеш ещё генерируется, запрос ждёт (состояние PENDING) и стартует сам.
// hullType — GOLDNAV_HULL_*; flags — GOLDNAV_MOVE_*.
// false — entity невалидна или это игрок (игроков GoldNav не двигает).
GOLDNAV_API bool GoldNav_MoveEntityTo(edict_t* entity, const Vector* goal, float speed,
                                       int hullType, int flags);

// Вести entity по готовому списку точек (обычно — из GoldNav_FindPath). Последняя
// точка считается целью: если entity собьётся с пути, GoldNav перестроит его к ней.
GOLDNAV_API void GoldNav_MoveEntityAlongPath(edict_t* entity, const Vector* path, int pathLen, float speed);

// Останавливает ведение entity (без побочных эффектов, если её никто не ведёт).
GOLDNAV_API void GoldNav_StopFollowing(edict_t* entity);

// Как высоко entity умеет запрыгивать (юнитов). По умолчанию 0 — не прыгает, берёт
// только ступеньки (sv_stepsize). Для сравнения: прыжок игрока CS — 45, с приседом — 63.
// Рёбра-прыжки в навмеше строятся до высоты cvar goldnav_max_jump. Запоминается за
// entity до её удаления; действует со следующего запроса пути.
GOLDNAV_API void GoldNav_SetEntityJumpHeight(edict_t* entity, float height);

// Горизонтальная дальность прыжка через провал (0..512, по умолчанию 0).
// id 0 creates, null center removes. Returns positive handle or zero on failure.
GOLDNAV_API int GoldNav_SetRisk(int id, const Vector* center, float radius, float penalty, bool blocked, float ttl);

GOLDNAV_API void GoldNav_SetEntityJumpLength(edict_t* entity, float length);

// Для текущего запроса движения. Вызывать после успешного MoveEntityTo.
GOLDNAV_API void GoldNav_SetRunSequence(edict_t* entity, int sequence);

// С какой высоты entity готова спрыгивать (юнитов). Отрицательное значение — вернуть
// общий предел (cvar goldnav_max_drop).
GOLDNAV_API void GoldNav_SetEntityMaxDrop(edict_t* entity, float height);

// GOLDNAV_STATE_* для entity.
GOLDNAV_API int GoldNav_GetEntityState(edict_t* entity);

// Готов ли навмеш основного слоя (хуллы 32x32: ducking/standing).
GOLDNAV_API bool GoldNav_IsNavMeshReady(void);

// Готов ли навмеш под конкретный хулл. Слои point и large строятся по первому
// требованию — этот вызов заодно запускает их генерацию.
GOLDNAV_API bool GoldNav_IsHullReady(int hullType);

GOLDNAV_API int GoldNav_GetVersion(void); // major*10000 + minor*100 + patch

enum GoldNavEvent {
    GN_STARTED, GN_JUMPED, GN_LANDED, GN_LADDER_ON, GN_LADDER_OFF,
    GN_STUCK, GN_REPLANNED, GN_LOST, GN_OBSTACLE, GN_CROUCH_CHANGED, GN_PATROL_POINT, GN_RETREAT_RESULT, GN_COVER_RESULT, GN_FORMATION_COMPACT, GN_LINK_STARTED, GN_EVENT_COUNT
};
enum GoldNavAnimation {
    GN_ANIM_IDLE, GN_ANIM_WALK, GN_ANIM_RUN, GN_ANIM_JUMP, GN_ANIM_FALL,
    GN_ANIM_LAND, GN_ANIM_CLIMB, GN_ANIM_CROUCH, GN_ANIM_LEFT, GN_ANIM_RIGHT, GN_ANIM_BACK, GN_ANIM_VAULT, GN_ANIM_SWIM, GN_ANIM_COUNT
};
typedef void (*GoldNavEventCallback)(int entity, int event, int other, float value);
GOLDNAV_API void GoldNav_SetEventCallback(GoldNavEventCallback callback);
GOLDNAV_API bool GoldNav_SmoothCrouch(edict_t* entity, float seconds);
GOLDNAV_API bool GoldNav_AutoAnimation(edict_t* entity, bool enabled);
GOLDNAV_API bool GoldNav_Strafe(edict_t* entity, edict_t* target);
GOLDNAV_API bool GoldNav_Vault(edict_t* entity, const Vector* landing, float height, float speed);
GOLDNAV_API bool GoldNav_SwimTo(edict_t* entity, const Vector* goal, float speed);
GOLDNAV_API bool GoldNav_SyncGait(edict_t* entity, bool enabled);
GOLDNAV_API bool GoldNav_OpenDoor(edict_t* entity, edict_t* door, float reach);
GOLDNAV_API bool GoldNav_PressButton(edict_t* entity, edict_t* button, float reach);
GOLDNAV_API bool GoldNav_BreakObstacle(edict_t* entity, edict_t* obstacle, float reach);
GOLDNAV_API bool GoldNav_RideLift(edict_t* entity, edict_t* lift, const Vector* exitPoint, float timeout, float speed);
GOLDNAV_API bool GoldNav_ViaTeleport(edict_t* entity, edict_t* trigger, const Vector* goal, float speed, float timeout);
GOLDNAV_API bool GoldNav_ViaLink(edict_t* entity, const Vector* entry, const Vector* destination, const Vector* goal, int action, float speed, float timeout);
GOLDNAV_API bool GoldNav_AutoDoors(edict_t* entity, bool enabled);
GOLDNAV_API bool GoldNav_Intercept(edict_t* entity, edict_t* target, float speed, float horizon, float stop);
GOLDNAV_API bool GoldNav_Adaptive(edict_t* entity, bool enabled, int threshold, float ttl, float penalty);
GOLDNAV_API bool GoldNav_RetreatFrom(edict_t* ent, edict_t* threat, float distance, float speed, bool strict, int flags);
GOLDNAV_API bool GoldNav_SeekCover(edict_t* ent, edict_t* target, float radius, float timeout, float speed, int flags);
// Trusted server plugins only. Check admin rights before accepting client input.
GOLDNAV_API bool GoldNav_Editor(edict_t* viewer, int operation, const Vector* a, const Vector* b, float radius);
GOLDNAV_API bool GoldNav_JoinFormation(edict_t* ent, edict_t* leader, int shape, int role, float spacing, float speed, int flags);
GOLDNAV_API bool GoldNav_PatrolStart(edict_t*, const Vector* points, const float* waits, int count, float speed, int mode, int flags);
GOLDNAV_API bool GoldNav_PatrolPause(edict_t*, bool paused);
GOLDNAV_API bool GoldNav_SetAcceleration(edict_t*, float acceleration, float braking);
GOLDNAV_API bool GoldNav_SetAutoCrouch(edict_t*, bool enabled);
// Option 3 sets path request priority (0..100, default 50).
GOLDNAV_API bool GoldNav_SetCrowdOption(edict_t*, int option, float value);
GOLDNAV_API bool GoldNav_SurroundEntity(edict_t*, edict_t*, float radius, float speed, int flags);
GOLDNAV_API bool GoldNav_FollowEntity(edict_t* entity, edict_t* target, float speed, float distance, int flags);
GOLDNAV_API bool GoldNav_SetAnimation(edict_t*, int slot, int sequence, const char* name, float rate);
GOLDNAV_API bool GoldNav_GetMotion(edict_t*, Vector* velocity, Vector* next, float* remaining, int* bits);
// Five counters: moving, pending, following, nodes, paths.
GOLDNAV_API void GoldNav_GetStats(int* counters, float* avgMs);

// Вызывается, когда ведение entity закончилось: state — GOLDNAV_STATE_ARRIVED или
// GOLDNAV_STATE_FAILED. Один обработчик на весь модуль; nullptr — снять.
typedef void (*GoldNavMoveCallback)(int entityIndex, int state);
GOLDNAV_API void GoldNav_SetMoveCallback(GoldNavMoveCallback callback);

// Конвертирует индекс entity (как его видит Pawn/AMXX-скрипт — ENTINDEX) в edict_t*.
// nullptr для невалидного индекса/свободного слота.
GOLDNAV_API edict_t* GoldNav_EdictByIndex(int index);

} // extern "C"

#if defined(__cplusplus)

#include <vector>

// Инлайн-обёртки с std::vector. БЕЗОПАСНЫ ТОЛЬКО при статической линковке в том же
// тулчейне (см. предупреждение выше про STL через границу DLL).
namespace NavMesh {

constexpr int kMaxPathLength = 256;

inline bool FindPath(const Vector& from, const Vector& to, std::vector<Vector>& outPath, int hullType = GOLDNAV_HULL_STANDING)
{
    outPath.resize(kMaxPathLength);
    int actualLen = 0;
    const bool found = GoldNav_FindPath(&from, &to, outPath.data(), kMaxPathLength, &actualLen, hullType);
    outPath.resize(found ? actualLen : 0);
    return found;
}

inline bool FindPathToEntity(edict_t* entity, const Vector& from, std::vector<Vector>& outPath, int hullType = GOLDNAV_HULL_STANDING)
{
    outPath.resize(kMaxPathLength);
    int actualLen = 0;
    const bool found = GoldNav_FindPathToEntity(entity, &from, outPath.data(), kMaxPathLength, &actualLen, hullType);
    outPath.resize(found ? actualLen : 0);
    return found;
}

inline bool MoveEntityTo(edict_t* entity, const Vector& goal, float speed, int hullType = GOLDNAV_HULL_AUTO, int flags = 0)
{
    return GoldNav_MoveEntityTo(entity, &goal, speed, hullType, flags);
}

inline void MoveEntityAlongPath(edict_t* entity, const std::vector<Vector>& path, float speed)
{
    GoldNav_MoveEntityAlongPath(entity, path.data(), static_cast<int>(path.size()), speed);
}

} // namespace NavMesh

#endif // __cplusplus
