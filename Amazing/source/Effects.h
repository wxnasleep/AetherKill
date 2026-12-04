#pragma once
#include "FxMath.h"
#include "Config.h"
#include "FxCollision.h"
#include "FxMorph.h"
#include <array>
#include <vector>
#include <cstdint>

class CPed;
struct RpClump;
namespace ak {
class Renderer;
struct MeshTriangle { std::array<Vec3,3> points; float area{}; Color color{};int piece=0; };
struct Particle { Vec3 start{},noise{}; float birth{},seed{}; Color color{};CollisionMotion motion; };
struct TriangleMotion {std::array<Vec3,3> points{};CollisionMotion motion;CheckedPath<3> path;};
// The surroundings of a death, measured once with a handful of rays. Particles then collide with this
// simple shape (floor, ceiling, a ring of walls) instead of casting rays every frame.
struct WorldEnv {
    bool valid=false;
    float floor=-1.e9f,ceiling=1.e9f;
    Vec3 center{};
    std::array<float,16> wall{};
};
struct Effect {
    Mode mode{};Style style{};Vec3 center{};float age{};Variation variation{};
    std::vector<MeshTriangle> mesh;
    std::vector<Particle> particles;
    std::vector<TriangleMotion> triangles;
    std::vector<CollisionMotion> ring;
    std::vector<Vec3> soulProbes;
    float soulPoseAge=0.f,soulContactAge=-1.f;
    CheckedPath<1> bodyPath;
    Vec3 low{},high{};
    FlashFrames flash;
    float flashStarted=-1.f;
    size_t workCursor=0,probeCursor=0;
    float probeTargetAge=0.f;
    // Body-pose effects (soul, rift, morphs) never wait for the world: a few sample points are traced
    // ahead of the playback time and the whole effect fades if one of them would hit the world.
    WorldEnv env;
    std::vector<uint32_t> samples;
    size_t probeSample=0;int probeStep=0;
    float cutAge=-1.f,poseAge=0.f;
    std::vector<uint16_t> pieceSample;   // nearest sample point of every triangle
    std::vector<float> sampleCut;         // time a sample would meet the world, -1 if never
    bool probePending=false;
};
class Effects {
public:
    bool Spawn(CPed* ped,uint16_t playerId,const Config& config,bool preview=false);
    void Tick(float seconds);
    void Draw(Renderer& renderer,const Config& config);
    void Clear();
    size_t ActiveCount() const {return effects_.size();}
    uint32_t VariationMask() const {uint32_t mask=0;for(const auto& e:effects_)mask|=1u<<static_cast<unsigned>(e.variation);return mask;}
    size_t ParticleCount() const;
private:
    std::vector<Effect> effects_;
    uint32_t sequence_=0x426f6469;
    Variation lastVariation_=Variation::Reserved;
    size_t simulationCursor_=0;
};
}
