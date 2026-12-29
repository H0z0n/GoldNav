bool GoldNavModule::Intercept(edict_t* e,edict_t* target,float speed,float horizon,float stop)
{
    if (!(speed>=1 && speed<=600 && horizon>=0 && horizon<=8 && stop>=0 && stop<=4096) ||
        !FollowEntity(e,target,speed,stop,0)) return false;
    m_agents.at(ENTINDEX(e)).horizon=horizon;
    return true;
}

bool GoldNavModule::Adaptive(edict_t* e,bool enabled,int threshold,float ttl,float penalty)
{
    if (!IsValidEntity(e) || ENTINDEX(e)<=gpGlobals->maxClients ||
        (enabled && !(threshold>=1 && threshold<=10 && ttl>=1 && ttl<=3600 && penalty>=1 && penalty<=10000)))
        return false;
    auto& p=*ParamsFor(e);
    p.memory={};
    if (enabled)
    {
        p.memory.threshold=threshold;
        p.memory.ttl=ttl;
        p.memory.penalty=penalty;
    }
    return true;
}
