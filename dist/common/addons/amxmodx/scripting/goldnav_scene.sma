// GoldNav demo for cs_assault. Run on a dedicated test server with one viewer.
#include <amxmodx>
#include <amxmisc>
#include <fakemeta>
#include <goldnav>

new const GUARD[] = "models/player/gign/gign.mdl"
new const GUIDE[] = "models/hostage.mdl"
new const WOOD[] = "models/pallet.mdl"
new actor, leader, camera, viewer, phase, props[32], count
new team[6]
new lastEvent[64]
const TASK = 19800

public plugin_precache()
{
    precache_model(GUARD)
    precache_model(GUIDE)
    precache_model(WOOD)
}

public plugin_init()
{
    register_plugin("GoldNav scene", "1.3", "GoldNav")
    register_concmd("gn_scene", "play", ADMIN_RCON)
    register_concmd("gn_scene_stop", "cancel", ADMIN_RCON)
}

stock make(const model[], const Float:p[3])
{
    new e = engfunc(EngFunc_CreateNamedEntity, engfunc(EngFunc_AllocString,"info_target"))
    if (e <= 0) set_fail_state("No free edicts for GoldNav scene")
    set_pev(e, pev_classname, "gn_scene_prop")
    engfunc(EngFunc_SetModel,e,model)
    engfunc(EngFunc_SetOrigin,e,p)
    return e
}

stock dispose(&e)
{
    if (e > 0 && pev_valid(e))
    {
        new cls[32]
        pev(e,pev_classname,cls,charsmax(cls))
        if (equal(cls,"gn_scene_prop"))
        {
            goldnav_stop_following(e)
            engfunc(EngFunc_RemoveEntity,e)
        }
    }
    e = 0
}

stock cleanup()
{
    for (new i=0;i<10;i++) remove_task(TASK+i)
    if (viewer && is_user_connected(viewer)) engfunc(EngFunc_SetView,viewer,viewer)
    viewer = 0
    dispose(actor)
    dispose(leader)
    for(new i=0;i<6;i++) dispose(team[i])
    dispose(camera)
    while (count) dispose(props[--count])
    phase = 0
}

public plugin_end() { cleanup(); }
public client_disconnected(id) { if(id==viewer) cleanup(); }

public cancel(id,level,cid)
{
    if (cmd_access(id,level,cid,1)) cleanup()
    return PLUGIN_HANDLED
}

stock box(const Float:p[3],const Float:size[3])
{
    new e=make(WOOD,p), Float:mins[3]
    for(new i=0;i<3;i++) mins[i]=-size[i]
    engfunc(EngFunc_SetSize,e,mins,size)
    set_pev(e,pev_effects,EF_NODRAW)
    set_pev(e,pev_solid,SOLID_BBOX)
    engfunc(EngFunc_SetOrigin,e,p)
    props[count++]=e
}

stock pallet(Float:x,Float:y)
{
    new Float:p[3]
    p[0]=x
    p[1]=y
    p[2]=255.2
    props[count++]=make(WOOD,p)
}

stock view(const Float:p[3],const Float:angles[3])
{
    engfunc(EngFunc_SetOrigin,camera,p)
    set_pev(camera,pev_angles,angles)
    set_pev(camera,pev_v_angle,angles)
    engfunc(EngFunc_SetView,viewer,camera)
}

public play(id,level,cid)
{
    if (!cmd_access(id,level,cid,1)) return PLUGIN_HANDLED
    new map[32],players[32],n
    get_mapname(map,31)
    get_players(players,n,"ch")
    if (!equal(map,"cs_assault") || !n || !goldnav_is_ready())
    {
        console_print(id,"Requires cs_assault, ready navmesh and a connected viewer")
        return PLUGIN_HANDLED
    }
    cleanup()
    viewer=id ? id : players[0]
    camera=make(WOOD,Float:{-360.0,1536.0,143.0})
    set_pev(camera,pev_rendermode,kRenderTransTexture)
    set_pev(camera,pev_renderamt,0.0)
    set_pev(camera,pev_movetype,MOVETYPE_NOCLIP)
    view(Float:{-360.0,1536.0,143.0},Float:{23.0,180.0,0.0})
    box(Float:{864.0,1568.0,224.0},Float:{144.0,80.0,16.0})
    box(Float:{864.0,1856.0,224.0},Float:{144.0,80.0,16.0})
    box(Float:{760.0,1712.0,224.0},Float:{32.0,64.0,16.0})
    for(new i=0;i<3;i++)
    {
        for(new j=0;j<4;j++)
        {
            pallet(744.0+48*j,1515.0+53*i)
            pallet(744.0+48*j,1803.0+53*i)
        }
        pallet(760.0,1670.0+42*i)
    }
    phase=1
    copy(lastEvent,63,"Ready")
    set_task(0.15,"hud",TASK,_,_,"b")
    set_task(1.5,"pursuit",TASK+1)
    set_task(3.8,"move_leader",TASK+2)
    set_task(7.1,"lose",TASK+3)
    set_task(8.3,"ladder",TASK+4)
    set_task(13.8,"gap",TASK+5)
    set_task(17.1,"crossing",TASK+6)
    set_task(22.5,"surround",TASK+7)
    set_task(25.6,"shift",TASK+8)
    set_task(30.0,"finish",TASK+9)
    return PLUGIN_HANDLED
}

stock guard(const Float:p[3],Float:yaw)
{
    dispose(actor)
    actor=createGuard(p,yaw)
}

stock createGuard(const Float:p[3],Float:yaw)
{
    new     bot=make(GUARD,p)
    engfunc(EngFunc_SetSize,bot,Float:{-16.0,-16.0,-36.0},Float:{16.0,16.0,36.0})
    set_pev(bot,pev_solid,SOLID_BBOX)
    set_pev(bot,pev_movetype,MOVETYPE_PUSHSTEP)
    engfunc(EngFunc_SetOrigin,bot,p)
    new Float:angles[3]
    angles[1]=yaw
    set_pev(bot,pev_angles,angles)
    set_pev(bot,pev_sequence,1)
    goldnav_set_animation_name(bot,GN_ANIM_IDLE,"idle1")
    goldnav_set_animation_name(bot,GN_ANIM_WALK,"walk")
    goldnav_set_animation_name(bot,GN_ANIM_RUN,"run")
    goldnav_set_animation(bot,GN_ANIM_JUMP,6)
    goldnav_set_animation(bot,GN_ANIM_FALL,6)
    goldnav_set_animation(bot,GN_ANIM_LAND,2,1.2)
    goldnav_set_animation(bot,GN_ANIM_CLIMB,3,0.8)
    goldnav_set_animation_name(bot,GN_ANIM_CROUCH,"crouchrun")
    goldnav_set_max_drop(bot,0.0)
    return bot
}

public crossing()
{
    dispose(actor)
    phase=4
    view(Float:{-320.0,1230.0,435.0},Float:{83.0,90.0,0.0})
    for(new i=0;i<6;i++)
    {
        new Float:p[3]
        p[0]=i<3 ? -504.0 : -136.0
        p[1]=1188.0+92*(i%3)
        p[2]=36.1
        team[i]=createGuard(p,i<3 ? 0.0 : 180.0)
        goldnav_set_avoidance(team[i],true)
        goldnav_set_personal_space(team[i],44.0)
        goldnav_set_avoidance_priority(team[i],i<3 ? 2 : 1)
        p[0]=-640.0-p[0]
        goldnav_move_to(team[i],p,104.0)
    }
    server_cmd("goldnav_stats")
}

public surround()
{
    phase=5
    leader=make(GUIDE,Float:{-360.0,1280.0,0.1})
    engfunc(EngFunc_SetSize,leader,Float:{-16.0,-16.0,0.0},Float:{16.0,16.0,72.0})
    set_pev(leader,pev_movetype,MOVETYPE_PUSHSTEP)
    set_pev(leader,pev_sequence,13)
    goldnav_set_animation(leader,GN_ANIM_IDLE,13)
    goldnav_set_animation(leader,GN_ANIM_WALK,0)
    for(new i=0;i<6;i++)
        goldnav_surround_entity(team[i],leader,96.0,100.0)
    server_cmd("goldnav_stats")
}

public shift()
{
    goldnav_move_to(leader,Float:{-272.0,1280.0,0.1},55.0)
}
public pursuit()
{
    guard(Float:{-600.0,1352.0,36.1},90.0)
    leader=make(GUIDE,Float:{-600.0,1520.0,0.1})
    engfunc(EngFunc_SetSize,leader,Float:{-16.0,-16.0,0.0},Float:{16.0,16.0,72.0})
    set_pev(leader,pev_movetype,MOVETYPE_PUSHSTEP)
    set_pev(leader,pev_angles,Float:{0.0,90.0,0.0})
    set_pev(leader,pev_sequence,13)
    goldnav_set_animation(leader,GN_ANIM_IDLE,13)
    goldnav_set_animation(leader,GN_ANIM_WALK,0)
    goldnav_follow_entity(actor,leader,165.0,60.0)
    server_cmd("goldnav_stats")
}

public move_leader()
{
    goldnav_move_to(leader,Float:{-600.0,1712.0,0.1},95.0)
}
public lose()
{
    dispose(leader)
    server_cmd("goldnav_stats")
}
public ladder()
{
    phase=2
    view(Float:{-408.0,1235.0,251.0},Float:{6.0,135.0,0.0})
    guard(Float:{-600.0,1536.0,36.1},180.0)
    goldnav_move_to(actor,Float:{-790.0,1536.0,376.1},200.0)
}
public gap()
{
    phase=3
    view(Float:{723.0,1712.0,505.0},Float:{65.0,0.0,0.0})
    guard(Float:{864.0,1552.0,276.1},90.0)
    goldnav_set_jump_height(actor,45.0)
    goldnav_set_jump_length(actor,128.0)
    goldnav_move_to(actor,Float:{864.0,1872.0,240.1},200.0)
}
public finish()
{
    server_cmd("goldnav_stats")
    cleanup()
}

stock event_log(e,const description[],other=0)
{
    if(!e || e!=(phase>=4 ? team[0] : actor)) return
    copy(lastEvent,63,description)
    server_print("SCENE %d %s %d",phase,description,other)
}
public goldnav_move_started(e) { event_log(e,"Move started"); }
public goldnav_jump_started(e) { event_log(e,"Jump started"); }
public goldnav_landed(e,Float:h) { event_log(e,"Landed",floatround(h)); }
public goldnav_ladder_started(e,l) { event_log(e,"Ladder started",l); }
public goldnav_ladder_finished(e,l) { event_log(e,"Ladder finished",l); }
public goldnav_stuck(e,o) { event_log(e,"Stuck",o); }
public goldnav_path_recalculated(e) { event_log(e,"Path updated"); }
public goldnav_target_lost(e,t) { event_log(e,"Target lost",t); }
public goldnav_obstacle_detected(e,o) { event_log(e,"Obstacle",o); }
public goldnav_move_finished(e,result)
{
    if(phase!=1) event_log(e,"Finished",result)
}

public hud()
{
    new moving,pending,following,nodes,paths,Float:ms,Float:left,Float:speed,seq
    goldnav_get_stats(moving,pending,following,nodes,paths,ms)
    new focus=phase>=4 ? team[0] : actor
    if(focus && pev_valid(focus))
    {
        speed=goldnav_get_speed(focus)
        left=goldnav_get_remaining_distance(focus)
        seq=pev(focus,pev_sequence)
#if defined SCENE_TRACE
        for(new i=0;i<6;i++) if(team[i]) { new Float:q[3]; pev(team[i],pev_origin,q); server_print("TEAM %d %d %.1f %.1f %.1f",phase,i,q[0],q[1],goldnav_get_speed(team[i])); }
        new Float:where[3]
        pev(focus,pev_origin,where)
        server_print("POS %.1f %.1f %.1f",where[0],where[1],where[2])
        server_print("SAMPLE %d %.1f %.1f %d %d %d %d",phase,speed,left,seq,following,goldnav_is_jumping(focus),goldnav_is_climbing(focus))
#endif
    }
    set_hudmessage(255,205,90,0.025,0.05,0,0.0,0.28,0.0,0.0,3)
    show_hudmessage(viewer,"GoldNav  /  %s^n%s   |   seq %d^nSpeed %.0f   Left %.0f",phase==1?"FOLLOW":phase==2?"LADDER":phase==3?"JUMP":phase==4?"CROWD":"SURROUND",lastEvent,seq,speed,left)
    set_hudmessage(160,235,255,0.025,0.88,0,0.0,0.28,0.0,0.0,4)
    show_hudmessage(viewer,"goldnav_stats    moving %d    following %d    pending %d^n%d nodes    %d paths    %.3f ms/frame",moving,following,pending,nodes,paths,ms)
}
