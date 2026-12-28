// Map interactions are opt-in. Never dispatch Use on an arbitrary edict.
namespace {
bool IsClass(edict_t* obj,const char* name)
{
    return obj && !obj->free && obj->pvPrivateData && !(obj->v.flags&FL_KILLME) &&
        !std::strcmp(STRING(obj->v.classname),name);
}
bool ValidPoint(const Vector* p)
{
    return p && std::abs(p->x)<32768 && std::abs(p->y)<32768 && std::abs(p->z)<32768;
}
bool CanReach(edict_t* e,edict_t* obj,float reach)
{
    if (!e || e->free || !e->pvPrivateData || ENTINDEX(e)<=gpGlobals->maxClients ||
        e==obj || !(reach>=1 && reach<=192)) return false;
    Vector a=e->v.origin, b=a;
    for (int i=0;i<3;++i)
        b[i]=std::min(std::max(a[i],obj->v.absmin[i]),obj->v.absmax[i]);
    if ((b-a).Length()>reach) return false;
    TraceResult tr{};
    g_engfuncs.pfnTraceLine(a,b,dont_ignore_monsters,e,&tr);
    return tr.pHit==obj || (!tr.fStartSolid && tr.flFraction==1);
}
bool Activate(edict_t* obj,edict_t* e)
{
    auto* dll=gpGamedllFuncs ? gpGamedllFuncs->dllapi_table : nullptr;
    if (!dll || !dll->pfnUse) return false;
    dll->pfnUse(obj,e);
    return true;
}
bool TripArgs(const Vector* goal,float speed,float timeout)
{
    return ValidPoint(goal) && speed>=1 && speed<=600 && timeout>0 && timeout<=120;
}
}

bool GoldNavModule::OpenDoor(edict_t* e,edict_t* door,float reach)
{
    return (IsClass(door,"func_door") || IsClass(door,"func_door_rotating")) &&
        CanReach(e,door,reach) && Activate(door,e);
}
bool GoldNavModule::PressButton(edict_t* e,edict_t* button,float reach)
{
    return (IsClass(button,"func_button") || IsClass(button,"func_rot_button")) &&
        CanReach(e,button,reach) && Activate(button,e);
}
bool GoldNavModule::BreakObstacle(edict_t* e,edict_t* obstacle,float reach)
{
    return IsClass(obstacle,"func_breakable") && obstacle->v.solid!=SOLID_NOT &&
        CanReach(e,obstacle,reach);
}

bool GoldNavModule::ViaLink(edict_t* e,const Vector* entry,const Vector* destination,
                             const Vector* goal,int action,float speed,float timeout)
{
    if (!ValidPoint(entry) || !ValidPoint(destination) || !TripArgs(goal,speed,timeout) ||
        action<=0 || !MoveEntityTo(e,FromEngine(*entry),speed,GOLDNAV_HULL_AUTO,GOLDNAV_MOVE_EXACT)) return false;
    auto& x=m_agents.at(ENTINDEX(e)).crossing;
    x.kind=Crossing::Link;
    x.destination=FromEngine(*destination);
    x.goal=FromEngine(*goal);
    x.action=action;
    x.deadline=gpGlobals->time+timeout;
    return true;
}

bool GoldNavModule::ViaTeleport(edict_t* e,edict_t* trigger,const Vector* goal,float speed,float timeout)
{
    if (!IsClass(trigger,"trigger_teleport") || trigger->v.solid!=SOLID_TRIGGER || !trigger->v.target ||
        !TripArgs(goal,speed,timeout)) return false;
    auto* out=g_engfuncs.pfnFindEntityByString(nullptr,"targetname",STRING(trigger->v.target));
    if (!IsValidEntity(out) || ENTINDEX(out)<=gpGlobals->maxClients) return false;
    Vector entry=(trigger->v.absmin+trigger->v.absmax)*0.5f;
    entry.z=trigger->v.absmin.z+1;
    if (!ViaLink(e,&entry,&out->v.origin,goal,1,speed,timeout)) return false;
    auto& x=m_agents.at(ENTINDEX(e)).crossing;
    x.kind=Crossing::Teleport;
    x.object=ENTINDEX(trigger);
    x.serial=trigger->serialnumber;
    return true;
}

bool GoldNavModule::RideLift(edict_t* e,edict_t* lift,const Vector* exitPoint,float timeout,float speed)
{
    if (!(IsClass(lift,"func_plat") || IsClass(lift,"func_platrot") || IsClass(lift,"func_train")) ||
        !TripArgs(exitPoint,speed,timeout) || !IsValidEntity(e) || !StandardBody(e,exitPoint,speed)) return false;
    Vector center=(lift->v.absmin+lift->v.absmax)*0.5f;
    if ((FromEngine(center)-FromEngine(e->v.origin)).Length2D()>192) return false;
    int id;
    Agent* a=BeginAgent(e,id);
    if (!a) return false;
    a->state=GOLDNAV_STATE_MOVING;
    a->speed=speed;
    auto& x=a->crossing;
    x.kind=Crossing::Lift;
    x.object=ENTINDEX(lift);
    x.serial=lift->serialnumber;
    x.goal=FromEngine(*exitPoint);
    x.deadline=gpGlobals->time+timeout;
    x.phase=1;
    return true;
}

// Consume waiting frames without passing a discontinuity to the ground follower.
bool GoldNavModule::Cross(edict_t* e,Agent& a,float dt)
{
    auto& x=a.crossing;
    const int id=ENTINDEX(e);
    const Vec3 feet=FromEngine(e->v.origin)+ComputeEntityHull(e).feetOffset;
    auto finish=[&](bool ok) {
        const auto goal=x.goal;
        x=Crossing();
        if (!ok) FinishAgent(id,e,a,GOLDNAV_STATE_FAILED);
        else
        {
            a.follow.Reset();
            a.goal=goal;
            a.hasLastFeet=false;
            a.mover={};
            a.pendingTime=0;
            a.replans=0;
            a.hullType=GOLDNAV_HULL_AUTO;
            a.flags=GOLDNAV_MOVE_EXACT;
            a.state=GOLDNAV_STATE_PENDING;
        }
        return true;
    };
    if (gpGlobals->time>x.deadline) return finish(false);
    auto* obj=x.object ? GoldNav_EdictByIndex(x.object) : nullptr;
    if (x.object && (!IsValidEntity(obj) || obj->serialnumber!=x.serial)) return finish(false);
    if (x.kind==Crossing::Teleport)
    {
        if (Distance(feet,x.destination)<48 || Distance(FromEngine(e->v.origin),x.destination)<48)
            return finish(true);
        if (!x.phase) return false;
        if (x.phase==1)
        {
            x.phase=2;
            for (int i=0;i<3;++i)
                if (e->v.absmin[i]>obj->v.absmax[i] || e->v.absmax[i]<obj->v.absmin[i]) return finish(false);
            EmulateTouch(e,x.object);
        }
        return true;
    }
    if (x.kind==Crossing::Link)
    {
        if (!x.phase) return false;
        if (x.phase==1) { x.phase=2; Emit(id,a,GN_LINK_STARTED,x.action); }
        else if (Distance(feet,x.destination)<=32) return finish(true);
        return true;
    }
    const float top=obj->v.absmax.z-1;
    Vector center=(obj->v.absmin+obj->v.absmax)*0.5f;
    center.z=top+36.1f;
    if (x.phase<=2)
    {
        if (std::abs(top-feet.z)>4)
        {
            if (x.phase==1) { x.phase=2; Activate(obj,e); }
            return true;
        }
        Vector delta=center-e->v.origin;
        if (delta.Length()>3)
        {
            Vector next=e->v.origin+delta*std::min(1.f,a.speed*dt/delta.Length());
            if (!ClearSegment(e,e->v.origin,next)) return finish(false);
            const float travel=(next-e->v.origin).Length();
            g_engfuncs.pfnSetOrigin(e,next);
            a.Animate(e,true,GN_ANIM_WALK,a.speed,travel);
            return true;
        }
        a.Animate(e,false);
        x.phase=3;
        e->v.groundentity=obj;
        e->v.flags|=FL_ONGROUND;
        Activate(obj,e);
        return true;
    }
    if (Distance2D(feet,FromEngine(center))>64 || std::abs(feet.z-top)>12) return finish(false);
    if (std::abs(x.goal.z-top)<=4 && std::abs(obj->v.velocity.z)<1) return finish(true);
    return true;
}

bool GoldNavModule::AutoDoors(edict_t* e,bool enabled)
{
    if (!IsValidEntity(e) || ENTINDEX(e)<=gpGlobals->maxClients) return false;
    ParamsFor(e)->autoDoors=enabled;
    return true;
}
