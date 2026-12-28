/* GoldNav editor. The server must grant ADMIN_RCON through its normal admin system.
 * gn_edit on | off | select | add | delete | move | link | unlink |
 * block [radius] | resize [radius] | unblock | duck | stand | undo | discard | save | load
 */
#include <amxmodx>
#include <fakemeta>
#include <goldnav>

new owner
new bool:marked
new Float:source[3]
new status[80]
new const commands[][]={"draw","add","delete","move","link","unlink","block","unblock",
    "undo","discard","save","load","duck","stand","resize"}

public plugin_init()
{
    register_plugin("GoldNav map editor","1.8.0-dev","GoldNav")
    register_clcmd("gn_edit","edit_command",ADMIN_RCON)
    set_task(0.5,"draw_preview",180,_,_,"b")
}

bool:authorized(id)
{
    return id>0 && is_user_connected(id) && !is_user_bot(id) && (get_user_flags(id)&ADMIN_RCON)!=0
}

public client_disconnected(id)
{
    if (owner==id) close_editor()
}

close_editor()
{
    if (owner) goldnav_editor(owner,GN_EDIT_DISCARD,source,source)
    owner=0
    marked=false
}

bool:aim(id,Float:point[3])
{
    new Float:eye[3],Float:offset[3],Float:angles[3],Float:dir[3],Float:end[3]
    pev(id,pev_origin,eye)
    pev(id,pev_view_ofs,offset)
    pev(id,pev_v_angle,angles)
    angle_vector(angles,ANGLEVECTOR_FORWARD,dir)
    for (new i; i<3; i++) {
        eye[i]+=offset[i]
        end[i]=eye[i]+dir[i]*1024.0
    }
    engfunc(EngFunc_TraceLine,eye,end,IGNORE_MONSTERS,id,0)
    new Float:fraction
    get_tr2(0,TR_flFraction,fraction)
    get_tr2(0,TR_vecEndPos,point)
    return fraction<1.0
}

public edit_command(id)
{
    if (!authorized(id)) {
        console_print(id,"[GoldNav] ADMIN_RCON required")
        return PLUGIN_HANDLED
    }
    new cmd[16]
    read_argv(1,cmd,charsmax(cmd))
    if (owner && owner!=id) {
        console_print(id,"[GoldNav] Editor already in use")
        return PLUGIN_HANDLED
    }
    if (equali(cmd,"on")) {
        owner=id
        copy(status,charsmax(status),"Aim at the floor and select a node")
        return PLUGIN_HANDLED
    }
    if (!owner) {
        console_print(id,"[GoldNav] gn_edit on")
        return PLUGIN_HANDLED
    }
    if (equali(cmd,"off")) {
        close_editor()
        return PLUGIN_HANDLED
    }
    new Float:at[3],bool:hit=aim(id,at)
    if (equali(cmd,"select") && hit) {
        source=at
        marked=true
        copy(status,charsmax(status),"Source selected")
        return PLUGIN_HANDLED
    }
    for (new op=1;op<sizeof commands;op++) {
        if (!equali(cmd,commands[op])) continue
        new bool:pair=(op==GN_EDIT_LINK || op==GN_EDIT_UNLINK || op==GN_EDIT_MOVE)
        if ((op<GN_EDIT_UNDO || op>GN_EDIT_LOAD) && !hit) {
            copy(status,charsmax(status),"Aim at the floor within 1024 units")
            return PLUGIN_HANDLED
        }
        if (pair && !marked) {
            copy(status,charsmax(status),"Use gn_edit select first")
            return PLUGIN_HANDLED
        }
        new arg[16],Float:radius=48.0
        if (read_argc()>2) {
            read_argv(2,arg,charsmax(arg))
            radius=str_to_float(arg)
        }
        new bool:ok
        if (pair) ok=goldnav_editor(id,op,source,at,radius)
        else ok=goldnav_editor(id,op,at,at,radius)
        formatex(status,charsmax(status),"%s   /   %s",commands[op],ok ? "Applied" : "Rejected")
        console_print(id,"[GoldNav] %s",status)
        return PLUGIN_HANDLED
    }
    console_print(id,"gn_edit select/add/delete/move/link/unlink/duck/stand/block/resize/unblock/undo/discard/save/load/off")
    return PLUGIN_HANDLED
}

public draw_preview()
{
    if (!owner) return
    if (!authorized(owner)) {
        close_editor()
        return
    }
    new Float:at[3]
    if (aim(owner,at)) {
        if (!marked) source=at
        goldnav_editor(owner,GN_EDIT_DRAW,at,source)
    }
    set_hudmessage(64,222,192,0.035,0.18,0,0.0,0.6,0.0,0.0,3)
    show_hudmessage(owner,"GOLDNAV   /   MESH EDITOR^n%s^n^nWhite   Aim     Gold   Selection^nGreen   Links   Red   Exclusion^n^ngn_edit   select | link | block^ngn_edit   undo | save | discard",status)
}
