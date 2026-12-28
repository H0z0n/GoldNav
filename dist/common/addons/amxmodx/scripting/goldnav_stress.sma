/* Dedicated LOCAL test instance only. Fresh de_dust2 map per run. */
#include <amxmodx>
#include <fakemeta>
#include <goldnav>
#define LIMIT 200
#define BINS 5001
new actors[LIMIT], count, requested, frames, first, arrived, failed, replans, stuck
new Float:started, Float:previous, Float:total, Float:maxFrame, Float:maxModule, Float:moduleSum
new frameBins[BINS], moduleBins[BINS], bool:running
new const model[]="models/player/gign/gign.mdl"

public plugin_precache() { precache_model(model); }
public plugin_init()
{
    register_plugin("GoldNav local stress","1.7.0-dev","GoldNav")
    register_srvcmd("gn_stress","begin")
    register_forward(FM_StartFrame,"sample")
}

public begin()
{
    if (requested) return
    new arg[8]
    read_argv(1,arg,charsmax(arg))
    requested=str_to_num(arg)
    if (requested!=100 && requested!=200) { requested=0; return; }
    set_task(2.0,"prepare")
}

public prepare()
{
    if (!goldnav_is_ready()) { set_task(0.5,"prepare"); return; }
    new limit=global_get(glb_maxEntities), used=engfunc(EngFunc_NumberOfEntities)
    server_print("[Stress] max=%d used=%d requested=%d",limit,used,requested)
    if (limit-used < requested+64) return
    for (new i; i<800 && count<requested; ++i)
    {
        new Float:pos[3],Float:end[3],Float:normal[3]
        pos[0]=-96.0+float(i%20)*40.0
        pos[1]=2056.0+float(i/20)*40.0
        pos[2]=-36.0
        if (i>=400) {
            pos[0]=-960.0+float(i%20)*40.0
            pos[1]=-960.0+float((i-400)/20)*40.0
            pos[2]=240.0
        }
        end=pos
        end[2]=pos[2]-144.0
        engfunc(EngFunc_TraceHull,pos,end,DONT_IGNORE_MONSTERS,HULL_HUMAN,0,0)
        if (get_tr2(0,TR_StartSolid) || get_tr2(0,TR_AllSolid)) continue
        get_tr2(0,TR_vecPlaneNormal,normal)
        if (normal[2]<0.75) continue
        get_tr2(0,TR_vecEndPos,pos)
        new e=engfunc(EngFunc_CreateNamedEntity,engfunc(EngFunc_AllocString,"info_target"))
        if (!e || !pev_valid(e)) break
        engfunc(EngFunc_SetModel,e,model)
        engfunc(EngFunc_SetSize,e,Float:{-16.0,-16.0,-36.0},Float:{16.0,16.0,36.0})
        set_pev(e,pev_classname,"goldnav_stress_actor")
        set_pev(e,pev_solid,SOLID_BBOX)
        set_pev(e,pev_movetype,MOVETYPE_PUSHSTEP)
        engfunc(EngFunc_SetOrigin,e,pos)
        actors[count++]=e
    }
    if (count!=requested) { server_print("[Stress] insufficient positions=%d",count); return; }
    new Float:dest[3]
    for (new i; i<count; ++i)
    {
        pev(actors[count-1-i],pev_origin,dest)
        dest[2]-=36.0
        goldnav_set_avoidance(actors[i],true)
        if (!goldnav_move_to(actors[i],dest,160.0,GOLDNAV_HULL_AUTO,GOLDNAV_MOVE_EXACT)) failed++
    }
    started=get_gametime()
    first=frames
    running=true
    server_print("[Stress] start=%d",count)
}

percentile(const histogram[],n,percent)
{
    new sum
    for (new i; i<BINS; ++i) {
        sum+=histogram[i]
        if (sum*100>=n*percent) return i
    }
    return BINS-1
}

public sample()
{
    new moving,pending,following,nodes,paths,Float:avg
    goldnav_get_stats(moving,pending,following,nodes,paths,avg)
    new Float:elapsed=avg*float(frames),Float:module=elapsed-previous
    previous=elapsed
    frames++
    if (!running) return FMRES_IGNORED
    new Float:dt
    global_get(glb_frametime,dt)
    dt*=1000.0
    frameBins[clamp(floatround(dt*10.0),0,BINS-1)]++
    moduleBins[clamp(floatround(module*100.0),0,BINS-1)]++
    total+=dt
    moduleSum+=module
    maxFrame=floatmax(maxFrame,dt)
    maxModule=floatmax(maxModule,module)
    new Float:seconds=get_gametime()-started
    if (seconds<20.0) return FMRES_IGNORED
    running=false
    new n=frames-first
    server_print("[Stress] n=%d seconds=%.3f frames=%d fps=%.2f paths=%d pps=%.1f",count,seconds,n,float(n)/seconds,paths,float(paths)/seconds)
    server_print("[Stress] frame_ms avg=%.3f p50=%.1f p95=%.1f p99=%.1f max=%.2f",total/n,percentile(frameBins,n,50)/10.0,percentile(frameBins,n,95)/10.0,percentile(frameBins,n,99)/10.0,maxFrame)
    server_print("[Stress] module_ms_est avg=%.3f p50=%.2f p95=%.2f p99=%.2f max=%.2f",moduleSum/n,percentile(moduleBins,n,50)/100.0,percentile(moduleBins,n,95)/100.0,percentile(moduleBins,n,99)/100.0,maxModule)
    server_print("[Stress] arrived=%d failed=%d moving=%d pending=%d replans=%d stuck=%d",arrived,failed,moving,pending,replans,stuck)
    server_cmd("goldnav_status")
    return FMRES_IGNORED
}

public goldnav_move_finished(e,result)
{
    if (!running || !pev_valid(e)) return
    new name[32]
    pev(e,pev_classname,name,charsmax(name))
    if (!equal(name,"goldnav_stress_actor")) return
    if (result==GOLDNAV_STATE_ARRIVED) arrived++
    else failed++
    goldnav_stop_following(e)
    if (pev_valid(e)) engfunc(EngFunc_RemoveEntity,e)
}
public goldnav_path_recalculated(e) { if (running) replans++; }
public goldnav_stuck(e,obstacle) { if (running) stuck++; }

