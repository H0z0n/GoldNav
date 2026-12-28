// Included in goldnav_module.cpp inside namespace goldnav.
bool GoldNavModule::SmoothCrouch(edict_t* e,float seconds)
{
    if (!IsValidEntity(e) || ENTINDEX(e)<=gpGlobals->maxClients || !(seconds>=0 && seconds<=1)) return false;
    ParamsFor(e)->seconds=seconds;
    return true;
}

bool GoldNavModule::AutoAnimation(edict_t* e,bool enabled)
{
    if (!IsValidEntity(e) || ENTINDEX(e)<=gpGlobals->maxClients) return false;
    if (enabled && !e->v.modelindex) return false;
    static const char* names[GN_ANIM_COUNT][5] = {
        {"idle1","idle","stand"},{"walk","walk1"},{"run","run1"},{"jump","hop"},
        {"fall","glide"},{"land"},{"climb","ladder"},{"crouchrun","crouch_walk","crouch_idle","duck"},
        {"strafeleft","strafe_left"},{"straferight","strafe_right"},
        {"backpedal","run_back"},{"vault","climb","jump"},{"swim","swim1","float"}
    };
    auto& p=*ParamsFor(e);
    int count=0;
    for (int i=0;i<GN_ANIM_COUNT;++i)
    {
        auto& a=p.animations[i];
        if (p.automatic[i]) { a=Animation(); p.automatic[i]=false; }
        if (!enabled || (a.sequence>=0 && a.model==e->v.modelindex)) continue;
        // CS player walk expects gait blending by the player renderer.
        // Standalone edicts play the full sequence including its T-pose.
        auto* hdr=i==GN_ANIM_WALK ? static_cast<studiohdr_t*>(g_engfuncs.pfnGetModelPtr(e)) : nullptr;
        if (i==GN_ANIM_WALK && hdr && !std::memcmp(&hdr->id,"IDST",4) && hdr->numseq>13)
        {
            const auto* seq=reinterpret_cast<const mstudioseqdesc_t*>(
                reinterpret_cast<const char*>(hdr)+hdr->seqindex);
            if (!std::strncmp(seq[13].label,"ref_aim_carbine",32) && SetAnimation(e,i,-1,"run",1.f))
            {
                p.automatic[i]=true;
                ++count;
                continue;
            }
        }
        for (auto name:names[i])
            if (name && SetAnimation(e,i,-1,name,1))
            {
                p.automatic[i]=true;
                ++count;
                break;
            }
    }
    return !enabled || count>0;
}

bool GoldNavModule::Strafe(edict_t* e,edict_t* target)
{
    if (!IsValidEntity(e) || ENTINDEX(e)<=gpGlobals->maxClients || target==e ||
        (target && !IsValidEntity(target))) return false;
    auto& p=*ParamsFor(e);
    p.face=target ? ENTINDEX(target) : 0;
    p.faceSerial=target ? target->serialnumber : 0;
    return true;
}

void GoldNavModule::Orient(edict_t* e,EntityParams& p,float dt)
{
    auto delta=[&](edict_t* t) {
        Vector d=t->v.origin-e->v.origin;
        float a=std::atan2(d.y,d.x)*57.29578f-e->v.angles.y;
        if (!std::isfinite(a)) return 0.f;
        a=std::fmod(a,360.f);
        while (a>180) a-=360;
        while (a< -180) a+=360;
        return a;
    };
    if (p.face)
    {
        auto* t=GoldNav_EdictByIndex(p.face);
        if (!IsValidEntity(t) || t->serialnumber!=p.faceSerial) p.face=0;
        else e->v.angles.y+=std::clamp(delta(t),-360*dt,360*dt);
    }
}

namespace {
bool ClearSegment(edict_t* e,Vector a,Vector b)
{
    TraceResult tr{};
    g_engfuncs.pfnTraceHull(a,b,dont_ignore_monsters,human_hull,e,&tr);
    return !tr.fStartSolid && !tr.fAllSolid && tr.flFraction==1;
}

bool StandardBody(edict_t* e,const Vector* goal,float speed)
{
    return goal && std::isfinite(goal->x) && std::isfinite(goal->y) && std::isfinite(goal->z) &&
        speed>0 && speed<=600 && e->v.mins==Vector(-16,-16,-36) && e->v.maxs==Vector(16,16,36);
}

bool Wet(Vector p) { return g_engfuncs.pfnPointContents(p)==CONTENTS_WATER; }
}

bool GoldNavModule::Vault(edict_t* e,const Vector* landing,float height,float speed)
{
    if (!IsValidEntity(e) || ENTINDEX(e)<=gpGlobals->maxClients || !StandardBody(e,landing,speed) ||
        !(height>=8 && height<=160)) return false;
    Vector from=e->v.origin, goal=*landing+Vector(0,0,36.1f);
    if ((goal-from).Length()>256 || ClearSegment(e,from,goal)) return false;
    TraceResult tr{};
    g_engfuncs.pfnTraceHull(goal+Vector(0,0,2),goal-Vector(0,0,8),dont_ignore_monsters,human_hull,e,&tr);
    if (tr.fStartSolid || tr.flFraction==1 || tr.vecPlaneNormal.z<0.7f) return false;
    goal=tr.vecEndPos+Vector(0,0,0.1f);
    // Playback consumes these exact swept chords at constant horizontal speed.
    const Vector delta=goal-from;
    const float span=std::sqrt(delta.x*delta.x+delta.y*delta.y);
    if (span<16 || std::abs(delta.z)>height) return false;
    const int samples=std::max(24,static_cast<int>(span/3));
    for (float lift=8;lift<=height+std::abs(delta.z);lift+=2)
    {
        std::vector<Vector> curve;
        Vector last=from;
        for (int i=1;i<=samples;++i)
        {
            float t=float(i)/samples;
            Vector next=from+delta*t;
            next.z+=4*lift*t*(1-t);
            if (next.z>from.z+height || !ClearSegment(e,last,next)) break;
            curve.push_back(next);
            last=next;
        }
        if (int(curve.size())!=samples) continue;
        int id;
        auto* a=BeginAgent(e,id);
        if (!a) return false;
        a->waypoints.assign(curve.rbegin(),curve.rend());
        a->jumping=a->airborne=true;
        a->special=GN_ANIM_VAULT;
        a->speed=speed;
        a->state=GOLDNAV_STATE_MOVING;
        return true;
    }
    return false;
}

bool GoldNavModule::SwimTo(edict_t* e,const Vector* goal,float speed)
{
    if (!IsValidEntity(e) || ENTINDEX(e)<=gpGlobals->maxClients || !StandardBody(e,goal,speed)) return false;
    Vector from=e->v.origin;
    float distance=(*goal-from).Length();
    if (distance>2048 || !Wet(from) || !Wet(*goal) || !ClearSegment(e,from,*goal)) return false;
    for (float d=8;d<distance;d+=8)
        if (!Wet(from+(*goal-from)*(d/distance))) return false;
    int id;
    auto* a=BeginAgent(e,id);
    if (!a) return false;
    a->waypoints={*goal};
    a->special=GN_ANIM_SWIM;
    a->speed=speed;
    a->state=GOLDNAV_STATE_MOVING;
    return true;
}

void GoldNavModule::SpecialStep(edict_t* e,Agent& a,float dt)
{
    int id=ENTINDEX(e);
    if (!a.started) { a.started=true; Emit(id,a,GN_STARTED); }
    if (a.special==GN_ANIM_VAULT && !a.mover.initialized) Emit(id,a,GN_JUMPED);
    Vector pos=e->v.origin, next=pos;
    float budget=a.speed*dt;
    while (budget>0 && !a.waypoints.empty())
    {
        Vector d=a.waypoints.back()-next;
        float len=a.special==GN_ANIM_VAULT ? std::sqrt(d.x*d.x+d.y*d.y) : d.Length();
        Vector end=len<=budget ? a.waypoints.back() : next+d*(budget/len);
        if (!ClearSegment(e,next,end) || (a.special==GN_ANIM_SWIM && !Wet(end)))
            return FinishAgent(id,e,a,GOLDNAV_STATE_FAILED);
        next=end;
        if (len<=budget) a.waypoints.pop_back();
        budget-=len;
    }
    e->v.velocity=Vector(0,0,0);
    a.mover.initialized=true;
    a.mover.onGround=false;
    e->v.flags |= FL_ONGROUND;
    g_engfuncs.pfnSetOrigin(e,next);
    a.velocity=dt>0 ? FromEngine(next-pos)*(1.f/dt) : Vec3();
    a.Animate(e,true,a.special,a.speed);
    if (a.waypoints.empty() && a.special==GN_ANIM_VAULT) Emit(id,a,GN_LANDED,0,0);
    if (a.waypoints.empty()) FinishAgent(id,e,a,GOLDNAV_STATE_ARRIVED);
}

bool GoldNavModule::SyncGait(edict_t* e,bool enabled)
{
    if (!IsValidEntity(e) || ENTINDEX(e)<=gpGlobals->maxClients) return false;
    ParamsFor(e)->syncGait=enabled ? 1 : 0;
    return true;
}
