#pragma once
#include "Config.h"
#include "FxCut.h"
#include "FxMorph.h"

template<class Check> void RunVariationChecks(Check check) {
    using namespace ak;
    Config config;
    const Vec3 start{1.1f,-0.8f,1.4f},center{0,0,0.7f};
    config.variation=1;config.Clamp();
    check(config.variation==0,"Retired black hole cannot be selected from a saved INI");
    const auto& fragments=config.variationStyles[1];
    const auto right=FragmentCenter({1,0,0},center,{0,0,0},0.8f,fragments);
    const auto left=FragmentCenter({-1,0,0},center,{0,0,0},0.8f,fragments);
    check(right.x>1.f&&left.x<-1.f,"Triangles fly outward in different directions");
    const auto& soul=config.variationStyles[2];
    const Vec3 a{1,0,1},b{-1,0,2};
    for(int i=0;i<=100;++i) {
        const float age=soul.duration*i/100.f;
        const auto first=SoulPoint(a,center,age,soul),second=SoulPoint(b,center,age,soul);
        check(Finite(first)&&Finite(second)&&std::abs(Length(first-second)-Length(a-b))<0.00001f,"Soul retains the model's shape throughout ascent");
    }
    check(SoulPoint(start,center,2.f,soul).z>start.z+1.f,"Soul rises above the original model");
    FlashFrames frames;
    check(FlashPhase(.9f,1.f,10,frames)==0,"Flash retains the colored body during the hold");
    check(FlashPhase(1.f,1.f,11,frames)==1&&FlashPhase(1.f,1.f,11,frames)==1&&frames.white==1,"Repeated drawing of the same frame does not consume a white frame");
    check(FlashPhase(1.1f,1.f,12,frames)==1&&FlashPhase(1.2f,1.f,13,frames)==2,"White body is visible for exactly two distinct rendered frames");
    const std::array<Vec3,3> triangle={Vec3{-1,0,-1},Vec3{1,0,-1},Vec3{0,0,1}};
    float area=0;
    for(int side:{-1,1}) {
        const auto polygon=ClipRift(triangle,{},float(side));
        for(size_t i=0;i<polygon.count;++i)check(RiftDistance(polygon.points[i],{})*side>=-.00001f,"Cut vertices remain on their assigned side of the plane");
        for(size_t i=1;i+1<polygon.count;++i)area+=Length(Cross(polygon.points[i]-polygon.points[0],polygon.points[i+1]-polygon.points[0]))*.5f;
        for(int i=0;i<100;++i)check(std::abs(Length(RiftPoint(a,center,i*.03f,config.variationStyles[4],float(side))-RiftPoint(b,center,i*.03f,config.variationStyles[4],float(side)))-Length(a-b))<.00001f,"Each cut piece moves rigidly without stretching its triangles");
    }
    check(std::abs(area-2.f)<.00001f,"Clipping preserves the complete original surface area");
    check(Length(RiftPoint({0,0,0},center,1.f,config.variationStyles[4],-1)-Vec3{})<.00001f,"The planted cut half does not move its feet into the floor and freeze the animation");
    std::vector<CutEdge> boundaries;
    const auto addLoop=[&](std::initializer_list<Vec3> input) {
        std::vector<Vec3> loop(input);for(auto& p:loop)p.z=-p.x*.35f;
        for(size_t i=0;i<loop.size();++i)boundaries.push_back({loop[i],loop[(i+1)%loop.size()]});
    };
    addLoop({{0,0,0},{2,0,0},{2,1,0},{1,1,0},{1,2,0},{0,2,0}});
    addLoop({{4,0,0},{5,0,0},{5,1,0},{4,1,0}});
    const auto caps=CapCut(boundaries);float capArea=0;bool separate=true;
    for(const auto& cap:caps) {
        capArea+=Length(Cross(cap[1]-cap[0],cap[2]-cap[0]))*.5f;
        bool first=cap[0].x<3;for(auto p:cap)separate&=(p.x<3)==first;
        const auto centroid=(cap[0]+cap[1]+cap[2])*(1.f/3.f);
        separate&=!(centroid.x>1&&centroid.x<2&&centroid.y>1);
    }
    check(separate&&caps.size()==6&&std::abs(capArea-4.f*std::sqrt(1.f+.35f*.35f))<.0001f,"Separate and concave cut contours are closed without bridges or fan spikes");
    Random chooser{12345};Variation previous=Variation::Reserved;std::array<bool,16> seen{};bool valid=true;
    for(int i=0;i<1000;++i){const auto selected=RandomVariation(chooser,previous);valid&=selected!=previous&&selected!=Variation::Reserved&&selected!=Variation::Flash;seen[static_cast<int>(selected)]=true;previous=selected;}
    for(auto variation:ActiveVariations)valid&=seen[static_cast<int>(variation)];
    check(valid,"Random effect reaches all ten active variations without consecutive repeats or the deleted black hole");
    for(int i=0;i<100;++i)check(Finite(PressPoint(start,{0,0,0},i*.03f))&&PressPoint(start,{0,0,0},i*.03f).z>=.012f,"Press flattens above the floor without inversion");
    check(PressPoint(start,{0,0,0},.6f).z<.025f,"Press leaves a flat imprint instead of a flying particle effect");
    {
        const MorphFrame frame{{0,0,.9f},{-.4f,-.3f,0},{.4f,.3f,1.8f},0.f};
        const std::array<Vec3,3> tri={Vec3{.1f,0,1.5f},Vec3{.25f,.1f,1.4f},Vec3{.15f,.2f,1.6f}};
        for(auto v:{Variation::Crystal,Variation::Digital,Variation::Singularity,Variation::Stars,Variation::Ash}) {
            const auto& style=config.variationStyles[static_cast<int>(v)-1];
            bool finite=true,aboveFloor=true;float moved=0;
            for(int i=0;i<=200;++i) {
                const auto p=MorphTriangle(v,tri,7,frame,style.duration*i/200.f,style);
                for(auto q:p.points){finite&=Finite(q);aboveFloor&=q.z>=-1.e-4f;}
                finite&=std::isfinite(p.phase)&&p.alpha<=1.0001f;moved=std::max(moved,Length(p.points[0]-tri[0]));
            }
            check(finite,"Morph variation poses stay finite for the whole life");
            check(aboveFloor,"Morph variation never sinks below the floor");
            check(moved>.05f,"Morph variation visibly moves the model");
            const auto first=MorphTriangle(v,tri,7,frame,0.f,style);
            check(Length(first.points[0]-tri[0])<.02f&&Length(first.points[1]-tri[1])<.02f,"Morph variation starts on the original pose");
        }
        const auto& crystal=config.variationStyles[6];
        const auto grown=MorphTriangle(Variation::Crystal,tri,7,frame,1.f,crystal);
        const float ratio=Length(grown.points[0]-grown.points[1])/Length(tri[0]-tri[1]);
        check(ratio>1.f&&ratio<1.19f,"Crystal facets stay rigid while they grow");
    }
    config.bloom=false;config.streaks=false;config.occlusion=false;
    config.variationGlow[0].strength=2.f;
    const auto legacy=config.RenderConfig(0),other=config.RenderConfig(1);
    check(!legacy.bloom&&!legacy.streaks&&!legacy.occlusion&&other.bloom&&other.streaks&&other.occlusion&&other.bloomStrength==2.f,"New variation glow does not alter the original look");
}
