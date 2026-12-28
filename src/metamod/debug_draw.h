// Отладочная визуализация навигационной сетки через tempentity-лучи (TE_BEAMPOINTS),
// включается cvar-ом goldnav_debug (см. core/config.h). Троттлится, чтобы не
// заспамить сеть на больших сетках — рисует только рёбра рядом с игроком(ами).
#pragma once
#include <extdll.h>

namespace goldnav {

// Однократная подготовка (precache спрайта луча) — вызывается из
// Hook_ServerActivate_Post до первого возможного DebugDraw_Tick.
void DebugDraw_Precache();

// Вызывается из Hook_StartFrame_Post, когда goldnav_debug включён. Сам решает,
// нужно ли в этом кадре реально рисовать (троттлинг по частоте).
void DebugDraw_Tick();
struct Vec3;
void DrawEditor(edict_t* viewer,const Vec3& aim,const Vec3& selected);

} // namespace goldnav
