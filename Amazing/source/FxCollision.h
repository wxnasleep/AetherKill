#pragma once
#include "FxMath.h"
#include <array>

namespace ak {
// Render every frame along collision-checked segments, without extrapolation.
template<size_t N> struct CheckedPath {
    struct Segment {std::array<Vec3,N> end;float duration;};
    std::array<Vec3,N> points{},start{};
    std::array<Segment,3> segments{};
    size_t head=0,count=0;
    float elapsed=0;
    void Reset(const std::array<Vec3,N>& pose) {points=start=pose;head=count=0;elapsed=0;}
    bool CanPush() const {return count<segments.size();}
    void Push(const std::array<Vec3,N>& pose,float duration) {
        if(!CanPush())return;
        if(!count)start=points;
        segments[(head+count)%segments.size()]={pose,std::max(.001f,duration)};++count;
    }
    void Advance(float dt) {
        while(count&&dt>0) {
            const auto& segment=segments[head];
            const float step=std::min(dt,std::max(0.f,segment.duration-elapsed));
            elapsed+=step;dt-=step;
            const float t=Saturate(elapsed/segment.duration);
            for(size_t i=0;i<N;++i)points[i]=start[i]+(segment.end[i]-start[i])*t;
            if(elapsed+1.e-6f<segment.duration)break;
            points=start=segment.end;elapsed=0;head=(head+1)%segments.size();--count;
        }
    }
};
inline size_t NextCollisionWork(size_t& cursor,size_t count) {
    const size_t index=cursor%count;cursor=(index+1)%count;return index;
}
struct CollisionHit {Vec3 point{},normal{};};
struct CollisionMotion {
    Vec3 position{},velocity{},normal{0,0,1};
    float contactAge=-1.f,poseAge=0.f,checkedAge=0.f;
    bool floor=false;
    CheckedPath<1> path;
};
inline float ContactFade(float age) {return age<0?1.f:1.f-Smooth(age/0.65f);}
inline void Contact(CollisionMotion& motion,CollisionHit hit,Vec3 incoming,Vec3 noise,float radius,float age) {
    auto normal=Normalize(hit.normal);
    if(Dot(incoming,normal)>0)normal=normal*(-1.f);
    motion.position=hit.point+normal*radius;motion.normal=normal;
    motion.contactAge=0;motion.poseAge=age;
    motion.floor=normal.z>0.55f&&incoming.z<0;
    auto tangent=incoming-normal*Dot(incoming,normal);
    const auto scatter=noise-normal*Dot(noise,normal);
    motion.velocity=motion.floor?tangent*0.3f+scatter*0.45f:Vec3{};
    const float speed=Length(motion.velocity);
    if(speed>2.f)motion.velocity=motion.velocity*(2.f/speed);
}
template<class Trace> void StepCollision(CollisionMotion& motion,Vec3 desired,Vec3 noise,float dt,float age,float radius,Trace trace) {
    if(dt<=0||!Finite(desired))return;
    const bool contacted=motion.contactAge>=0;
    if(contacted) {
        motion.contactAge+=dt;
        if(!motion.floor||ContactFade(motion.contactAge)<=0)return;
        desired=motion.position+motion.velocity*dt;
    }
    const auto delta=desired-motion.position;
    const float length=Length(delta);
    if(length<0.00001f)return;
    CollisionHit hit{};
    if(trace(motion.position,desired+delta*(radius/length),hit)) {
        if(contacted) {motion.floor=false;motion.velocity={};return;}
        Contact(motion,hit,delta*(1.f/dt),noise,radius,age);return;
    }
    if(contacted) {
        CollisionHit ground{};
        if(!trace(desired+motion.normal*0.02f,desired-motion.normal*(radius+0.08f),ground)||ground.normal.z<0.55f) {
            motion.floor=false;motion.velocity={};return;
        }
        motion.normal=Normalize(ground.normal);desired=ground.point+motion.normal*radius;
        motion.velocity=motion.velocity*std::exp(-dt*4.f);
    }
    motion.position=desired;
}
}
