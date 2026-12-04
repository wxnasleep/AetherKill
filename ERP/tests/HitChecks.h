#pragma once
#include "HitTracker.h"
#include "Config.h"

template<class Check> void RunHitChecks(Check check) {
    using namespace ak;
    const uintptr_t me=0x1000,other=0x2000;
    HitState s;
    ObserveHit(s,{0,100,0,0},me,10.0);
    check(!IsMyKill(s,10.1,5.0),"A player nobody hit is not my kill");
    ObserveHit(s,{me,80,0,22},me,11.0);
    check(IsMyKill(s,13.0,5.0),"My hit inside the window credits the kill to me");
    check(!IsMyKill(s,17.0,5.0),"My hit older than the window does not count");
    ObserveHit(s,{other,60,0,24},me,14.0);
    check(!IsMyKill(s,14.2,5.0),"A later hit by someone else takes the kill away");
    ObserveHit(s,{me,40,0,24},me,15.0);
    check(IsMyKill(s,15.3,5.0),"My newer hit after theirs restores the kill");
    ObserveHit(s,{me,20,0,24},me,15.6);
    check(IsMyKill(s,15.8,0.5)&&!IsMyKill(s,16.3,0.5),"A short window of half a second works");
    HitState stale;
    ObserveHit(stale,{me,100,0,22},me,1.0);
    check(!IsMyKill(stale,2.0,5.0),"A stale damager already present on first sight is not counted");
    ResetHits(s);
    check(!IsMyKill(s,15.8,5.0),"Stream-out resets hit history");
    Config c;
    check(c.onlyMyKills&&c.myKillWindow==5.f,"Only my kills with a five second window is the default");
}
