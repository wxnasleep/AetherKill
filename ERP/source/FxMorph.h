#pragma once
#include "FxMath.h"

namespace ak {
// Analytic poses for the five body-morph variations. Every function is pure:
// the same triangle and age always give the same pose, so collision probing can
// sample poses ahead of drawing exactly like the Rift and Soul variations.
struct MorphFrame { Vec3 center{},low{},high{}; float floor=0; };
struct MorphPose {
    std::array<Vec3,3> points{};
    float phase=0;   // 0..1 progress of the transformation, used for colour
    float tint=0;    // 0..1 stable selector between the two palette colours
    float alpha=1;
    float aux=0;     // variation specific: ember glow, cube glitch
    float blown=0;   // seconds since the triangle was released (ash)
    Vec3 anchor{};   // cube centre (digital decay)
    float size=1;    // cube scale (digital decay)
    uint64_t cell=0; // cube identity (digital decay)
};
inline bool UsesMorph(Variation v) {
    return v==Variation::Crystal||v==Variation::Digital||v==Variation::Singularity||v==Variation::Stars||v==Variation::Ash;
}
inline float TriangleSeed(uint32_t index) { Random r{(index+1)*747796405u}; return r.Unit(); }
inline Vec3 TriangleNoise(uint32_t index) {
    Random r{(index+1)*747796405u}; r.Unit();
    return {r.Signed(),r.Signed(),r.Signed()};
}
inline Vec3 Centroid(const std::array<Vec3,3>& p) { return (p[0]+p[1]+p[2])*(1.f/3.f); }
inline float MorphRadius(const MorphFrame& f) { return std::max(0.5f,Length(f.high-f.low)*0.5f); }
inline float MorphHeight(const MorphFrame& f) { return std::max(0.5f,f.high.z-f.low.z); }
inline float MorphEnd(float age,float duration,float from=0.62f) {
    return 1.f-Smooth((age/std::max(0.1f,duration)-from)/(1.f-from));
}
// Rigidly re-poses a triangle about its own centroid.
inline std::array<Vec3,3> Repose(const std::array<Vec3,3>& in,Vec3 from,Vec3 to,Vec3 axis,float angle,float scale) {
    std::array<Vec3,3> out;
    const Vec3 a=Normalize(axis);
    for(int j=0;j<3;++j) out[j]=to+Rotate(in[j]-from,a,angle)*scale;
    return out;
}
// Keeps a rotated triangle from poking through the ground.
inline void LiftAbove(std::array<Vec3,3>& p,float floor) {
    const float lowest=std::min({p[0].z,p[1].z,p[2].z});
    if(lowest<floor)for(auto& v:p)v.z+=floor-lowest;
}
inline float Tune(const Style& s,int i) { return Saturate(s.tune[i]); }

// Tunables (Style::tune, each 0..1):
//  Crystal       0 facet growth, 1 delay before shattering, 2 gloss
//  Digital       0 cube size, 1 cube scatter, 2 colour glitch
//  Singularity   0 height of the collapse point, 1 shock ring count, 2 ring speed
//  Stars         0 star density, 1 wireframe brightness, 2 twinkle
//  Ash           0 wind direction, 1 turbulence, 2 ember glow

// 1. Crystallisation: a front spreads from the centre, then the crystal shatters, falls and breaks on the floor.
inline MorphPose CrystalPose(const std::array<Vec3,3>& in,uint32_t index,const MorphFrame& f,float age,const Style& s) {
    const Vec3 c=Centroid(in);const float seed=TriangleSeed(index);const Vec3 noise=TriangleNoise(index);
    const float D=std::max(0.1f,s.dissolve),R=MorphRadius(f);
    const float d=Saturate(Length(c-f.center)/R);
    const float growth=Smooth((age-d*D*0.8f)/(D*0.35f+0.05f));
    const float shatterAt=(D*1.1f+0.35f)*(0.5f+Tune(s,1)),delay=seed*0.45f;
    const float t=std::max(0.f,age-shatterAt-delay);
    Vec3 flat=c-f.center;flat.z=0;
    const Vec3 drift=Normalize(flat+noise*0.3f)*(s.spread*0.35f*std::min(t,1.2f));
    Vec3 to=c+Vec3{drift.x,drift.y,0};
    to.z=c.z-3.f*t*t;
    const float lowest=f.floor+0.03f;
    if(to.z<=lowest)to.z=lowest;
    const float scale=(1.f+0.5f*Tune(s,0)*growth)*MorphEnd(age,s.duration,0.7f);
    MorphPose pose;
    pose.points=Repose(in,c,to,noise,std::min(t,1.1f)*s.spin*(0.5f+seed),scale);
    LiftAbove(pose.points,f.floor+0.01f);
    pose.phase=growth;pose.tint=seed;return pose;
}
// 2. Digital decay: a scan plane sweeps up the body and rebuilds it from cubes, which then lift off and vanish.
inline float DigitalGrid(const Style& s) { return 0.04f+0.16f*Tune(s,0); }
inline float DigitalScanHeight(const MorphFrame& f,float age,const Style& s) {
    return f.low.z+Smooth(age/std::max(0.1f,s.dissolve))*(MorphHeight(f)*1.08f);
}
inline MorphPose DigitalPose(const std::array<Vec3,3>& in,uint32_t,const MorphFrame& f,float age,const Style& s) {
    const Vec3 c=Centroid(in);const float g=DigitalGrid(s);
    const int ix=static_cast<int>(std::floor(c.x/g)),iy=static_cast<int>(std::floor(c.y/g)),iz=static_cast<int>(std::floor(c.z/g));
    const Vec3 cell{(ix+0.5f)*g,(iy+0.5f)*g,(iz+0.5f)*g};
    MorphPose pose;
    pose.cell=(static_cast<uint64_t>(ix+32768)<<40)^(static_cast<uint64_t>(iy+32768)<<20)^static_cast<uint64_t>(iz+32768);
    Random random{static_cast<uint32_t>(pose.cell*2654435761ull>>7)|1u};
    const float seed=random.Unit();
    const bool built=c.z<=DigitalScanHeight(f,age,s);
    pose.phase=built?1.f:0.f;pose.tint=seed;
    if(!built){pose.points=in;pose.anchor=c;pose.size=0;return pose;}
    const float liftAt=s.dissolve*1.1f+0.5f,delay=seed*0.6f*(0.4f+Tune(s,1))+Saturate((cell.z-f.low.z)/MorphHeight(f))*0.4f;
    const float t=std::max(0.f,age-liftAt-delay);
    const float scatter=Tune(s,1)*0.5f*t;
    const Vec3 to=cell+Vec3{random.Signed()*scatter,random.Signed()*scatter,s.lift*(0.5f*t+0.3f*t*t)};
    pose.anchor=to;pose.size=1.f-Smooth(t/1.3f);pose.aux=Smooth(t/0.6f);
    for(int j=0;j<3;++j)pose.points[j]=to+(in[j]-c)*pose.size;
    return pose;
}
// 3. Inverse singularity: the body is always pulled into one point and finished within the effect's life.
inline float SingularitySpan(const Style& s) { return std::clamp(s.dissolve,0.3f,std::max(0.3f,0.5f*s.duration)); }
inline float SingularityEnd(const Style& s) { return SingularitySpan(s)*1.2f+0.2f; }
inline MorphPose SingularityPose(const std::array<Vec3,3>& in,uint32_t,const MorphFrame& f,float age,const Style& s) {
    const float R=MorphRadius(f),Dc=SingularitySpan(s),H=MorphHeight(f);
    const Vec3 c=Centroid(in);
    const float delay=Saturate(Length(c-f.center)/R)*Dc*0.45f;
    const float k=Smooth((age-delay)/(Dc*0.75f+0.2f));
    // A whirlpool: the whole body winds several turns around the vertical axis while it shrinks to the centre.
    const float turns=1.5f+std::clamp(std::abs(s.spin),0.5f,3.f);
    const float dir=s.spin<0.f?-1.f:1.f;
    MorphPose pose;
    for(int j=0;j<3;++j) {
        const Vec3 rel=in[j]-f.center;
        // Far vertices lag behind near ones, so triangles stretch into threads.
        const float kj=Saturate(k*1.25f-0.25f*Saturate(Length(rel)/R));
        const float height=Saturate((in[j].z-f.low.z)/H);
        const float angle=dir*(2.f*Pi*turns*kj+2.5f*height*kj);
        pose.points[j]=f.center+Rotate(rel,{0,0,1},angle)*(1.f-kj);
    }
    pose.phase=k;return pose;
}
// 4. Constellation: a glowing wireframe of the body rises into the sky and breaks into twinkling stars.
inline MorphPose StarsPose(const std::array<Vec3,3>& in,uint32_t index,const MorphFrame&,float age,const Style& s) {
    const Vec3 c=Centroid(in);const float seed=TriangleSeed(index);
    const float delay=seed*0.6f;
    const float u=Smooth((age-s.dissolve*0.4f-delay)/std::max(0.5f,s.duration*0.55f));
    const Vec3 sway{std::sin(seed*40.f+age*0.9f)*s.spread*0.25f*u,std::cos(seed*31.f+age*0.7f)*s.spread*0.25f*u,0};
    MorphPose pose;
    pose.points=Repose(in,c,c+sway+Vec3{0,0,s.lift*u*u*1.6f},{0,0,1},0.f,1.f-0.55f*u);
    pose.phase=u;pose.tint=seed;return pose;
}
// 5. Ash statue: the body turns to grey stone and the wind strips it away from the head down.
inline MorphPose AshPose(const std::array<Vec3,3>& in,uint32_t index,const MorphFrame& f,float age,const Style& s) {
    const Vec3 c=Centroid(in);const float seed=TriangleSeed(index);const Vec3 noise=TriangleNoise(index);
    const float H=MorphHeight(f),D=std::max(0.1f,s.dissolve);
    const float fromHead=Saturate((f.high.z-c.z)/H);
    const float blowAt=D*0.6f+fromHead*D+seed*0.12f;
    const float t=std::max(0.f,age-blowAt);
    const float angle=Tune(s,0)*2.f*Pi;
    const Vec3 wind=Normalize({std::cos(angle),std::sin(angle),0.25f});
    const float swirl=Tune(s,1);
    Vec3 to=c+wind*(s.spread*0.9f*t+0.4f*t*t)
        +Vec3{noise.x+std::sin(t*3.f+seed*9.f)*swirl,noise.y+std::cos(t*2.6f+seed*7.f)*swirl,0}*(0.3f*swirl*t+0.1f*t)
        +Vec3{0,0,s.lift*0.15f*t};
    to.z=std::max(to.z,f.floor+0.02f);
    const float scale=1.f-Smooth(t/(0.9f+seed*0.5f));
    MorphPose pose;
    pose.points=Repose(in,c,to,noise,t*s.spin*(1.f+seed),scale);
    LiftAbove(pose.points,f.floor+0.01f);
    pose.phase=Smooth(age/(D*0.5f));pose.tint=seed;pose.blown=t;
    pose.aux=t>0.f?1.f-Smooth(t/0.5f):0.f;
    return pose;
}
inline MorphPose MorphTriangle(Variation v,const std::array<Vec3,3>& in,uint32_t index,const MorphFrame& f,float age,const Style& s) {
    switch(v) {
    case Variation::Crystal: return CrystalPose(in,index,f,age,s);
    case Variation::Digital: return DigitalPose(in,index,f,age,s);
    case Variation::Singularity: return SingularityPose(in,index,f,age,s);
    case Variation::Stars: return StarsPose(in,index,f,age,s);
    default: return AshPose(in,index,f,age,s);
    }
}
}
