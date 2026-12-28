#include <amxmodx>
#include <fakemeta>
#include <goldnav>

new npc, risk, roof
new Float:goal[3], Float:zone[3]
new const model[] = "models/player/gign/gign.mdl"

public plugin_precache() { precache_model(model); }

public plugin_init()
{
    register_plugin("GoldNav navigation lab", "1.4.0-dev", "GoldNav")
    register_srvcmd("gn_lab", "start_lab")
}

public start_lab()
{
    if (!goldnav_is_ready()) {
        server_print("[GNLab] waiting for mesh")
        if (!task_exists(141)) set_task(1.0, "start_lab", 141)
        return
    }
    remove_task(144)
    remove_task(145)
    remove_roof()
    remove_task(142)
    remove_task(143)
    if (risk) goldnav_remove_risk(risk)
    if (pev_valid(npc)) {
        goldnav_stop_following(npc)
        engfunc(EngFunc_RemoveEntity, npc)
    }
    new spawn = engfunc(EngFunc_FindEntityByString, -1, "classname", "info_player_start")
    new dest = engfunc(EngFunc_FindEntityByString, -1, "classname", "info_player_deathmatch")
    if (!spawn || !dest) return
    new Float:start[3]
    pev(spawn, pev_origin, start)
    pev(dest, pev_origin, goal)
    goal[2] -= 36.0
    npc = engfunc(EngFunc_CreateNamedEntity, engfunc(EngFunc_AllocString, "info_target"))
    if (!pev_valid(npc)) return
    engfunc(EngFunc_SetModel, npc, model)
    engfunc(EngFunc_SetSize, npc, Float:{-16.0,-16.0,-36.0}, Float:{16.0,16.0,36.0})
    set_pev(npc, pev_solid, SOLID_BBOX)
    set_pev(npc, pev_movetype, MOVETYPE_PUSHSTEP)
    engfunc(EngFunc_SetOrigin, npc, start)
    engfunc(EngFunc_DropToFloor, npc)
    for (new i; i < 3; i++) zone[i] = (start[i] + goal[i]) * 0.5
    risk = goldnav_set_risk(0, zone, 64.0, 500.0)
    goldnav_set_animation_name(npc, GN_ANIM_IDLE, "idle1")
    goldnav_set_animation_name(npc, GN_ANIM_WALK, "walk")
    goldnav_set_animation_name(npc, GN_ANIM_RUN, "run")
    goldnav_set_animation_name(npc, GN_ANIM_CROUCH, "crouchrun")
    new duck = goldnav_set_auto_crouch(npc, true)
    new accel = goldnav_set_acceleration(npc, 300.0, 500.0)
    new move = goldnav_move_to(npc, goal, 200.0, GOLDNAV_HULL_AUTO, GOLDNAV_MOVE_EXACT)
    server_print("[GNLab] npc=%d risk=%d duck=%d accel=%d move=%d", npc, risk, duck, accel, move)
    set_task(0.35, "low_passage", 144)
    set_task(1.5, "block_route", 142)
    set_task(3.0, "clear_route", 143)
}

public low_passage()
{
    if (!pev_valid(npc)) return
    new Float:at[3], Float:velocity[3]
    pev(npc, pev_origin, at)
    goldnav_get_velocity(npc, velocity)
    new Float:speed = floatsqroot(velocity[0]*velocity[0] + velocity[1]*velocity[1])
    if (speed < 1.0) return
    for (new i; i < 2; ++i) at[i] += 68.0 * velocity[i] / speed
    new Float:mins[3]
    pev(npc, pev_mins, mins)
    at[2] += mins[2] + 54.0
    roof = engfunc(EngFunc_CreateNamedEntity, engfunc(EngFunc_AllocString, "info_target"))
    if (!pev_valid(roof)) return
    engfunc(EngFunc_SetModel, roof, model)
    set_pev(roof, pev_effects, EF_NODRAW)
    set_pev(roof, pev_solid, SOLID_BBOX)
    set_pev(roof, pev_movetype, MOVETYPE_NONE)
    engfunc(EngFunc_SetSize, roof, Float:{-20.0,-20.0,0.0}, Float:{20.0,20.0,16.0})
    engfunc(EngFunc_SetOrigin, roof, at)
    server_print("[GNLab] roof created")
    set_task(0.95, "remove_roof", 145)
}

public remove_roof()
{
    if (pev_valid(roof)) engfunc(EngFunc_RemoveEntity, roof)
    roof = 0
}

public block_route()
{
    if (!pev_valid(npc)) return
    goldnav_get_next_point(npc, zone)
    new updated = goldnav_set_risk(risk, zone, 24.0, 0.0, true, 5.0)
    server_print("[GNLab] blocked=%d speed=%.1f", updated, goldnav_get_speed(npc))
}

public clear_route()
{
    server_print("[GNLab] removed=%d", goldnav_remove_risk(risk))
    risk = 0
}

public goldnav_crouch_changed(ent, bool:duck)
{
    if (ent == npc) server_print("[GNLab] crouch=%d", duck)
}

public goldnav_path_recalculated(ent)
{
    if (ent == npc) server_print("[GNLab] replanned")
}

public goldnav_move_finished(ent, result)
{
    if (ent == npc) server_print("[GNLab] result=%d", result)
}
