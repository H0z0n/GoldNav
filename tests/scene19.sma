#include <amxmodx>
#include <fakemeta>
#include <goldnav>
new const mdl[]="models/player/gign/gign.mdl"
new actor, obj, target, cam, tick
new label[96]
public plugin_precache(){precache_model(mdl);precache_model("models/w_c4.mdl");}
public plugin_init(){
 register_plugin("GoldNav demo","1","H0z0n")
 set_task(0.1,"sample",901,_,_,"b")
 register_clcmd("gn_replay","reset")
}
public client_putinserver(id){set_task(1.0,"watch",id);}
public watch(id){
 if(!is_user_connected(id))return
 engclient_cmd(id,"jointeam","2")
 engclient_cmd(id,"joinclass","1")
 set_task(1.0,"viewcam",id)
}
public viewcam(id){
 if(!is_user_connected(id))return
 if(!cam){
 cam=make(Float:{-320.0,992.0,145.0},0)
 set_pev(cam,pev_movetype,MOVETYPE_NONE)
 set_pev(cam,pev_angles,Float:{20.0,90.0,0.0})
 set_pev(cam,pev_rendermode,kRenderTransAlpha)
 set_pev(cam,pev_renderamt,0.0)
 }
 set_pev(id,pev_movetype,MOVETYPE_NOCLIP)
 set_pev(id,pev_solid,SOLID_NOT)
 engfunc(EngFunc_SetView,id,cam)
 message_begin(MSG_ONE,get_user_msgid("HideWeapon"),_,id)
 write_byte(249)
 message_end()
 reset()
}
stock make(const Float:pos[3],solid=1){
 new e=engfunc(EngFunc_CreateNamedEntity,engfunc(EngFunc_AllocString,"info_target"))
 engfunc(EngFunc_SetModel,e,mdl)
 engfunc(EngFunc_SetSize,e,Float:{-16.0,-16.0,-36.0},Float:{16.0,16.0,36.0})
 set_pev(e,pev_solid,solid?SOLID_BBOX:SOLID_NOT)
 engfunc(EngFunc_SetOrigin,e,pos)
 set_pev(e,pev_sequence,1)
 set_pev(e,pev_movetype,MOVETYPE_PUSHSTEP)
 return e
}
stock destroy(&e){
 if(e && pev_valid(e)){goldnav_stop_following(e);engfunc(EngFunc_RemoveEntity,e);}
 e=0
}
public reset(){
 destroy(actor);destroy(obj);destroy(target)
 tick=0
}
public goldnav_move_finished(e,result){server_print("FIN %d %d %d",tick,e,result);}
public sample(){
 if(!goldnav_is_ready())return
 tick++
 scene()
 if(actor && !(tick%2)){
 new Float:p[3],Float:a[3],Float:m[3]
 pev(actor,pev_origin,p);pev(actor,pev_angles,a);pev(actor,pev_mins,m)
 new Float:rate,Float:frame
 pev(actor,pev_frame,frame)
 pev(actor,pev_framerate,rate)
 server_print("QA %d %.1f %.1f %.1f %.1f %.1f %d %.2f %.2f",tick,p[0],p[1],p[2],m[2],a[1],pev(actor,pev_sequence),rate,frame)
 if(!is_user_connected(1)){if(tick==104)reset();return;}
 set_hudmessage(250,235,140,-1.0,0.12,0,0.0,0.25,0.0,0.0,3)
 show_hudmessage(1,"%s",label)
 }
 if(tick>=105)reset()
}
public scene(){
 if(tick==1){
 copy(label,charsmax(label),"GoldNav 1.9   |   Auto animation + smooth crouch")
 actor=make(Float:{-500.0,1280.0,36.1})
 engfunc(EngFunc_DropToFloor,actor)
 server_print("AUTO %d",goldnav_auto_animation(actor))
 goldnav_smooth_crouch(actor,0.25)
 goldnav_set_auto_crouch(actor,true)
 server_print("DRY %d",goldnav_swim_to(actor,Float:{-330.0,1280.0,36.0}))
 goldnav_move_to(actor,Float:{-140.0,1280.0,0.0},95.0,GOLDNAV_HULL_AUTO,GOLDNAV_MOVE_EXACT)
 }
 if(tick==6){
 obj=make(Float:{-320.0,1280.0,56.0})
 engfunc(EngFunc_SetModel,obj,"models/w_c4.mdl")
 set_pev(obj,pev_movetype,MOVETYPE_NONE)
 engfunc(EngFunc_SetSize,obj,Float:{-42.0,-32.0,0.0},Float:{42.0,32.0,16.0})
 }
 if(obj && !(tick%3)){
 new Float:lo[3],Float:hi[3]
 pev(obj,pev_absmin,lo);pev(obj,pev_absmax,hi)
 message_begin(MSG_BROADCAST,SVC_TEMPENTITY)
 write_byte(31)
 for(new i;i<3;i++)write_coord(floatround(lo[i]))
 for(new i;i<3;i++)write_coord(floatround(hi[i]))
 write_short(4);write_byte(255);write_byte(180);write_byte(45)
 message_end()
 }
 if(tick==51){
 destroy(obj)
 copy(label,charsmax(label),"GoldNav 1.9   |   Strafe + target facing")
 target=make(Float:{-320.0,1370.0,36.1})
 set_pev(target,pev_angles,Float:{0.0,-90.0,0.0})
 server_print("STRAFE %d",goldnav_strafe(actor,target))
 goldnav_move_to(actor,Float:{-440.0,1280.0,0.0},220.0,GOLDNAV_HULL_AUTO,GOLDNAV_MOVE_EXACT)
 }
 if(tick==82){
 destroy(target)
 copy(label,charsmax(label),"GoldNav 1.9   |   Jump arc / 48 unit barrier")
 server_print("OFF %d",goldnav_strafe(actor,0))
 set_pev(actor,pev_angles,Float:{0.0,0.0,0.0})
 obj=make(Float:{-330.0,1280.0,24.0})
 set_pev(obj,pev_movetype,MOVETYPE_NONE)
 set_pev(obj,pev_effects,EF_NODRAW)
 set_pev(obj,pev_renderfx,kRenderFxGlowShell)
 set_pev(obj,pev_rendercolor,Float:{220.0,90.0,0.0})
 set_pev(obj,pev_renderamt,12.0)
 engfunc(EngFunc_SetSize,obj,Float:{-16.0,-24.0,-24.0},Float:{16.0,24.0,24.0})
 server_print("VAULT %d",goldnav_vault(actor,Float:{-220.0,1280.0,0.0},80.0,290.0))
 }
}