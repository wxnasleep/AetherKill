#pragma once
#include "FxCollision.h"

template<class Check> void RunCollisionChecks(Check check) {
    using namespace ak;
    const auto floor=[](Vec3 from,Vec3 to,CollisionHit& hit) {
        if(from.z<=0||to.z>0)return false;
        const float t=from.z/(from.z-to.z);
        hit={from+(to-from)*t,{0,0,1}};return true;
    };
    int queries=0;
    const auto wall=[&](Vec3 from,Vec3 to,CollisionHit& hit) {
        ++queries;
        if(from.x>=0||to.x<0)return false;
        const float t=-from.x/(to.x-from.x);
        hit={from+(to-from)*t,{-1,0,0}};return true;
    };
    CollisionMotion flying;flying.position={-1,0,1};
    StepCollision(flying,{1,0,1},{1,0,0},.05f,.05f,.01f,wall);
    check(flying.position.x<0&&flying.contactAge==0&&!flying.floor,"Swept motion stops at a thin wall instead of tunneling through it");
    const auto stopped=flying.position;
    for(int i=0;i<8;++i)StepCollision(flying,{3,0,1},{1,0,0},.1f,.15f+i*.1f,.01f,wall);
    check(Length(flying.position-stopped)<.000001f&&queries==1&&ContactFade(flying.contactAge)==0,"Wall contact freezes its pose and fades without further collision queries");
    CollisionMotion falling;falling.position={0,0,1};
    StepCollision(falling,{0,0,-1},{1,.5f,0},.1f,.1f,.01f,floor);
    check(falling.floor&&falling.position.z>=.009f&&falling.contactAge==0,"Falling particles land above the collision surface");
    const float before=falling.position.x;
    StepCollision(falling,{0,0,-2},{1,.5f,0},.1f,.2f,.01f,floor);
    check(falling.position.x>before&&falling.position.z>=.009f,"Floor contact scatters sideways while staying above the floor");
    CollisionMotion free;free.position={1,2,3};
    const Vec3 target{1.2f,2.3f,3.4f};
    StepCollision(free,target,{0,0,0},.02f,.02f,.01f,[](Vec3,Vec3,CollisionHit&){return false;});
    check(Length(free.position-target)<.000001f&&free.contactAge<0,"Unobstructed particle trajectories are preserved exactly");
    const auto original=free.position;
    StepCollision(free,{5,6,7},{0,0,0},0,.02f,.01f,wall);
    check(Length(free.position-original)<.000001f,"Paused effects do not move or query collision");
    check(ContactFade(-1)==1&&ContactFade(0)==1&&ContactFade(.65f)==0,"Contact fading has a finite lifetime");
    std::array<CollisionMotion,1000> pending{};
    for(auto& motion:pending)motion.position={-1,0,1};
    size_t cursor=0;int beforeQueries=queries;
    for(int frame=0;frame<10;++frame)for(int work=0;work<100;++work) {
        auto& motion=pending[NextCollisionWork(cursor,pending.size())];
        StepCollision(motion,{10,0,1},{},.1f*(frame+1),.1f*(frame+1),.01f,wall);
    }
    bool safe=true;for(const auto& motion:pending)safe&=motion.position.x<0&&motion.contactAge==0;
    check(safe&&queries-beforeQueries==1000,"Budgeted round-robin checks every deferred particle without tunneling or starving later particles");
    CheckedPath<1> path;path.Reset({Vec3{-1,0,1}});
    path.Push({Vec3{-.01f,0,1}},.2f);path.Push({Vec3{-.01f,1,1}},.2f);
    Vec3 prior=path.points[0];bool smooth=true;
    for(int frame=0;frame<24;++frame) {
        path.Advance(1.f/60.f);const auto point=path.points[0];
        smooth&=Length(point-prior)>.001f&&Length(point-prior)<.09f&&point.x<=-.009f;
        // Stay on the checked L-shaped route, never cut the untested corner.
        smooth&=std::abs(point.y)<.0001f||std::abs(point.x+.01f)<.0001f;prior=point;
    }
    check(smooth&&Length(path.points[0]-Vec3{-.01f,1,1})<.0001f,"Sparse collision samples render smoothly every frame along checked segments without corner cutting");
    path.Advance(1.f);check(Length(path.points[0]-prior)<.0001f,"Rendering never extrapolates beyond the last safe collision point");
    path.Push({Vec3{0,1,1}},.1f);path.Push({Vec3{0,2,1}},.1f);path.Push({Vec3{0,3,1}},.1f);
    check(!path.CanPush(),"A full render path applies backpressure instead of dropping safe segments");
    for(int hz:{60,144}) {
        struct Sample {CheckedPath<1> path;float checked=0;};
        std::array<Sample,1000> samples{};size_t next=0;bool continuous=true;
        for(auto& sample:samples)sample.path.Reset({Vec3{0,0,0}});
        for(int frame=1;frame<=80;++frame) {
            const float age=float(frame)/hz;
            for(int i=0;i<100;++i) {
                auto& sample=samples[NextCollisionWork(next,samples.size())];
                sample.path.Push({Vec3{age,0,0}},age-sample.checked);sample.checked=age;
            }
            for(auto& sample:samples) {
                const float previousX=sample.path.points[0].x;sample.path.Advance(1.f/hz);
                if(frame>20)continuous&=std::abs(sample.path.points[0].x-previousX-1.f/hz)<.00001f;
                continuous&=sample.path.points[0].x<=sample.checked+.00001f;
            }
        }
        check(continuous,"1000 particles sampled over 10 frames still move on every render frame at both 60 and 144 Hz");
    }
}
