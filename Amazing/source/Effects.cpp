#include "Effects.h"
#include "Renderer.h"
#include "SampClient.h"
#include "FxCut.h"
#include <plugin.h>
#include <CPed.h>
#include <CPools.h>
#include <CCamera.h>
#include <CWorld.h>
#include <CTimer.h>
#include <CColPoint.h>
#include <RenderWare.h>
#include <algorithm>
#include <unordered_set>

namespace ak {
static Vec3 V(const RwV3d& v) {return {v.x,v.y,v.z};}
static RwV3d R(Vec3 v) {return {v.x,v.y,v.z};}
static Vec3 Position(CPed* ped) {const auto& p=ped->GetPosition();return {p.x,p.y,p.z};}
struct Capture {
    std::vector<MeshTriangle>* output;Vec3 origin;
    size_t atomics{},noGeometry{},noMorph{},badGeometry{},noBuffers{},noFrame{};
    size_t sampled{},badIndices{},badPositions{},badAreas{};
};
static RpAtomic* CaptureAtomic(RpAtomic* atomic,void* user) {
    auto& c=*static_cast<Capture*>(user);
    ++c.atomics;
    auto* geometry=RpAtomicGetGeometry(atomic);if(!geometry) {++c.noGeometry;return atomic;}
    auto* morph=RpGeometryGetMorphTarget(geometry,0);if(!morph) {++c.noMorph;return atomic;}
    const int vertices=RpGeometryGetNumVertices(geometry),count=RpGeometryGetNumTriangles(geometry);
    if(vertices<=0||vertices>100000||count<=0||count>100000) {++c.badGeometry;return atomic;}
    const auto* src=RpMorphTargetGetVertices(morph);const auto* triangles=RpGeometryGetTriangles(geometry);
    if(!src||!triangles) {++c.noBuffers;return atomic;}
    auto* frame=RpAtomicGetFrame(atomic);if(!frame) {++c.noFrame;return atomic;}
    const auto* ltm=RwFrameGetLTM(frame);if(!ltm) {++c.noFrame;return atomic;}
    auto* skin=RpSkinGeometryGetSkin(geometry);
    auto* hierarchy=skin?RpSkinAtomicGetHAnimHierarchy(atomic):nullptr;
    const auto* weights=skin?RpSkinGetVertexBoneWeights(skin):nullptr;
    const auto* indices=skin?RpSkinGetVertexBoneIndices(skin):nullptr;
    const auto* bind=skin?RpSkinGetSkinToBoneMatrices(skin):nullptr;
    const bool skinned=skin&&hierarchy&&hierarchy->pMatrixArray&&weights&&indices&&bind;
    const auto bones=skin?RpSkinGetNumBones(skin):0;
    // Vertices are posed only when a sampled triangle needs them, with the matrix maths inlined: the full
    // pass over every vertex through RwV3dTransformPoints used to cost several milliseconds per death.
    std::vector<Vec3> world(vertices);std::vector<uint8_t> ready(vertices,0);
    const auto transform=[](const RwMatrix* m,const RwV3d& v)->RwV3d {
        return {v.x*m->right.x+v.y*m->up.x+v.z*m->at.x+m->pos.x,
                v.x*m->right.y+v.y*m->up.y+v.z*m->at.y+m->pos.y,
                v.x*m->right.z+v.y*m->up.z+v.z*m->at.z+m->pos.z};
    };
    const bool localSpace=skinned&&(hierarchy->flags&rpHANIMHIERARCHYLOCALSPACEMATRICES);
    const RwMatrix* rootMatrix=nullptr;
    if(localSpace){auto* root=hierarchy->parentFrame;rootMatrix=root?RwFrameGetLTM(root):ltm;}
    const auto vertexAt=[&](int i)->Vec3 {
        if(ready[i])return world[i];
        RwV3d out{};
        if(skinned) {
            const float w[]={weights[i].w0,weights[i].w1,weights[i].w2,weights[i].w3};
            float total=0;
            for(unsigned j=0;j<4;++j) {
                const unsigned bone=(indices[i]>>(j*8))&255;
                if(w[j]<=0||bone>=bones||bone>=static_cast<unsigned>(hierarchy->numNodes)) continue;
                const RwV3d posed=transform(&hierarchy->pMatrixArray[bone],transform(&bind[bone],src[i]));
                out.x+=posed.x*w[j];out.y+=posed.y*w[j];out.z+=posed.z*w[j];total+=w[j];
            }
            if(total<0.5f) out=transform(ltm,src[i]);
            else if(localSpace) out=transform(rootMatrix,out);
        } else out=transform(ltm,src[i]);
        ready[i]=1;world[i]=V(out);return world[i];
    };
    // Bound snapshot cost on custom DL skins. Sampling spans each atomic.
    const int step=std::max(1,(count+2499)/2500);
    for(int i=0;i<count && c.output->size()<6000;i+=step) {
        ++c.sampled;
        const auto& t=triangles[i];
        if(t.vertIndex[0]>=vertices||t.vertIndex[1]>=vertices||t.vertIndex[2]>=vertices) {++c.badIndices;continue;}
        MeshTriangle triangle{};bool valid=true;
        for(int j=0;j<3;++j) {
            triangle.points[j]=vertexAt(t.vertIndex[j]);
            if(!Finite(triangle.points[j])||Length(triangle.points[j]-c.origin)>12.f) valid=false;
        }
        if(!valid) {++c.badPositions;continue;}
        triangle.area=Length(Cross(triangle.points[1]-triangle.points[0],triangle.points[2]-triangle.points[0]))*0.5f;
        if(triangle.area<1.e-7f||triangle.area>40.f) {++c.badAreas;continue;}
        auto* material=t.matIndex<geometry->matList.numMaterials?RpGeometryGetMaterial(geometry,t.matIndex):nullptr;
        if(material) {const auto* color=RpMaterialGetColor(material);triangle.color={color->red/255.f,color->green/255.f,color->blue/255.f};}
        c.output->push_back(triangle);
    }
    return atomic;
}
size_t Effects::ParticleCount() const {size_t n=0;for(const auto& e:effects_)n+=e.variation==Variation::Fragments?e.mesh.size():e.particles.size();return n;}
static unsigned collisionQueries;
static bool TraceWorldReal(Vec3 from,Vec3 to,CollisionHit& hit) {
    if(!Finite(from)||!Finite(to)||Length(to-from)<0.00001f)return false;
    CColPoint point{};CEntity* entity=nullptr;
    ++collisionQueries;
    if(!CWorld::ProcessLineOfSight({from.x,from.y,from.z},{to.x,to.y,to.z},point,entity,true,true,false,true,true,false,false,false))return false;
    hit={{point.m_vecPoint.x,point.m_vecPoint.y,point.m_vecPoint.z},{point.m_vecNormal.x,point.m_vecNormal.y,point.m_vecNormal.z}};
    return Finite(hit.point)&&Finite(hit.normal);
}
static const WorldEnv* currentEnv=nullptr;
static bool TraceEnv(const WorldEnv& env,Vec3 from,Vec3 to,CollisionHit& hit) {
    if(!Finite(from)||!Finite(to))return false;
    if(to.z<env.floor&&from.z>=env.floor-0.0001f&&from.z>to.z) {
        const float t=(from.z-env.floor)/(from.z-to.z);hit={from+(to-from)*t,{0,0,1}};return true;
    }
    if(to.z>env.ceiling&&from.z<=env.ceiling&&to.z>from.z) {
        const float t=(env.ceiling-from.z)/(to.z-from.z);hit={from+(to-from)*t,{0,0,-1}};return true;
    }
    const Vec3 d=to-env.center;
    const float dist=std::sqrt(d.x*d.x+d.y*d.y);
    if(dist>0.01f) {
        float angle=std::atan2(d.y,d.x);if(angle<0)angle+=2.f*Pi;
        const float f=angle/(2.f*Pi)*16.f;const int i0=static_cast<int>(f)%16,i1=(i0+1)%16;const float w=f-std::floor(f);
        const float limit=env.wall[i0]*(1.f-w)+env.wall[i1]*w;
        if(dist>limit) {
            const Vec3 df=from-env.center;const float fromDist=std::sqrt(df.x*df.x+df.y*df.y);
            if(fromDist<=limit) {
                const float t=Saturate((limit-fromDist)/std::max(dist-fromDist,1.e-4f));
                hit={from+(to-from)*t,Normalize({-d.x,-d.y,0})};return true;
            }
        }
    }
    return false;
}
static bool TraceWorld(Vec3 from,Vec3 to,CollisionHit& hit) {
    return currentEnv&&currentEnv->valid?TraceEnv(*currentEnv,from,to,hit):TraceWorldReal(from,to,hit);
}
static WorldEnv MeasureEnv(Vec3 center,float lowestZ) {
    WorldEnv env;env.center=center;env.valid=true;
    CollisionHit hit{};
    if(TraceWorldReal({center.x,center.y,center.z+0.3f},{center.x,center.y,center.z-3.f},hit))env.floor=hit.point.z;
    else env.floor=lowestZ-0.02f;
    if(TraceWorldReal(center,center+Vec3{0,0,8.f},hit))env.ceiling=hit.point.z-0.05f;
    for(int k=0;k<16;++k) {
        const float angle=k*2.f*Pi/16.f;
        const Vec3 end=center+Vec3{std::cos(angle)*10.f,std::sin(angle)*10.f,0};
        env.wall[k]=TraceWorldReal(center,end,hit)?std::max(0.3f,Length(hit.point-center)-0.1f):1.e9f;
    }
    return env;
}
static float SoulAge(const Effect& e) {return e.poseAge;}
static Vec3 RingTarget(const Effect& e,size_t index,float age) {
    const float angle=index*(2.f*Pi/64.f);
    const float radius=0.15f+age*1.6f;
    return e.center+Vec3{0,0,-0.7f}+Vec3{std::cos(angle)*radius,std::sin(angle)*radius,0};
}
static Vec3 ParticleTarget(const Effect& e,const Particle& p,float effectAge) {
    const float age=std::max(0.f,effectAge-p.birth);const auto& s=e.style;
    if(e.variation==Variation::Soul) {
        auto position=SoulPoint(p.start,e.center,SoulAge(e),s);
        position.z-=p.seed*s.spread*0.7f*Smooth(SoulAge(e));return position;
    }
    return Drift(e.mode,p.start,e.center,p.noise,age,s);
}
static std::array<Vec3,3> TrianglePose(const Effect& e,size_t index,float effectAge) {
    const auto& t=e.mesh[index];const auto& s=e.style;
    Random random{static_cast<uint32_t>(index+1)*747796405u};
    const float seed=random.Unit();const Vec3 noise{random.Signed(),random.Signed(),random.Signed()};
    const Vec3 center=(t.points[0]+t.points[1]+t.points[2])*(1.f/3.f);
    const bool fragments=e.variation==Variation::Fragments;
    const float age=std::max(0.f,effectAge-seed*s.dissolve*(fragments?0.55f:1.f));
    const auto moved=fragments?FragmentCenter(center,e.center,noise,age,s):Drift(Mode::Dust,center,e.center,noise,age,s);
    const float life=Saturate(effectAge/s.duration);
    const float scale=fragments?(1.f+(std::clamp(s.size/0.025f,0.2f,4.f)-1.f)*Smooth(age/0.25f))*(1.f-Smooth((life-0.72f)/0.28f)):
        1.f-Smooth((life-0.4f)/0.6f);
    std::array<Vec3,3> points;
    for(int j=0;j<3;++j)points[j]=moved+Rotate(t.points[j]-center,Normalize(noise),age*s.spin*(fragments?0.7f+seed:1.f))*scale;
    return points;
}
static Vec3 CinemaVertex(const Effect& e,const MeshTriangle& triangle,int vertex,float age) {
    if(e.variation!=Variation::Rift)return CinemaPoint(e.variation,triangle.points[vertex],e.center,age,e.style);
    return RiftPoint(triangle.points[vertex],e.center,age,e.style,triangle.piece>0?1.f:-1.f);
}
static bool UsesBodyProbe(Variation v) {return v==Variation::Rift||UsesMorph(v);}
static MorphPose MorphFor(const Effect& e,size_t index,float age) {
    return MorphTriangle(e.variation,e.mesh[index].points,static_cast<uint32_t>(index),MorphFrame{e.center,e.low,e.high,e.low.z},age,e.style);
}
static void CutModel(Effect& e) {
    std::vector<MeshTriangle> pieces;pieces.reserve(e.mesh.size()+256);
    std::vector<CutEdge> rim;
    for(const auto& triangle:e.mesh) {
        for(int side:{-1,1}) {
            const auto polygon=ClipRift(triangle.points,e.center,float(side));
            for(size_t i=1;i+1<polygon.count;++i) {
                auto cut=triangle;cut.points={polygon.points[0],polygon.points[i],polygon.points[i+1]};cut.piece=side;pieces.push_back(cut);
            }
        }
        std::vector<Vec3> intersections;
        for(int j=0;j<3;++j) {
            const auto a=triangle.points[j],b=triangle.points[(j+1)%3];
            const float da=RiftDistance(a,e.center),db=RiftDistance(b,e.center);
            if((da<0&&db>0)||(da>0&&db<0))intersections.push_back(a+(b-a)*(da/(da-db)));
            else if(std::abs(da)<1.e-6f)intersections.push_back(a);
        }
        if(intersections.size()==2&&Length(intersections[0]-intersections[1])>1.e-5f)rim.push_back({intersections[0],intersections[1]});
    }
    for(const auto& cap:CapCut(rim))for(int side:{-1,1})pieces.push_back({cap,0,e.style.secondary,side*2});
    e.mesh=std::move(pieces);
}
static void TickTriangle(Effect& e,size_t index,float dt) {
    auto& triangle=e.triangles[index];auto& motion=triangle.motion;
    if(motion.contactAge>=0) {
        const auto previous=motion.position;
        StepCollision(motion,motion.position,{0,0,0},dt,e.age,0.008f,TraceWorld);
        const auto shift=motion.position-previous;
        if(Length(shift)>0.00001f) {
            CollisionHit hit{};bool blocked=false;
            for(auto point:triangle.points)if(TraceWorld(point,point+shift,hit)){blocked=true;break;}
            if(blocked){motion.position=previous;motion.floor=false;motion.velocity={};}
            else for(auto& point:triangle.points)point+=shift;
        }
        return;
    }
    const auto desired=TrianglePose(e,index,e.age);
    const auto desiredCenter=(desired[0]+desired[1]+desired[2])*(1.f/3.f);
    float fraction=2.f;CollisionHit contact{};
    for(int j=0;j<4;++j) {
        const auto from=j<3?triangle.points[j]:motion.position,to=j<3?desired[j]:desiredCenter;
        const auto delta=to-from;const float distance=Length(delta);
        CollisionHit hit{};
        if(distance>0.00001f&&TraceWorld(from,to+delta*(0.008f/distance),hit)) {
            const float candidate=std::clamp(Length(hit.point-from)/distance,0.f,1.f);
            if(candidate<fraction){fraction=candidate;contact=hit;}
        }
    }
    if(fraction>1.f) {triangle.points=desired;motion.position=(desired[0]+desired[1]+desired[2])*(1.f/3.f);return;}
    const auto previous=motion.position;
    Random random{static_cast<uint32_t>(index+1)*747796405u};
    const Vec3 noise{random.Signed(),random.Signed(),random.Signed()};
    Contact(motion,contact,(desiredCenter-previous)*(1.f/dt),noise,0.008f,e.age);
    for(int j=0;j<3;++j)triangle.points[j]=triangle.points[j]+(desired[j]-triangle.points[j])*fraction+motion.normal*0.008f;
    motion.position=(triangle.points[0]+triangle.points[1]+triangle.points[2])*(1.f/3.f);
}
static bool UsesBodyPose(Variation v) {return v==Variation::Soul||UsesBodyProbe(v);}
static Vec3 SamplePoint(const Effect& e,size_t index,float age) {
    const auto& triangle=e.mesh[index];
    if(e.variation==Variation::Rift)return CinemaVertex(e,triangle,0,age);
    if(UsesMorph(e.variation))return MorphFor(e,index,age).points[0];
    return SoulPoint(triangle.points[0],e.center,age,e.style);
}
static float PieceCut(const Effect& e,size_t i) {
    return i<e.pieceSample.size()&&e.pieceSample[i]<e.sampleCut.size()?e.sampleCut[e.pieceSample[i]]:-1.f;
}
static float PieceAge(const Effect& e,size_t i) {const float cut=PieceCut(e,i);return cut>=0?std::min(e.age,cut):e.age;}
static float PieceFade(const Effect& e,size_t i) {const float cut=PieceCut(e,i);return cut>=0&&e.age>=cut?ContactFade(e.age-cut):1.f;}
static void StepBodyProbes(Effect& e) {
    if(e.samples.empty())return;
    constexpr float step=0.12f,lookahead=0.9f;
    const float horizon=std::min(e.style.duration,e.age+lookahead);
    int budget=24;
    while(budget>0&&e.probeStep*step<horizon) {
        const float t0=e.probeStep*step,t1=t0+step;
        while(e.probeSample<e.samples.size()&&budget>0) {
            const size_t k=e.probeSample++;
            if(e.sampleCut[k]>=0)continue;
            --budget;
            CollisionHit hit{};
            if(TraceWorld(SamplePoint(e,e.samples[k],t0),SamplePoint(e,e.samples[k],t1),hit))e.sampleCut[k]=std::max(t0+step*0.5f,e.age);
        }
        if(e.probeSample>=e.samples.size()){e.probeSample=0;++e.probeStep;}
    }
}
bool Effects::Spawn(CPed* ped,uint16_t id,const Config& config,bool preview) {
    if(!samp::Client::ValidPed(ped)||!ped->m_pRwClump) return false;
    const auto position=Position(ped);if(!Finite(position)) return false;
    if(auto* local=FindPlayerPed()) if(Length(position-Position(local))>config.maxDistance) return false;
    // Never replace the local model, including when previewing a preset.
    if(!preview&&ped==FindPlayerPed()) return false;
    Effect e{};Random random{sequence_+=0x9e3779b9};
    e.variation=config.randomEffect&&!preview?RandomVariation(random,lastVariation_):static_cast<Variation>(config.variation);
    const int selected=config.randomMode&&e.variation==Variation::Aether?static_cast<int>(random.Next()%static_cast<unsigned>(Mode::Count)):config.mode;
    e.mode=static_cast<Mode>(selected);
    e.style=e.variation==Variation::Aether?config.styles[selected]:config.variationStyles[static_cast<int>(e.variation)-1];
    e.center=position+Vec3{0,0,0.65f};
    if(preview) e.center+=Vec3{1.8f,0,0.3f};
    Capture capture{&e.mesh,position};RpClumpForAllAtomics(ped->m_pRwClump,CaptureAtomic,&capture);
    if(e.mesh.empty()) {
        Log("Cannot capture posed mesh for player %u: atomics=%zu noGeometry=%zu noMorph=%zu badGeometry=%zu noBuffers=%zu noFrame=%zu sampled=%zu badIndices=%zu badPositions=%zu badAreas=%zu",id,capture.atomics,capture.noGeometry,capture.noMorph,capture.badGeometry,capture.noBuffers,capture.noFrame,capture.sampled,capture.badIndices,capture.badPositions,capture.badAreas);
        return false;
    }
    const Vec3 shift=preview?Vec3{1.8f,0,0.3f}:Vec3{};
    for(auto& t:e.mesh)for(auto& p:t.points)p+=shift;
    if(e.variation==Variation::Fragments&&e.mesh.size()>static_cast<size_t>(e.style.particles)) {
        std::vector<MeshTriangle> selectedMesh;selectedMesh.reserve(e.style.particles);
        for(int i=0;i<e.style.particles;++i)selectedMesh.push_back(e.mesh[static_cast<size_t>(i)*e.mesh.size()/e.style.particles]);
        e.mesh=std::move(selectedMesh);
    }
    std::vector<float> cumulative;float area=0;
    for(const auto& t:e.mesh) {area+=t.area;cumulative.push_back(area);}
    {
        Vec3 low=e.mesh.front().points[0],high=low;
        for(const auto& triangle:e.mesh)for(auto p:triangle.points){low.x=std::min(low.x,p.x);low.y=std::min(low.y,p.y);low.z=std::min(low.z,p.z);high.x=std::max(high.x,p.x);high.y=std::max(high.y,p.y);high.z=std::max(high.z,p.z);}
        if(e.variation==Variation::Rift||e.variation==Variation::Press||UsesMorph(e.variation))
            e.center={(low.x+high.x)*.5f,(low.y+high.y)*.5f,low.z+(high.z-low.z)*.48f};
        e.low=low;e.high=high;
        if(e.variation==Variation::Singularity)e.center.z=low.z+(high.z-low.z)*Saturate(e.style.tune[0]);
        if(e.variation==Variation::Press) {
            CollisionHit ground{};
            if(TraceWorld({e.center.x,e.center.y,low.z+.25f},{e.center.x,e.center.y,low.z-2.f},ground))e.low.z=ground.point.z;
            e.low.x=e.center.x;e.low.y=e.center.y;
        }
        if(UsesMorph(e.variation)) {
            CollisionHit ground{};
            if(TraceWorld({e.center.x,e.center.y,low.z+.25f},{e.center.x,e.center.y,low.z-2.f},ground))e.low.z=ground.point.z;
        }
    }
    if(e.variation==Variation::Rift)CutModel(e);
    e.env=MeasureEnv(e.center,e.low.z);
    if(UsesBodyPose(e.variation)) {
        const size_t n=std::min<size_t>(96,e.mesh.size());
        for(size_t i=0;i<n;++i)e.samples.push_back(static_cast<uint32_t>(i*e.mesh.size()/n));
        e.sampleCut.assign(n,-1.f);
        // Every triangle follows its nearest sample, so a hit only removes that neighbourhood.
        std::vector<Vec3> sampleCentres(n);
        for(size_t k=0;k<n;++k)sampleCentres[k]=Centroid(e.mesh[e.samples[k]].points);
        e.pieceSample.resize(e.mesh.size());
        for(size_t i=0;i<e.mesh.size();++i) {
            const Vec3 c=Centroid(e.mesh[i].points);size_t best=0;float bestDistance=1.e30f;
            for(size_t k=0;k<n;++k){const Vec3 d=c-sampleCentres[k];const float distance=Dot(d,d);if(distance<bestDistance){bestDistance=distance;best=k;}}
            e.pieceSample[i]=static_cast<uint16_t>(best);
        }
    }
    const auto count=(e.variation==Variation::Aether||e.variation==Variation::Soul)?std::min<size_t>(e.style.particles,24000):size_t{0};
    e.particles.reserve(count);
    for(size_t i=0;i<count;++i) {
        const float sample=random.Unit()*area;
        const size_t index=std::min<size_t>(std::lower_bound(cumulative.begin(),cumulative.end(),sample)-cumulative.begin(),e.mesh.size()-1);
        const auto& t=e.mesh[index];Particle p{};
        p.start=SurfaceSample(t.points[0],t.points[1],t.points[2],random.Unit(),random.Unit());
        p.noise={random.Signed(),random.Signed(),random.Signed()};p.seed=random.Unit();
        p.birth=p.seed*e.style.dissolve;p.color=Mix(e.style.primary,e.style.secondary,random.Unit());p.motion.position=p.start;p.motion.path.Reset({p.start});e.particles.push_back(p);
    }
    if(e.variation==Variation::Soul) {
    } else if(e.variation==Variation::Fragments||(e.variation==Variation::Aether&&e.mode==Mode::Prism)) {
        e.triangles.resize(e.mesh.size());
        for(size_t i=0;i<e.mesh.size();++i){e.triangles[i].points=e.mesh[i].points;e.triangles[i].path.Reset(e.mesh[i].points);e.triangles[i].motion.position=(e.mesh[i].points[0]+e.mesh[i].points[1]+e.mesh[i].points[2])*(1.f/3.f);}
    }
    if(e.style.light>0.002f&&e.variation==Variation::Aether) {
        e.ring.resize(64);
        for(size_t i=0;i<e.ring.size();++i){e.ring[i].position=RingTarget(e,i,0);e.ring[i].path.Reset({e.ring[i].position});}
    }
    const auto budget=e.variation==Variation::Fragments?e.mesh.size():count;
    while(!effects_.empty() && (effects_.size()>=static_cast<size_t>(config.maxEffects)||ParticleCount()+budget>24000)) effects_.erase(effects_.begin());
    if(!preview)lastVariation_=e.variation;
    effects_.push_back(std::move(e));return true;
}
void Effects::Clear() {effects_.clear();}
void Effects::Tick(float dt) {
    for(auto& e:effects_) {
        e.age+=dt;
        e.poseAge=e.age;e.soulContactAge=-1.f;
    }
    if(effects_.empty())return;
    collisionQueries=0;
    static LARGE_INTEGER frequency{};
    if(!frequency.QuadPart)QueryPerformanceFrequency(&frequency);
    LARGE_INTEGER begin{};QueryPerformanceCounter(&begin);
    // Native queries stay bounded; render paths consume checked segments every frame.
    const auto canWork=[&]{LARGE_INTEGER now{};QueryPerformanceCounter(&now);return collisionQueries+6<=2048&&double(now.QuadPart-begin.QuadPart)/frequency.QuadPart<.0015;};
    if(dt>0&&!effects_.empty())for(size_t offset=0;offset<effects_.size()&&canWork();++offset) {
        auto& e=effects_[(simulationCursor_+offset)%effects_.size()];
        currentEnv=&e.env;
        const size_t total=e.particles.size()+e.triangles.size()+e.ring.size();
        for(size_t visited=0;visited<total&&canWork();++visited) {
            size_t index=NextCollisionWork(e.workCursor,total);
            if(index<e.particles.size()) {
                auto& p=e.particles[index];if(e.age<p.birth||ContactFade(p.motion.contactAge)<=0||!p.motion.path.CanPush())continue;
                const float elapsed=e.age-std::max(p.motion.checkedAge,p.birth);
                StepCollision(p.motion,ParticleTarget(e,p,e.age),p.noise,elapsed,e.age,std::max(.006f,e.style.size),TraceWorld);
                p.motion.path.Push({p.motion.position},elapsed);
                p.motion.checkedAge=e.age;continue;
            }
            index-=e.particles.size();
            if(index<e.triangles.size()) {
                auto& triangle=e.triangles[index];auto& motion=triangle.motion;
                if(!triangle.path.CanPush()||ContactFade(motion.contactAge)<=0)continue;
                const float elapsed=e.age-motion.checkedAge;
                TickTriangle(e,index,elapsed);triangle.path.Push(triangle.points,elapsed);
                motion.checkedAge=e.age;continue;
            }
            index-=e.triangles.size();
            if(index<e.ring.size()) {
                auto& motion=e.ring[index];
                if(!motion.path.CanPush())continue;
                if(ContactFade(motion.contactAge)>0&&e.age<1.6f&&Pulse(e.age,e.style.attack,e.style.hold,e.style.decay)*e.style.light>.002f)
                    StepCollision(motion,RingTarget(e,index,e.age),{0,0,0},e.age-motion.checkedAge,e.age,std::max(.006f,e.style.size),TraceWorld);
                motion.path.Push({motion.position},e.age-motion.checkedAge);
                motion.checkedAge=e.age;continue;
            }
        }
    }
    currentEnv=nullptr;
    if(!effects_.empty())simulationCursor_=(simulationCursor_+1)%effects_.size();
    for(auto& e:effects_)if(dt>0&&UsesBodyPose(e.variation))StepBodyProbes(e);
    for(auto& e:effects_) {
        for(auto& p:e.particles)if(e.age>=p.birth)p.motion.path.Advance(std::min(dt,e.age-p.birth));
        for(auto& triangle:e.triangles)triangle.path.Advance(dt);
        for(auto& point:e.ring)point.path.Advance(dt);
    }
    effects_.erase(std::remove_if(effects_.begin(),effects_.end(),[](const Effect& e){return e.age>=std::max(e.style.duration,e.style.attack+e.style.hold+e.style.decay);}),effects_.end());
}
static float RenderFade(const Effect& e,const CollisionMotion& motion) {return ContactFade(motion.contactAge<0?-1.f:e.age-motion.poseAge);}
static void Box(Renderer& r,Vec3 low,Vec3 high,Color color,float alpha) {
    const Vec3 p[]={{low.x,low.y,low.z},{high.x,low.y,low.z},{high.x,high.y,low.z},{low.x,high.y,low.z},
        {low.x,low.y,high.z},{high.x,low.y,high.z},{high.x,high.y,high.z},{low.x,high.y,high.z}};
    const int faces[][4]={{0,1,2,3},{4,5,6,7},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}};
    for(int i=0;i<6;++i){const auto& f=faces[i];const auto shade=Mix(color,{0,0,0},i*.09f);r.Surface({p[f[0]],p[f[1]],p[f[2]]},shade,alpha);r.Surface({p[f[0]],p[f[2]],p[f[3]]},shade,alpha);}
}
static void DrawCube(Renderer& r,Vec3 center,float half,Color color,float alpha) {
    Box(r,center-Vec3{half,half,half},center+Vec3{half,half,half},color,alpha);
}
static float Hash01(uint32_t x) {
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;
    return (x&0xFFFFFFu)*(1.f/16777216.f);
}
static void Ring(Renderer& r,Vec3 center,float radius,float width,Color color,float alpha,int segments=40) {
    // A flat band on the ground, drawn with the glowing-edge shader.
    for(int i=0;i<segments;++i) {
        const float a0=i*2.f*Pi/segments,a1=(i+1)*2.f*Pi/segments;
        const Vec3 i0=center+Vec3{std::cos(a0)*(radius-width),std::sin(a0)*(radius-width),0},o0=center+Vec3{std::cos(a0)*(radius+width),std::sin(a0)*(radius+width),0};
        const Vec3 i1=center+Vec3{std::cos(a1)*(radius-width),std::sin(a1)*(radius-width),0},o1=center+Vec3{std::cos(a1)*(radius+width),std::sin(a1)*(radius+width),0};
        r.Triangle({i0,o0,o1},color,alpha);r.Triangle({i0,o1,i1},color,alpha);
    }
}
static void DrawMorph(Renderer& r,Effect& e) {
    const auto& s=e.style;
    const bool singularity=e.variation==Variation::Singularity;
    const float fade=MorphEnd(e.age,s.duration,singularity?0.92f:0.62f);
    const Vec3 sun=Normalize({0.4f,0.3f,0.85f});
    const MorphFrame frame{e.center,e.low,e.high,e.low.z};
    const float t0=Tune(s,0),t1=Tune(s,1),t2=Tune(s,2);
    Vec3 lightCenter=e.center;float light=Pulse(e.age,s.attack,s.hold,s.decay)*s.light*0.5f*fade;
    static std::unordered_set<uint64_t> drawnCells;drawnCells.clear();
    const size_t starStep=1+static_cast<size_t>((1.f-t0)*7.f);
    const float heat=Smooth(e.age/std::max(0.3f,s.dissolve*1.1f));
    for(size_t i=0;i<e.mesh.size();++i) {
        // Each piece fades on its own when it would meet the world; the rest of the effect carries on.
        const auto m=MorphFor(e,i,PieceAge(e,i));
        const float alpha=fade*PieceFade(e,i)*m.alpha;if(alpha<=0.002f)continue;
        const auto& base=e.mesh[i].color;
        const float shade=0.65f+0.35f*std::abs(Dot(Normalize(Cross(m.points[1]-m.points[0],m.points[2]-m.points[0])),sun));
        switch(e.variation) {
        case Variation::Crystal: {
            Color color=Mix(Mix(base,Mix(s.primary,s.secondary,m.tint),m.phase*0.9f),{1,1,1},0.4f*t2*m.phase*shade);
            r.Surface(m.points,Mix({0,0,0},color,shade),alpha);break;
        }
        case Variation::Digital: {
            if(m.phase<0.5f){r.Surface(m.points,base,alpha);break;}
            if(m.size<=0.01f||!drawnCells.insert(m.cell).second)break;
            Color cube=Mix(base,m.tint>0.5f?s.secondary:s.primary,Saturate(0.25f+0.75f*t2*(0.3f+m.aux)));
            DrawCube(r,m.anchor,DigitalGrid(s)*0.47f*m.size,cube,alpha);break;
        }
        case Variation::Singularity: {
            r.Surface(m.points,Mix(base,Mix(s.primary,s.secondary,m.phase),std::min(1.f,m.phase*2.f)),alpha);
            // Bright threads of matter streaming into the centre.
            if(i%9==0&&m.phase>0.12f&&m.phase<0.97f)
                r.Billboard(Centroid(m.points),0.03f,Mix(s.secondary,{1,1,1},0.5f),alpha*Saturate(m.phase*3.f)*(1.f-m.phase)*1.6f);
            break;
        }
        case Variation::Stars: {
            const Color edge=Mix(s.primary,s.secondary,m.tint);
            r.Surface(m.points,base,alpha*(1.f-Smooth(e.age/std::max(0.3f,s.dissolve))));
            r.Triangle(m.points,edge,alpha*(0.25f+1.1f*t1)*(1.f-0.55f*m.phase));
            if(i%starStep==0) {
                const float twinkle=0.65f+0.35f*std::sin(e.age*(4.f+m.tint*6.f)+m.tint*40.f)*(0.3f+t2*1.4f);
                const auto c=Centroid(m.points);
                r.Billboard(c,0.035f*(0.6f+m.tint)*twinkle,Mix(s.secondary,{1,1,1},0.5f),alpha*(0.35f+0.65f*m.phase));
                if(m.phase>0.25f)r.Billboard(c,0.012f,{1,1,1},alpha*twinkle*0.5f,9.f,0.f);
            }
            break;
        }
        default: {
            // Charred statue: dark soot, lit from above, with a slow glow rising in its cracks.
            const Color soot=Mix({0.17f,0.15f,0.14f},{0.05f,0.045f,0.045f},m.tint*0.7f);
            Color body=Mix(base,soot,m.phase);body=Mix({0,0,0},body,0.55f+0.6f*shade);
            const float crack=Saturate((m.tint-0.5f)*2.4f)*(0.55f+0.45f*std::sin(e.age*3.f+m.tint*37.f));
            const float glow=heat*crack*t2;
            const Color ember=Mix(s.secondary,{1.f,0.85f,0.45f},0.35f*crack);
            body=Mix(body,ember,Saturate(glow*0.8f+m.aux*t2*1.6f));
            r.Surface(m.points,body,alpha);
            if(m.blown<=0.f&&glow>0.02f)r.Triangle(m.points,ember,alpha*glow*0.55f);
            if(m.blown>0.f&&m.points[0].z>e.low.z+0.05f&&i%2==0) {
                // Flakes of ash trail behind each released fragment.
                const auto c=Centroid(m.points);
                r.Billboard(c,0.022f*(1.f-Smooth(m.blown/1.2f)),Mix(soot,s.secondary,m.aux*t2),alpha*0.45f);
            }
        }
        }
    }
    if(e.variation==Variation::Digital) {
        // A slim scanner ring that hugs the body as it climbs.
        const float scan=DigitalScanHeight(frame,e.age,s);
        const float live=1.f-Smooth((e.age-s.dissolve)/0.25f);
        if(live>0.01f) {
            const float a=(e.high.x-e.low.x)*0.5f+0.10f,b=(e.high.y-e.low.y)*0.5f+0.10f;
            const Vec3 hub{e.center.x,e.center.y,scan};
            constexpr int segments=36;
            for(int k=0;k<segments;++k) {
                const float a0=k*2.f*Pi/segments,a1=(k+1)*2.f*Pi/segments;
                const Vec3 p0=hub+Vec3{std::cos(a0)*a,std::sin(a0)*b,0},p1=hub+Vec3{std::cos(a1)*a,std::sin(a1)*b,0};
                const Vec3 q0=hub+Vec3{std::cos(a0)*(a+0.035f),std::sin(a0)*(b+0.035f),0},q1=hub+Vec3{std::cos(a1)*(a+0.035f),std::sin(a1)*(b+0.035f),0};
                r.Triangle({p0,q0,q1},s.secondary,live*0.9f);r.Triangle({p0,q1,p1},s.secondary,live*0.9f);
                // Faint glass disc inside the ring.
                r.Triangle({hub,p0,p1},s.primary,live*0.07f);
            }
            // Bright beads riding the ring, and a soft glow above and below it.
            for(int k=0;k<10;++k) {
                const float ang=e.age*5.f+k*2.f*Pi/10.f;
                r.Billboard(hub+Vec3{std::cos(ang)*a,std::sin(ang)*b,0},0.035f,Mix(s.secondary,{1,1,1},0.7f),live*0.9f);
            }
            r.Billboard(hub,0.28f,s.primary,live*0.18f,1.f,0.f);
            lightCenter=hub;light=std::max(light,s.light*0.45f*live);
        }
    }
    if(singularity) {
        // A whirlpool: spiral arms of light wind inward around the body while it is drawn into the centre.
        // The pull ends in a flash. There is nothing on the ground.
        const float end=SingularityEnd(s),t=e.age-end;
        const float pull=Smooth(e.age/std::max(0.2f,end));
        const float dir=s.spin<0.f?-1.f:1.f;
        const float R=MorphRadius(frame),H=MorphHeight(frame);
        if(t<0) {
            const float envelope=std::sin(Pi*Saturate(e.age/std::max(0.2f,end)));
            for(int arm=0;arm<3;++arm)for(int p=0;p<34;++p) {
                const float u=p/34.f;
                const float radius=R*1.5f*(0.12f+0.88f*u)*(1.f-0.85f*pull);
                const float theta=arm*2.f*Pi/3.f+dir*(e.age*6.f+(1.f-u)*8.f);
                const Vec3 position=e.center+Vec3{std::cos(theta)*radius,std::sin(theta)*radius,(u-0.5f)*H*0.8f*(1.f-pull)};
                r.Billboard(position,0.04f*(1.f-0.5f*u),Mix(s.secondary,s.primary,u),envelope*(0.25f+0.75f*(1.f-u))*0.8f);
            }
            r.Billboard(e.center,0.10f+0.22f*pull,Mix(s.primary,{1,1,1},0.5f),0.55f*pull);
            r.Billboard(e.center,0.03f+0.05f*pull,{1,1,1},0.85f*pull);
            light=std::max(light,s.light*0.45f*pull);
        } else {
            const float flash=1.f-Smooth(t/0.8f);
            r.Billboard(e.center,0.35f+0.9f*t,Mix(s.primary,{1,1,1},0.4f),flash*0.55f);
            r.Billboard(e.center,0.05f,{1,1,1},flash,26.f,0.f);
            r.Billboard(e.center,0.05f,s.secondary,flash*0.8f,26.f,Pi*0.5f);
            light=std::max(light,s.light*flash*flash);
        }
    }
    if(light>0.002f) {
        r.Billboard(lightCenter,0.5f,s.primary,light*0.25f);
        r.Billboard(lightCenter,0.07f,Mix(s.primary,{1,1,1},0.8f),light*0.65f);
    }
}
static void DrawVariation(Renderer& r,Effect& e,const Config& config) {
    if(UsesMorph(e.variation)){DrawMorph(r,e);return;}
    const auto& s=e.style;
    const float life=Saturate(e.age/s.duration);
    const float endFade=1.f-Smooth((life-0.55f)/0.45f);
    Vec3 lightCenter=e.center;
    if(e.variation==Variation::Flash) {
        const int phase=FlashPhase(e.age,s.hold,CTimer::m_FrameCounter,e.flash);
        if(phase==1&&e.flashStarted<0)e.flashStarted=e.age;
        if(phase<2)for(const auto& triangle:e.mesh)
            r.Surface(triangle.points,phase==1?Color{1,1,1}:Mix(s.primary,{1,1,1},Smooth(e.age/s.hold)*.4f));
        if(e.flashStarted>=0) {
            const float t=e.age-e.flashStarted,fade=1.f-Smooth(t/.65f);
            r.Billboard(e.center,.6f+2*t,{1,1,1},fade*.85f);
            r.Billboard(e.center,.04f,{1,.7f,.3f},fade,45.f,Pi*.5f);
        }
        return;
    }
    if(e.variation==Variation::Rift) {
        // A large, slow cut: the blade sweeps through, the halves part and drift, and the cut glows for a long time.
        const float fadeStart=s.duration*0.55f,fadeLen=s.duration*0.4f;
        const float fade=1.f-Smooth((e.age-fadeStart)/fadeLen);
        const float heat=0.6f+0.4f*std::sin(e.age*12.f);
        const float edgeGlow=1.f-Smooth((e.age-0.2f)/2.4f);
        for(size_t i=0;i<e.mesh.size();++i) {
            const auto& triangle=e.mesh[i];
            const float pieceFade=PieceFade(e,i),pieceAge=PieceAge(e,i);
            const float alpha=fade*pieceFade;if(alpha<=0.002f)continue;
            std::array<Vec3,3> points;
            for(int j=0;j<3;++j)points[j]=CinemaVertex(e,triangle,j,pieceAge);
            const bool cap=std::abs(triangle.piece)==2;
            if(cap) {
                const Color hot=Mix(s.secondary,{1,1,1},0.45f+0.35f*heat);
                r.Surface(points,hot,alpha);
                r.Triangle(points,Mix(s.primary,{1,1,1},0.3f),alpha*0.9f);
            } else {
                float nearest=10.f;
                for(int j=0;j<3;++j)nearest=std::min(nearest,std::abs(RiftDistance(triangle.points[j],e.center)));
                const float hotEdge=Saturate(1.f-nearest/0.22f)*edgeGlow;
                r.Surface(points,Mix(Mix(triangle.color,s.primary,0.18f),Mix(s.secondary,{1,1,1},0.4f),hotEdge),alpha);
                if(hotEdge>0.05f)r.Triangle(points,s.secondary,alpha*hotEdge*0.7f);
            }
        }
        const auto tangent=Normalize({1,0,-.35f}),normal=Normalize({.35f,0,1});
        constexpr float reach=2.1f,sweepLength=1.05f;
        if(e.age<1.4f) {
            const float sweep=Smooth(e.age/.32f);
            const float yFront=-sweepLength+2.f*sweepLength*sweep,sheet=1.f-Smooth(e.age/1.4f);
            const Vec3 c0=e.center+Vec3{0,-sweepLength,0},c1=e.center+Vec3{0,yFront,0};
            const Vec3 a0=c0-tangent*reach,b0=c0+tangent*reach,a1=c1-tangent*reach,b1=c1+tangent*reach;
            r.Triangle({a0,b0,b1},Mix(s.secondary,{1,1,1},0.5f),sheet*0.75f);r.Triangle({a0,b1,a1},Mix(s.secondary,{1,1,1},0.5f),sheet*0.75f);
            // A second, wider haze behind the sheet.
            const Vec3 h0=c0-tangent*reach*1.4f,h1=c0+tangent*reach*1.4f,h2=c1+tangent*reach*1.4f,h3=c1-tangent*reach*1.4f;
            r.Triangle({h0,h1,h2},s.primary,sheet*0.22f);r.Triangle({h0,h2,h3},s.primary,sheet*0.22f);
            if(e.age<.45f) {
                const float bladeFade=1.f-Smooth(e.age/.45f);
                const auto a=c1-tangent*(reach+0.3f),b=c1+tangent*(reach+0.3f);
                r.Surface({a-normal*.022f,b-normal*.022f,b+normal*.022f},{1,1,1},bladeFade);
                r.Surface({a-normal*.022f,b+normal*.022f,a+normal*.022f},{1,1,1},bladeFade);
                r.Billboard(c1,0.09f,{1,1,1},bladeFade,26.f,0.f);
                r.Billboard(c1,0.5f+1.4f*e.age,Mix(s.secondary,{1,1,1},0.5f),bladeFade*0.35f);
            }
        }
        // Sparks thrown out of the cut, living long enough to arc and fall.
        for(uint32_t k=0;k<150;++k) {
            const float u=Hash01(k*5u+1u),v=Hash01(k*5u+2u)*2.f-1.f,speed=1.1f+Hash01(k*5u+3u)*2.6f;
            const float birth=u*0.32f,life=0.8f+Hash01(k*5u+4u)*1.1f,t=e.age-birth;
            if(t<=0.f||t>=life)continue;
            const float side=Hash01(k*5u+5u)<0.5f?-1.f:1.f;
            Vec3 position=e.center+Vec3{0,-sweepLength+2.f*sweepLength*u,0}+tangent*(v*1.5f)+normal*(side*speed*t*0.6f)+tangent*(v*speed*t*0.6f)+Vec3{0,0,1.1f*t-2.6f*t*t};
            position.z=std::max(position.z,e.env.floor+0.02f);
            const float k01=t/life;
            r.Billboard(position,0.04f*(1.f-0.6f*k01),Mix({1,1,1},s.secondary,k01),(1.f-k01)*fade);
        }
        const float light=Pulse(e.age,s.attack,s.hold,s.decay)*s.light*fade;
        if(light>0.002f) {
            r.Billboard(e.center,0.9f,s.primary,light*0.25f);
            r.Billboard(e.center,0.12f,Mix(s.secondary,{1,1,1},0.7f),light*0.6f);
        }
        return;
    }
    if(e.variation==Variation::Press) {
        // The body liquefies from the head down, sags and runs into a glowing puddle. There is no press.
        constexpr float meltTime=1.7f;
        const float bodyFade=1.f-Smooth((e.age-meltTime*0.95f)/0.6f);
        const float H=std::max(0.5f,e.high.z-e.low.z);
        const auto melt=[&](Vec3 p) {
            const float n=Saturate((p.z-e.low.z)/H);
            const float m=Smooth((e.age/meltTime*1.25f-(1.f-n))*2.4f);
            const float wobble=1.f+0.09f*std::sin(e.age*5.f+p.x*9.f+p.y*7.f)*m;
            const float stretch=(1.f+m*1.35f)*wobble;
            return Vec3{e.center.x+(p.x-e.center.x)*stretch,e.center.y+(p.y-e.center.y)*stretch,
                e.low.z+0.02f+std::max(0.f,p.z-e.low.z)*(1.f-m*0.97f)};
        };
        if(bodyFade>0.002f)for(const auto& triangle:e.mesh) {
            std::array<Vec3,3> points;float total=0;
            for(int j=0;j<3;++j) {
                points[j]=melt(triangle.points[j]);
                total+=Smooth((e.age/meltTime*1.25f-(1.f-Saturate((triangle.points[j].z-e.low.z)/H)))*2.4f);
            }
            const float m=total/3.f;
            const Color liquid=Mix(s.primary,s.secondary,0.3f+0.3f*std::sin(e.age*3.f+triangle.points[0].x*6.f));
            r.Surface(points,Mix(triangle.color,liquid,m*0.92f),bodyFade);
            if(m>0.1f)r.Triangle(points,s.secondary,bodyFade*m*0.35f);
        }
        // Drops that peel off the sagging body and fall into the puddle.
        if(e.age>0.3f&&e.age<meltTime+1.f)for(uint32_t k=0;k<34;++k) {
            const auto& triangle=e.mesh[static_cast<size_t>(Hash01(k*11u+3u)*float(e.mesh.size()-1))];
            const float phase=std::fmod(e.age*0.9f+Hash01(k*11u+5u),1.f);
            Vec3 from=melt(triangle.points[0]);
            const float startZ=std::max(from.z,e.low.z+0.05f);
            const Vec3 position{from.x,from.y,e.low.z+0.03f+(startZ-e.low.z)*(1.f-phase*phase)};
            r.Billboard(position,0.03f,Mix(s.secondary,{1,1,1},0.25f),(1.f-phase)*0.8f*(1.f-Smooth((e.age-meltTime)/1.f)));
        }
        const float spreadT=Smooth((e.age-.25f)/(meltTime+0.5f));
        const float evapStart=std::max(1.8f,s.duration-1.1f),evap=Smooth((e.age-evapStart)/1.1f),alpha=1.f-evap;
        const float base=std::max(0.6f,std::max(e.high.x-e.low.x,e.high.y-e.low.y)*0.8f);
        const float radius=base*(0.15f+1.2f*spreadT)*(1.f-0.35f*evap);
        const Vec3 hub{e.center.x,e.center.y,e.low.z+0.015f};
        if(alpha>0.01f&&radius>0.05f) {
            constexpr int segments=44;
            const auto edge=[&](int k,float scale) {
                const float a=k*2.f*Pi/segments;
                const float wobble=1.f+0.10f*std::sin(3.f*a+e.age*1.3f)+0.06f*std::sin(5.f*a-e.age*1.9f)+0.04f*std::sin(9.f*a+e.age*2.7f);
                return hub+Vec3{std::cos(a),std::sin(a),0}*(radius*wobble*scale);
            };
            const Color dark=Mix(s.primary,{0,0,0},0.7f),deep=Mix(s.primary,{0,0,0},0.35f);
            const Color core=Mix(s.primary,s.secondary,0.7f),mid=Mix(s.primary,s.secondary,0.3f);
            const float scales[]={0.f,0.45f,0.8f,1.f,1.08f};
            const Color colors[]={core,Mix(mid,core,0.4f),deep,Mix(dark,deep,0.3f),dark};
            const float alphas[]={0.95f,0.95f,0.95f,0.9f,0.55f};
            for(int k=0;k<segments;++k)for(int ring=0;ring<4;++ring) {
                const Vec3 a0=ring==0?hub:edge(k,scales[ring]),a1=ring==0?hub:edge(k+1,scales[ring]);
                const Vec3 b0=edge(k,scales[ring+1]),b1=edge(k+1,scales[ring+1]);
                const Color c=Mix(colors[ring],colors[ring+1],0.5f);const float al=alpha*(alphas[ring]+alphas[ring+1])*0.5f;
                if(ring==0)r.Surface({hub,b0,b1},c,al);
                else{r.Surface({a0,b0,b1},c,al);r.Surface({a0,b1,a1},c,al);}
            }
            for(int k=0;k<segments;++k) {
                const Vec3 i0=edge(k,0.96f),o0=edge(k,1.03f),i1=edge(k+1,0.96f),o1=edge(k+1,1.03f);
                r.Triangle({i0,o0,o1},s.secondary,alpha*0.55f);r.Triangle({i0,o1,i1},s.secondary,alpha*0.55f);
            }
            for(int k=0;k<3;++k) {
                const float t=std::fmod(e.age*0.55f+k/3.f,1.f);
                Ring(r,hub+Vec3{0,0,0.004f},radius*(0.15f+0.8f*t),0.012f+0.01f*t,Mix(s.secondary,{1,1,1},0.4f),alpha*(1.f-t)*0.5f,36);
            }
            r.Billboard(hub+Vec3{radius*0.25f,-radius*0.2f,0.01f},radius*0.45f,{1,1,1},alpha*0.10f,2.2f,0.6f);
            for(uint32_t k=0;k<18;++k) {
                const float phase=std::fmod(e.age*(0.5f+Hash01(k*3u+1u)*0.5f)+Hash01(k*3u+2u),1.f);
                const float ang=Hash01(k*3u+3u)*2.f*Pi,rad=radius*(0.15f+0.7f*Hash01(k*7u+4u));
                const Vec3 position=hub+Vec3{std::cos(ang)*rad,std::sin(ang)*rad,0.02f+phase*(0.25f+0.7f*evap)};
                r.Billboard(position,0.03f*(1.f-phase*0.5f)*(1.f+evap),Mix(s.secondary,{1,1,1},0.3f),(1.f-phase)*(0.35f+0.4f*evap)*alpha);
            }
        }
        const float light=Pulse(e.age,s.attack,s.hold,s.decay)*s.light*alpha;
        if(light>0.002f) {
            r.Billboard(hub+Vec3{0,0,0.1f},radius*0.9f+0.3f,s.primary,light*0.22f);
            r.Billboard(hub+Vec3{0,0,0.1f},0.1f,Mix(s.secondary,{1,1,1},0.6f),light*0.5f);
        }
        return;
    }
    if(e.variation==Variation::Fragments) {
        // These are the captured model's actual triangles. No dust is emitted.
        for(size_t i=0;i<e.mesh.size();++i) {
            Random random{static_cast<uint32_t>(i+1)*747796405u};
            const float seed=random.Unit();
            r.Surface(e.triangles[i].path.points,Mix(s.primary,s.secondary,seed),endFade*0.95f*RenderFade(e,e.triangles[i].motion));
        }
        return;
    } else if(e.variation==Variation::Soul) {
        const float appear=Smooth(e.age/std::max(0.05f,s.dissolve));
        // The posed body moves as a coherent shape, with dim copies trailing it. Pieces that would meet
        // the world fade on their own while the rest keeps rising.
        for(int layer=2;layer>=0;--layer) {
            const float layerAlpha=appear*endFade*(layer?0.045f/layer:0.22f);
            for(size_t i=0;i<e.mesh.size();++i) {
                const float pieceFade=PieceFade(e,i);if(pieceFade<=0.002f)continue;
                const float age=std::max(0.f,PieceAge(e,i)-layer*0.16f);
                std::array<Vec3,3> points;
                for(int j=0;j<3;++j)points[j]=SoulPoint(e.mesh[i].points[j],e.center,age,s);
                r.Surface(points,Mix(s.primary,s.secondary,layer*0.3f),layerAlpha*pieceFade);
            }
        }
        for(const auto& p:e.particles) {
            const float age=e.age-p.birth;if(age<0)continue;
            const float alpha=Smooth(age/0.15f)*endFade*0.18f*RenderFade(e,p.motion)*ContactFade(e.soulContactAge);
            r.Billboard(p.motion.path.points[0],s.size*(0.7f+p.seed),p.color,alpha,2.8f);
        }
        lightCenter=SoulPoint(e.center,e.center,SoulAge(e),s);
    }
    const float light=Pulse(e.age,s.attack,s.hold,s.decay)*s.light*endFade*(e.variation==Variation::Soul?ContactFade(e.soulContactAge):1.f);
    if(light<=0.002f)return;
    const float radius=0.5f;
    r.Billboard(lightCenter,radius,s.primary,light*0.25f);
    r.Billboard(lightCenter,radius*0.14f,Mix(s.primary,{1,1,1},0.8f),light*0.65f);
    if(config.streaks) {
        const float aspect=e.variation==Variation::Soul?10.f:18.f;
        const float angle=e.variation==Variation::Soul?0.f:Pi*0.5f;
        r.Billboard(lightCenter,radius*0.10f,s.secondary,light*0.22f,aspect,angle);
    }
}
void Effects::Draw(Renderer& r,const Config& config) {
    for(auto& e:effects_) {
        if(static_cast<int>(e.variation)!=config.variation)continue;
        const auto& s=e.style;
        if(e.variation!=Variation::Aether){DrawVariation(r,e,config);continue;}
        const float dissolve=Smooth(e.age/s.dissolve);
        for(size_t i=0;i<e.mesh.size();++i) {
            const auto& t=e.mesh[i];Random noise{static_cast<uint32_t>(i+1)*747796405u};
            const float seed=noise.Unit();
            const Color tint=Mix(s.primary,s.secondary,seed);
            if(e.mode==Mode::Prism) {
                r.Triangle(e.triangles[i].path.points,tint,(1.f-Smooth(e.age/s.duration))*0.8f*RenderFade(e,e.triangles[i].motion));
            } else if(seed>dissolve) {
                r.Triangle(t.points,Mix(t.color,tint,0.65f),0.65f*(1.f-dissolve));
            }
        }
        for(const auto& p:e.particles) {
            const float age=e.age-p.birth;if(age<0) continue;
            const float life=Saturate(age/std::max(0.1f,s.duration-p.birth));
            const float poseAge=(p.motion.contactAge>=0?p.motion.poseAge:e.age)-p.birth;
            const float fade=(1.f-Smooth((life-0.35f)/0.65f))*Smooth(age/0.07f)*RenderFade(e,p.motion);
            const float size=s.size*(0.6f+p.seed)*(0.5f+Smooth(poseAge*2.f));
            r.Billboard(p.motion.path.points[0],size,p.color,fade*(e.mode==Mode::Prism?0.35f:0.85f),e.mode==Mode::Embers?2.4f:1.f,poseAge*p.noise.z);
        }
        const float light=Pulse(e.age,s.attack,s.hold,s.decay)*s.light;
        if(light>0.002f) {
            const float size=e.mode==Mode::Nova?0.85f:0.45f;
            r.Billboard(e.center,size*(1.f+e.age*0.12f),s.primary,light*0.28f);
            r.Billboard(e.center,size*0.18f,Mix(s.primary,{1,1,1},0.8f),light*0.7f);
            if(config.streaks) {
                r.Billboard(e.center,size*0.12f,s.secondary,light*0.3f,22.f,Pi*0.5f);
                r.Billboard(e.center,size*0.10f,s.primary,light*0.18f,13.f,Pi*0.25f);
            }
            const float ringAlpha=(1.f-Smooth(e.age/1.6f))*s.light*0.3f;
            if(ringAlpha>0.001f)for(const auto& point:e.ring)r.Billboard(point.path.points[0],0.06f,s.secondary,ringAlpha*RenderFade(e,point));
        }
    }
}
}
