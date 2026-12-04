#pragma once
#include <cstdint>

namespace ak {
// Pure logic: decides whether the local player owns a kill.
// A kill is "mine" when I hit the victim within the window and nobody else hit them afterwards.
struct HitSample {
    uintptr_t attacker=0;   // CPed::m_pLastEntityDamage
    float health=0,armour=0;
    int weapon=0;           // CPed::m_nLastWeaponDamage
};
struct HitState {
    bool seen=false;
    HitSample last{};
    double lastMine=-1.e9,lastOther=-1.e9; // seconds
};
inline void ObserveHit(HitState& state,const HitSample& now,uintptr_t localPed,double seconds) {
    if(state.seen&&now.attacker) {
        const bool changed=now.attacker!=state.last.attacker||now.weapon!=state.last.weapon||
            now.health<state.last.health-0.001f||now.armour<state.last.armour-0.001f;
        if(changed) {
            if(localPed&&now.attacker==localPed)state.lastMine=seconds;
            else state.lastOther=seconds;
        }
    }
    state.last=now;state.seen=true;
}
inline bool IsMyKill(const HitState& state,double seconds,double window) {
    if(state.lastMine<0)return false;
    if(seconds-state.lastMine>window||seconds<state.lastMine)return false;
    return state.lastOther<=state.lastMine;
}
inline void ResetHits(HitState& state) {state=HitState{};}
}
