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
 if(!is_user_connected(1)){if(tick==232)reset();return;}
 set_hudmessage(250,235,140,-1.0,0.12,0,0.0,0.25,0.0,0.0,3)
 show_hudmessage(1,"%s",label)
 }
 if(tick>=233)reset()
}
stock brush(const cls[],const model[],const Float:pos[]){
 new e=engfunc(EngFunc_CreateNamedEntity,engfunc(EngFunc_AllocString,cls))
 engfunc(EngFunc_SetModel,e,model)
 set_pev(e,pev_origin,pos)
 set_pev(e,pev_speed,95.0)
 if(equal(cls,"trigger_teleport")){set_pev(e,pev_target,"gn_dest");set_pev(e,pev_spawnflags,1);}
 if(equal(cls,"func_plat")){
 set_pev(e,pev_targetname,"gn_lift")
 set_pev(e,pev_spawnflags,1)
 new key=create_kvd()
 set_kvd(key,KV_ClassName,"func_plat")
 set_kvd(key,KV_KeyName,"height")
 set_kvd(key,KV_Value,"72")
 dllfunc(DLLFunc_KeyValue,e,key)
 free_kvd(key)
 }
 if(equal(cls,"func_breakable"))set_pev(e,pev_health,10.0)
 dllfunc(DLLFunc_Spawn,e)
 return e
}
public goldnav_break_requested(e,b){
 server_print("BREAK %d %d",e,b)
 dllfunc(DLLFunc_Use,b,e)
}
public goldnav_link_started(e,action){
 server_print("LINK %d %d",e,action)
 if(action==7)engfunc(EngFunc_SetOrigin,e,Float:{-255.0,1280.0,36.1})
}
public scene(){
 if(tick==1){
 copy(label,charsmax(label),"GoldNav 2.0   |   Breakable / Pawn attack")
 actor=make(Float:{-500.0,1280.0,36.1})
 goldnav_auto_animation(actor)
 obj=brush("func_breakable","*11",Float:{-412.0,1308.0,48.0})
 server_print("REJECT %d %d %d %d",goldnav_open_door(actor,obj),goldnav_press_button(actor,obj),goldnav_ride_lift(actor,obj,Float:{-140.0,1280.0,0.0}),goldnav_via_teleport(actor,obj,Float:{-140.0,1280.0,0.0}))
 }
 if(tick==16)server_print("ATTACK %d",goldnav_break_obstacle(actor,obj,120.0))
 if(tick==20){
 obj=0
 goldnav_move_to(actor,Float:{-155.0,1280.0,0.0},145.0)
 }
 if(tick==50){
 copy(label,charsmax(label),"GoldNav 2.0   |   Use door + button")
 obj=brush("func_door","*11",Float:{-240.0,1308.0,48.0})
 target=brush("func_button","*51",Float:{-490.0,1060.0,-15.0})
 server_print("BUTTON %d",goldnav_press_button(actor,target,140.0))
 }
 if(tick==64)server_print("DOOR %d",goldnav_open_door(actor,obj,140.0))
 if(tick==77){
 destroy(obj);destroy(target)
 goldnav_move_to(actor,Float:{-500.0,1280.0,0.0},185.0)
 }
 if(tick==103){
 copy(label,charsmax(label),"GoldNav 2.0   |   Custom link / action 7")
 server_print("ROUTE %d",goldnav_via_link(actor,Float:{-385.0,1280.0,0.0},Float:{-255.0,1280.0,0.0},Float:{-150.0,1280.0,0.0},7,90.0))
 }
 if(tick==146){
 copy(label,charsmax(label),"GoldNav 2.0   |   Trigger teleport")
 destroy(actor)
 actor=make(Float:{-500.0,1280.0,36.1})
 goldnav_auto_animation(actor)
 set_pev(actor,pev_flags,pev(actor,pev_flags)|FL_MONSTER)
 target=engfunc(EngFunc_CreateNamedEntity,engfunc(EngFunc_AllocString,"info_teleport_destination"))
 set_pev(target,pev_targetname,"gn_dest")
 engfunc(EngFunc_SetOrigin,target,Float:{-260.0,1280.0,36.1})
 obj=brush("trigger_teleport","*11",Float:{-380.0,1308.0,48.0})
 server_print("PORT %d",goldnav_via_teleport(actor,obj,Float:{-140.0,1280.0,0.0},100.0,4.0))
 }

 if(tick==188){
 destroy(obj);destroy(target);destroy(actor)
 copy(label,charsmax(label),"GoldNav 2.0   |   Lift / call, board, ride, exit")
 actor=make(Float:{-470.0,1280.0,36.1})
 goldnav_auto_animation(actor)
 target=make(Float:{-250.0,1280.0,36.0})
 set_pev(target,pev_movetype,MOVETYPE_NONE)
 set_pev(target,pev_effects,EF_NODRAW)
 engfunc(EngFunc_SetSize,target,Float:{-60.0,-44.0,-36.0},Float:{60.0,44.0,36.0})
 obj=brush("func_plat","*77",Float:{220.0,-1184.0,-412.0})
 server_print("LIFT %d",goldnav_ride_lift(actor,obj,Float:{-260.0,1280.0,72.0},6.0))
 }
 if(tick>=188 && tick%4==0){
 new Float:lo[3],Float:hi[3]
 pev(target,pev_absmin,lo);pev(target,pev_absmax,hi)
 message_begin(MSG_BROADCAST,SVC_TEMPENTITY)
 write_byte(31)
 for(new i;i<3;i++)write_coord(floatround(lo[i]))
 for(new i;i<3;i++)write_coord(floatround(hi[i]))
 write_short(5);write_byte(255);write_byte(210);write_byte(70)
 message_end()
 }
 if(tick>=188 && tick%5==0){
 new Float:top[3];pev(obj,pev_absmax,top)
 server_print("TOP %d %.1f %.1f %.1f",tick,top[0],top[1],top[2])
 }
}
