#include <amxmodx>
#include <fakemeta>
#include <goldnav>

new leader, agents[3], block
new const model[] = "models/player/gign/gign.mdl"

public plugin_precache() { precache_model(model); }

public plugin_init()
{
    register_plugin("GoldNav tactics", "1.6.0-dev", "GoldNav")
    register_srvcmd("gn_tactics","run_lab")
}

spawn_actor(spawn, solid)
{
    new ent=engfunc(EngFunc_CreateNamedEntity,engfunc(EngFunc_AllocString,"info_target"))
    if (!pev_valid(ent)) return 0
    new Float:origin[3]
    pev(spawn,pev_origin,origin)
    engfunc(EngFunc_SetModel,ent,model)
    engfunc(EngFunc_SetSize,ent,Float:{-16.0,-16.0,-36.0},Float:{16.0,16.0,36.0})
    set_pev(ent,pev_solid,solid)
    set_pev(ent,pev_movetype,MOVETYPE_PUSHSTEP)
    engfunc(EngFunc_SetOrigin,ent,origin)
    engfunc(EngFunc_DropToFloor,ent)
    return ent
}

public run_lab()
{
    if (!goldnav_is_ready()) {
        if (!task_exists(161)) set_task(1.0,"run_lab",161)
        return
    }
    for (new i=161; i<=166; i++) remove_task(i)
    open_line()
    remove_leader()
    for (new i; i<3; i++) {
        if (agents[i] && pev_valid(agents[i])) {
            goldnav_stop_following(agents[i])
            engfunc(EngFunc_RemoveEntity,agents[i])
        }
    }
    new spawn=engfunc(EngFunc_FindEntityByString,-1,"classname","info_player_start")
    if (!spawn) return
    leader=spawn_actor(spawn,SOLID_NOT)
    for (new i; i<3; i++) {
        spawn=engfunc(EngFunc_FindEntityByString,spawn,"classname","info_player_start")
        if (!spawn) return
        agents[i]=spawn_actor(spawn,SOLID_BBOX)
    }
    server_print("[Tactics] cover=%d",goldnav_seek_cover(agents[0],leader,640.0,10.0))
    set_task(6.0,"line",162)
    set_task(8.0,"close_line",163)
    set_task(10.0,"open_line",164)
    set_task(14.0,"remove_leader",165)
}

public line()
{
    // Pick an open staging area at CT spawn on de_dust2.
    new map[32]
    get_mapname(map, charsmax(map))
    if (equal(map,"de_dust2")) {
        engfunc(EngFunc_SetOrigin,leader,Float:{256.0,2240.0,-88.0})
        engfunc(EngFunc_DropToFloor,leader)
    }
    for (new i; i<3; i++)
        server_print("[Tactics] line=%d",goldnav_formation(agents[i],leader,GOLDNAV_LINE,i,48.0))
}

public close_line()
{
    new Float:pos[3]
    pev(leader,pev_origin,pos)
    pos[1]+=48.0
    pos[2]-=36.0
    block=goldnav_set_risk(0,pos,14.0,0.0,true)
}

public open_line()
{
    if (block) goldnav_remove_risk(block)
    block=0
}

public remove_leader()
{
    if (leader && pev_valid(leader)) engfunc(EngFunc_RemoveEntity,leader)
    leader=0
}

public goldnav_cover_result(ent,bool:ok)
{
    if (ent==agents[0]) server_print("[Tactics] covered=%d",ok)
}

public goldnav_formation_compact(ent,bool:compact)
{
    if (ent==agents[0]) server_print("[Tactics] compact=%d",compact)
}

public goldnav_target_lost(ent,who)
{
    for (new i; i<3; i++) if (ent==agents[i]) server_print("[Tactics] lost=%d member=%d",who,ent)
}
