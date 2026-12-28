#include <amxmodx>
#include <fakemeta>
#include <goldnav>

new actor, target, stage
new Float:home[3], Float:other[3]
new const model[] = "models/player/gign/gign.mdl"

public plugin_precache() { precache_model(model); }

public plugin_init()
{
    register_plugin("GoldNav behavior lab", "1.5.0-dev", "GoldNav")
    register_srvcmd("gn_behavior", "run_lab")
}

spawn_actor(const Float:origin[3], solid)
{
    new ent = engfunc(EngFunc_CreateNamedEntity, engfunc(EngFunc_AllocString, "info_target"))
    if (!pev_valid(ent)) return 0
    engfunc(EngFunc_SetModel, ent, model)
    engfunc(EngFunc_SetSize, ent, Float:{-16.0,-16.0,-36.0}, Float:{16.0,16.0,36.0})
    set_pev(ent, pev_solid, solid)
    set_pev(ent, pev_movetype, MOVETYPE_PUSHSTEP)
    engfunc(EngFunc_SetOrigin, ent, origin)
    engfunc(EngFunc_DropToFloor, ent)
    return ent
}

public run_lab()
{
    if (!goldnav_is_ready()) {
        if (!task_exists(151)) set_task(1.0,"run_lab",151)
        return
    }
    for (new i=151;i<=156;i++) remove_task(i)
    if (actor && pev_valid(actor)) {
        goldnav_stop_following(actor)
        engfunc(EngFunc_RemoveEntity,actor)
    }
    if (target && pev_valid(target)) engfunc(EngFunc_RemoveEntity,target)
    new first=engfunc(EngFunc_FindEntityByString,-1,"classname","info_player_start")
    new second=engfunc(EngFunc_FindEntityByString,first,"classname","info_player_start")
    if (!first || !second) return
    pev(first,pev_origin,home)
    pev(second,pev_origin,other)
    actor=spawn_actor(home,SOLID_BBOX)
    target=spawn_actor(home,SOLID_NOT)
    if (!actor || !target) return
    new Float:points[6]
    for (new i; i<3; i++) {
        points[i]=home[i]
        points[i+3]=other[i]
    }
    points[2]-=36.0
    points[5]-=36.0
    stage=1
    server_print("[Behavior] patrol=%d",goldnav_patrol(actor,points,Float:{0.3,0.2},2,140.0))
}

public goldnav_patrol_point(ent,point)
{
    if (ent!=actor) return
    server_print("[Behavior] point=%d",point)
    if (point==0) {
        server_print("[Behavior] paused=%d",goldnav_patrol_pause(actor,true))
        set_task(0.5,"resume_lab",152)
    }
}

public resume_lab()
{
    server_print("[Behavior] resumed=%d",goldnav_patrol_pause(actor,false))
}

public goldnav_move_finished(ent,result)
{
    if (ent!=actor) return
    server_print("[Behavior] finished stage=%d result=%d",stage,result)
    if (stage!=1 || result!=GOLDNAV_STATE_ARRIVED) return
    stage=2
    server_print("[Behavior] retreat=%d",goldnav_retreat(actor,target,192.0,180.0,true))
}

public goldnav_retreat_result(ent,bool:success)
{
    if (ent!=actor || !pev_valid(target)) return
    new Float:pos[3]
    pev(actor,pev_origin,pos)
    new Float:x=pos[0]-home[0], Float:y=pos[1]-home[1]
    server_print("[Behavior] escaped=%d separation=%.1f",success,floatsqroot(x*x+y*y))
}
