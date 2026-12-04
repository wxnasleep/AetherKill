#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <array>
#include <iterator>

namespace ak {
constexpr float Pi = 3.14159265358979323846f;
struct Vec3 {
    float x{}, y{}, z{};
    Vec3 operator+(Vec3 b) const { return {x+b.x,y+b.y,z+b.z}; }
    Vec3 operator-(Vec3 b) const { return {x-b.x,y-b.y,z-b.z}; }
    Vec3 operator*(float s) const { return {x*s,y*s,z*s}; }
    Vec3& operator+=(Vec3 b) { x+=b.x; y+=b.y; z+=b.z; return *this; }
};
inline float Dot(Vec3 a, Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline Vec3 Cross(Vec3 a, Vec3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
inline float Length(Vec3 v) { return std::sqrt(Dot(v,v)); }
inline Vec3 Normalize(Vec3 v) { const float n=Length(v); return n>1.e-6f ? v*(1.f/n) : Vec3{0,0,1}; }
inline bool Finite(Vec3 v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z); }
inline float Saturate(float x) { return std::clamp(x,0.f,1.f); }
inline float Smooth(float x) { x=Saturate(x); return x*x*(3.f-2.f*x); }
inline float Pulse(float age, float attack, float hold, float decay) {
    if (age<0 || age>=attack+hold+decay) return 0;
    if (age<attack) return Smooth(age/std::max(attack,0.001f));
    return 1.f-Smooth((age-attack-hold)/std::max(decay,0.001f));
}
inline float Limit(float value,float low,float high,float fallback) {
    return std::clamp(std::isfinite(value)?value:fallback,low,high);
}
struct Random {
    uint32_t state;
    uint32_t Next() { state^=state<<13; state^=state>>17; state^=state<<5; return state; }
    float Unit() { return (Next()>>8)*(1.f/16777216.f); }
    float Signed() { return Unit()*2.f-1.f; }
};
inline Vec3 SurfaceSample(Vec3 a,Vec3 b,Vec3 c,float u,float v) {
    u=std::sqrt(Saturate(u)); v=Saturate(v);
    return a*(1-u)+b*(u*(1-v))+c*(u*v);
}
inline Vec3 Rotate(Vec3 v,Vec3 axis,float angle) {
    const float c=std::cos(angle),s=std::sin(angle);
    return v*c+Cross(axis,v)*s+axis*(Dot(axis,v)*(1-c));
}
enum class Mode : int { Dust, Prism, Nova, Vortex, Embers, Count };
inline constexpr const char* ModeNames[]={"Восходящая пыль","Хроматические осколки","Кинематографическая вспышка","Эфирный вихрь","Солнечные угли"};
// Slot 1 is retired; retain the other INI indices and their saved settings.
enum class Variation : int { Aether, Reserved, Fragments, Soul, Flash, Rift, Press, Crystal, Digital, Singularity, Stars, Ash, Count };
inline constexpr const char* VariationNames[]={"Эфирное растворение","","Полигональный разлёт","Вознесение души","Белое выгорание","Диагональный разрез","Гравитационный пресс","Кристаллизация","Цифровой распад","Обратная сингулярность","Созвездие","Пепельная статуя"};
inline constexpr Variation ActiveVariations[]={Variation::Aether,Variation::Fragments,Variation::Soul,Variation::Rift,Variation::Press,
    Variation::Crystal,Variation::Digital,Variation::Singularity,Variation::Stars,Variation::Ash};
// The diagonal cut always plays at its tuned length.
inline constexpr float RiftDuration=4.2f;
inline Variation RandomVariation(Random& random,Variation previous) {
    std::array<Variation,std::size(ActiveVariations)> choices{};size_t count=0;
    for(auto variation:ActiveVariations)if(variation!=previous)choices[count++]=variation;
    return choices[random.Next()%count];
}
struct FlashFrames {uint32_t frame=UINT32_MAX;unsigned white=0;};
inline int FlashPhase(float age,float hold,uint32_t frame,FlashFrames& state) {
    if(age<hold)return 0;
    if(state.frame!=frame){state.frame=frame;if(state.white<3)++state.white;}
    return state.white<=2?1:2;
}
struct Color { float r=0.18f,g=0.70f,b=1.f; };
inline Color Mix(Color a,Color b,float t) { return {a.r+(b.r-a.r)*t,a.g+(b.g-a.g)*t,a.b+(b.b-a.b)*t}; }
struct Style {
    float duration=3.8f, dissolve=0.85f, lift=2.4f, spread=1.2f, size=0.025f;
    float light=1.f, attack=0.16f, hold=0.65f, decay=1.5f, spin=1.6f;
    int particles=1600;
    float tune[3]={0.5f,0.5f,0.5f}; // per-variation tunables, 0..1
    Color primary{}, secondary{0.75f,0.25f,1.f};
};
inline void Sanitize(Style& s) {
    s.duration=Limit(s.duration,1.2f,10.f,3.8f);
    s.dissolve=Limit(s.dissolve,0.05f,std::min(2.5f,s.duration*0.7f),0.85f);
    s.lift=Limit(s.lift,0.f,8.f,2.4f); s.spread=Limit(s.spread,0.f,6.f,1.2f);
    s.size=Limit(s.size,0.005f,0.16f,0.025f); s.light=Limit(s.light,0.f,4.f,1.f);
    s.attack=Limit(s.attack,0.02f,1.f,0.16f); s.hold=Limit(s.hold,0.1f,3.f,0.65f);
    s.decay=Limit(s.decay,0.3f,5.f,1.5f); s.spin=Limit(s.spin,-6.f,6.f,1.6f);
    s.particles=std::clamp(s.particles,100,6000);
    for(float& t:s.tune)t=Limit(t,0.f,1.f,0.5f);
    for (Color* c : {&s.primary,&s.secondary}) {
        c->r=Limit(c->r,0.f,1.f,0.3f); c->g=Limit(c->g,0.f,1.f,0.7f); c->b=Limit(c->b,0.f,1.f,1.f);
    }
}
inline Vec3 Drift(Mode mode, Vec3 start, Vec3 center, Vec3 noise, float age, const Style& s) {
    const float drag=(1.f-std::exp(-age*1.7f))/1.7f;
    Vec3 p=start+Vec3{noise.x,noise.y,0}*(s.spread*drag);
    p.z+=s.lift*(age*0.35f+age*age*0.12f);
    const float turbulence=std::sin(age*3.f+noise.z*6.f)*age*0.09f;
    p.x+=turbulence; p.y+=std::cos(age*2.1f+noise.x*5.f)*age*0.08f;
    if (mode==Mode::Vortex) {
        Vec3 d=p-center; const float a=age*s.spin;
        p.x=center.x+std::cos(a)*d.x-std::sin(a)*d.y;
        p.y=center.y+std::sin(a)*d.x+std::cos(a)*d.y;
    } else if (mode==Mode::Nova) {
        p=start+(start-center+noise*0.25f)*(age*1.4f*s.spread);
    } else if (mode==Mode::Embers) {
        p.z+=age*0.8f; p.x+=std::sin(age*6.f+noise.z*8.f)*0.15f*age;
    }
    return p;
}
inline float RiftDistance(Vec3 point,Vec3 center) {return point.z-center.z+.35f*(point.x-center.x);}
struct CutPolygon {std::array<Vec3,4> points{};size_t count=0;};
inline CutPolygon ClipRift(const std::array<Vec3,3>& points,Vec3 center,float side) {
    CutPolygon result;
    for(size_t i=0;i<3;++i) {
        const auto a=points[i],b=points[(i+1)%3];
        const float da=RiftDistance(a,center)*side,db=RiftDistance(b,center)*side;
        if(da>=0)result.points[result.count++]=a;
        if((da<0&&db>0)||(da>0&&db<0))result.points[result.count++]=a+(b-a)*(da/(da-db));
    }
    return result;
}
inline Vec3 RiftPoint(Vec3 point,Vec3 center,float age,const Style& s,float side) {
    // Leave the planted half at rest. Moving its feet down froze the whole cut.
    if(side<0)return point;
    const float t=Smooth((age-.18f)/1.5f),drift=Saturate((age-.18f)/3.2f);
    const auto normal=Normalize({.35f,0,1});
    const auto offset=normal*(t*(.3f+.3f*s.spread)+drift*.3f)+Vec3{t*.3f+drift*.15f,0,t*t*.2f};
    return center+Rotate(point-center,{0,1,0},side*t*.3f)+offset;
}
inline Vec3 PressPoint(Vec3 point,Vec3 low,float age) {
    const float squash=Smooth((age-.35f)/.24f);
    return {low.x+(point.x-low.x)*(1.f+squash*.35f),low.y+(point.y-low.y)*(1.f+squash*.35f),low.z+.012f+(point.z-low.z)*(1.f-squash*.995f)};
}
inline Vec3 FragmentCenter(Vec3 start,Vec3 center,Vec3 noise,float age,const Style& s) {
    const Vec3 direction=Normalize(start-center+noise*0.35f);
    const float travel=(1.f-std::exp(-age*0.65f))/0.65f;
    const Vec3 velocity=direction*(s.spread*(1.8f+noise.z*0.5f))+Vec3{0,0,s.lift*0.45f};
    return start+velocity*travel-Vec3{0,0,age*age*0.32f};
}
inline Vec3 SoulPoint(Vec3 start,Vec3 center,float age,const Style& s) {
    const float rise=s.lift*(age*0.35f+age*age*0.16f);
    const Vec3 offset{std::sin(age*0.9f)*s.spread*0.13f,(std::cos(age*0.7f)-1.f)*s.spread*0.13f,rise};
    return center+Rotate(start-center,{0,0,1},age*s.spin*0.12f)+offset;
}
inline Vec3 CinemaPoint(Variation variation,Vec3 point,Vec3 center,float age,const Style& s) {
    if(variation==Variation::Soul)return SoulPoint(point,center,age,s);
    if(variation==Variation::Rift) {
        return RiftPoint(point,center,age,s,RiftDistance(point,center)>=0?1.f:-1.f);
    }
    return point;
}
}
