// GoldNav example for models/hostage.mdl. Its origin is at the feet.
// Aim at the floor and use gn_spawn, then aim at the goal and use gn_go.
#include <amxmodx>
#include <amxmisc>
#include <fakemeta>
#include <goldnav>

new const MODEL[] = "models/hostage.mdl"
new const CLASS[] = "gn_test_hostage"
new actor

public plugin_precache()
{
    precache_model(MODEL)
}

public plugin_init()
{
    register_plugin("GoldNav hostage example", "1.2.0-beta", "GoldNav")
    register_clcmd("gn_spawn", "spawn_actor", ADMIN_RCON)
    register_clcmd("gn_go", "send_actor", ADMIN_RCON)
    register_clcmd("gn_remove", "remove_actor", ADMIN_RCON)
    register_cvar("gn_jump_length", "128")
}

stock bool:exists()
{
    if (!actor || !pev_valid(actor)) return false
    new classname[32]
    pev(actor, pev_classname, classname, charsmax(classname))
    return equal(classname, CLASS) != 0
}

stock aim_point(id, Float:p[3])
{
    new point[3]
    get_user_origin(id, point, 3)
    IVecFVec(point, p)
}

stock clear_actor()
{
    if (exists())
    {
        goldnav_stop_following(actor)
        engfunc(EngFunc_RemoveEntity, actor)
    }
    actor = 0
}

public spawn_actor(id, level, cid)
{
    if (!cmd_access(id, level, cid, 1)) return PLUGIN_HANDLED
    new Float:p[3]
    aim_point(id, p)
    p[2] += 1.0
    clear_actor()
    actor = engfunc(EngFunc_CreateNamedEntity, engfunc(EngFunc_AllocString, "info_target"))
    if (actor <= 0) return PLUGIN_HANDLED

    set_pev(actor, pev_classname, CLASS)
    engfunc(EngFunc_SetModel, actor, MODEL)
    engfunc(EngFunc_SetSize, actor, Float:{-16.0,-16.0,0.0}, Float:{16.0,16.0,72.0})
    set_pev(actor, pev_movetype, MOVETYPE_PUSHSTEP)
    set_pev(actor, pev_solid, SOLID_BBOX)
    engfunc(EngFunc_SetOrigin, actor, p)
    set_pev(actor, pev_sequence, 13)
    set_pev(actor, pev_framerate, 1.0)
    set_pev(actor, pev_animtime, get_gametime())
    return PLUGIN_HANDLED
}

public send_actor(id, level, cid)
{
    if (!cmd_access(id, level, cid, 1) || !exists()) return PLUGIN_HANDLED
    new Float:goal[3]
    aim_point(id, goal)
    goldnav_set_jump_height(actor, 45.0)
    goldnav_set_jump_length(actor, get_cvar_float("gn_jump_length"))
    goldnav_move_to(actor, goal, 200.0, GOLDNAV_HULL_AUTO, GOLDNAV_MOVE_NO_DROP, 2)
    return PLUGIN_HANDLED
}

public remove_actor(id, level, cid)
{
    if (cmd_access(id, level, cid, 1)) clear_actor()
    return PLUGIN_HANDLED
}
