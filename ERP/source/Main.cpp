#include <plugin.h>
#include <CTimer.h>
#include <CPed.h>
#include <CPools.h>
#include <CWeapon.h>
#include <CObject.h>
#include <CCamera.h>
#include <CWorld.h>
#include <CColPoint.h>
#include <MinHook.h>
#include "Config.h"
#include "SampClient.h"
#include "SampInput.h"
#include "Effects.h"
#include "Renderer.h"
#include "Menu.h"
#include "HitTracker.h"
#include <array>
#include <atomic>
#include <mutex>
#include "Lock.h"
#include <filesystem>

namespace ak {
// The bundled SDK library exports the RW cache flush with mismatched linkage.
// This is its native SA 1.0 US entry point, as used in RenderWare.cpp.
void FlushGameRenderState() {plugin::Call<0x7FC200>();}
class Plugin {
public:
    Plugin();
    void Before();
    void Tick();
    void DrawEffects();
    void DrawMenu();
    void Event(const samp::Event& event);
    void Shutdown();
    void RequestMenu() {menuRequested_.store(true);}
private:
    Config config_;
    samp::Client client_;
    samp::Input input_;
    Effects effects_;
    Renderer renderer_;
    Menu menu_;
    std::filesystem::path ini_;
    bool initialized_=false,stopped_=false,minHookOwned_=false;
    DWORD gameThread_{};
    uint32_t lastFrame_=UINT32_MAX;
    std::atomic_bool menuRequested_{false};
    uint64_t retryAt_{};
    uint32_t pool_{};
    std::array<uint64_t,samp::MaxPlayers> lastEffect_{};
    std::array<HitState,samp::MaxPlayers> hits_{};
    void SampleHits();
    struct BulletHit {uintptr_t victim;bool mine;double time;};
    std::array<BulletHit,128> bullets_{};
    size_t bulletCount_=0;
    bool bulletHooked_=false,renderHooked_=false,renderCreated_=false;
    void SetRenderHook(bool enabled);
    void InstallBulletFallback();
public:
    void RecordBullet(void* weapon,CEntity* owner,CEntity* victim);
private:
    struct AmazingHit {uintptr_t ped;uint64_t time;uint16_t id=0xFFFF;};
    struct HiddenAttachment {int handle;bool visible;};
    struct HiddenPed {uintptr_t ped;int handle;void* clump;short model;bool visible,collision;int labels;bool labelsKnown;uint16_t id;float age,duration;std::vector<HiddenAttachment> attachments;};
    std::vector<HiddenPed> hidden_;
    void HidePed(CPed* ped,uint16_t id,float duration);
    void TickHidden(float dt);
    void RestoreHidden(size_t index);
    void RestoreAllHidden();

    std::array<AmazingHit,16> amazingHits_{};
    size_t amazingCount_=0;
    std::array<AmazingHit,32> amazingRecent_{};
    void ProcessAmazing();
    void TrackHealth();
    std::array<uint64_t,samp::MaxPlayers> healthySince_{};
    void PollLocalShots();
public:
    void RecordGiveDamage(int victim,float damage,int weapon,int bodypart);
private:
    struct GiveHit {int victim;int weapon;float damage;uint64_t time;uintptr_t ped=0;};
    std::array<GiveHit,16> giveHits_{};
    size_t giveCount_=0;
    Lock giveLock_;
    bool giveHooked_=false;
    uint64_t giveRetryAt_=0;
    void InstallGiveDamageHook();
    uintptr_t giveTarget_=0;
    void ProcessSamp();
    void WatchDeaths();
    std::array<bool,samp::MaxPlayers> deathAlive_{};
    void KillPlayer(uint16_t id,CPed* ped,float health,float armour,float damage,const char* reason);
    uint64_t lastAnyHit_=0;
    struct Track {float reported=-1.f,pending=0.f;uint64_t lastHit=0;bool alive=false;};
    std::array<Track,samp::MaxPlayers> track_{};
    unsigned lastAmmo_=0;int lastSlot_=-1,lastType_=-1,lastState_=0;
    Lock pendingMutex_;
    std::array<samp::Event,64> pending_{};
    size_t pendingCount_{};
    void Process(const samp::Event& event);
};
static Plugin* instance;
static void OnEvent(const samp::Event& event) {if(instance)instance->Event(event);}
static void OnMenuCommand() {if(instance)instance->RequestMenu();}
// Peds that are hidden for a moment are not drawn at all: CPed::Render (0x5E7680, the same function sits in the
// vtables of CPed and CPlayerPed) returns early for them. The visibility flag alone is not honoured by every client.
static std::array<uintptr_t,64> renderHidden{};
static size_t renderHiddenCount=0;
using PedRenderFn=void(__fastcall*)(CPed*,void*);
static PedRenderFn originalPedRender;
static constexpr uintptr_t pedRenderAddress=0x5E7680;
static void __fastcall PedRenderHook(CPed* self,void* edx) {
    const auto address=reinterpret_cast<uintptr_t>(self);
    for(size_t i=0;i<renderHiddenCount;++i)if(renderHidden[i]==address)return;
    originalPedRender(self,edx);
}
static void SetRenderHidden(uintptr_t ped,bool hidden) {
    size_t at=renderHiddenCount;
    for(size_t i=0;i<renderHiddenCount;++i)if(renderHidden[i]==ped){at=i;break;}
    if(hidden){if(at==renderHiddenCount&&renderHiddenCount<renderHidden.size())renderHidden[renderHiddenCount++]=ped;}
    else if(at<renderHiddenCount){renderHidden[at]=renderHidden[renderHiddenCount-1];--renderHiddenCount;}
}
using BulletFn=void(__fastcall*)(void*,void*,CEntity*,CEntity*,CVector*,CVector*,CColPoint*,int);
static BulletFn originalBullet;
static constexpr uintptr_t bulletAddress=0x73B550; // CWeapon::DoBulletImpact, GTA SA 1.0 US
static void __fastcall BulletHook(void* self,void* edx,CEntity* owner,CEntity* victim,CVector* from,CVector* to,CColPoint* point,int arg) {
    if(instance)instance->RecordBullet(self,owner,victim);
    originalBullet(self,edx,owner,victim,from,to,point,arg);
}
static int WeaponTypeOf(void* weapon) {
    __try{return weapon?static_cast<int>(static_cast<CWeapon*>(weapon)->m_eWeaponType):-1;}__except(EXCEPTION_EXECUTE_HANDLER){return -3;}
}
void Plugin::RecordBullet(void* weapon,CEntity* owner,CEntity* victim) {
    const int type=WeaponTypeOf(weapon);
    if(!owner||!victim||GetCurrentThreadId()!=gameThread_||!samp::Client::ValidPed(static_cast<CPed*>(victim)))return;
    auto* local=FindPlayerPed();
    const bool mine=owner==static_cast<CEntity*>(local);
#ifdef AK_AMAZING
    // Amazing Online removes dead players on its own, so a shot is judged here by weapon and remaining health.
    if(!mine||victim==static_cast<CEntity*>(local)||!config_.enabled)return;
    if(type!=config_.amazingWeaponA&&type!=config_.amazingWeaponB)return;
    const float health=static_cast<CPed*>(victim)->m_fHealth;
    if(!(health>=0.f&&health<config_.amazingMaxHealth))return;
    if(amazingCount_<amazingHits_.size())amazingHits_[amazingCount_++]={reinterpret_cast<uintptr_t>(victim),GetTickCount64()};
    Log("Deagle hit: weapon %d, victim health %.1f; effect queued",type,health);
#else
    // Fallback for clients where SendGiveDamage cannot be found: the damage of the guns is known exactly.
    if(giveHooked_||!mine||victim==static_cast<CEntity*>(local)||!config_.enabled)return;
    float damage=-1.f;
    switch(type) {
    case 31:damage=9.90f;break;   // M4
    case 34:damage=41.25f;break;  // sniper rifle
    case 24:damage=46.20f;break;  // Desert Eagle
    case 33:damage=24.75f;break;  // rifle
    default:return;
    }
    std::lock_guard<Lock> lock(giveLock_);
    if(giveCount_<giveHits_.size())giveHits_[giveCount_++]={-1,type,damage/0.33f,GetTickCount64(),reinterpret_cast<uintptr_t>(victim)};
#endif
}
// CLocalPlayer::SendGiveDamage(int victimId,float damage,int weapon,int bodypart): the client reports every hit
// of the local player to the server through it (SA-MP 0.3.7 R1/R3, azmp.dll of Amazing Online). The damage it
// receives is the raw weapon damage; the client multiplies it by 0.33 before sending (deagle 140 -> 46.2).
// The pattern comes from the R3 database and was checked against the shipped R1, R3 and azmp.dll images. The
// function equals SendTakeDamage up to relocations and lies right in front of it, so of the two matches the
// later one is SendGiveDamage (its Write0 call target is the lower one in both builds).
static constexpr const char* giveDamagePattern="6A FF 68 ?? ?? ?? ?? 64 A1 ?? ?? ?? ?? 50 64 89 25 ?? ?? ?? ?? 81 EC 18 01 00 00 D9 84 24 2C 01 00 00 8D 4C 24 04 D8 0D ?? ?? ?? ?? D9 9C 24 2C 01 00 00 E8 ?? ?? ?? ?? 8D 4C 24 04 C7 84 24 20 01 00 00 00 00 00 00 E8 ?? ?? ?? ?? 8B 84 24 28 01 00 00 6A 01 6A 10 8D 4C 24 08 51 8D 4C 24 10 89 44 24 0C E8 ?? ?? ?? ?? 8B 94 24 2C 01 00 00 6A 01 6A 20 8D 44 24 08 50 8D 4C 24 10 89 54 24 0C E8 ?? ?? ?? ?? 8B 8C 24 30 01 00 00 6A 01 6A 20 8D 54 24 08 89 4C 24 08 52 8D 4C 24 10 E8 ?? ?? ?? ?? 8B 84 24 34 01 00 00 6A 01 6A 20 8D 4C 24 08 51 8D 4C 24 10 89 44 24 0C E8 ?? ?? ?? ??";
static uint8_t patternBytes[320];
static bool patternWild[320];
static size_t patternLength=0;
static unsigned HexDigit(char c) {return c>='0'&&c<='9'?c-'0':(c|32)-'a'+10;}
static void ParseGivePattern() {
    if(patternLength)return;
    const char* p=giveDamagePattern;
    while(*p&&patternLength<sizeof(patternBytes)) {
        while(*p==' ')++p;
        if(!*p)break;
        const bool wild=p[0]=='?';
        patternWild[patternLength]=wild;
        patternBytes[patternLength]=wild?0:static_cast<uint8_t>(HexDigit(p[0])*16u+HexDigit(p[1]));
        ++patternLength;p+=2;
    }
}
// Runs without C++ objects so that it can be guarded against unreadable pages.
static bool ScanForGivePattern(const uint8_t* begin,size_t length,uintptr_t* out,size_t& count,size_t capacity) {
    __try {
        for(size_t i=0;i+patternLength<=length;++i) {
            if(begin[i]!=patternBytes[0])continue;
            bool ok=true;
            for(size_t j=1;j<patternLength;++j)if(!patternWild[j]&&begin[i+j]!=patternBytes[j]){ok=false;break;}
            if(ok&&count<capacity)out[count++]=reinterpret_cast<uintptr_t>(begin+i);
        }
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
static uintptr_t FindGiveDamage(HMODULE module) {
    ParseGivePattern();
    const auto base=reinterpret_cast<uintptr_t>(module);
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return 0;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS32*>(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE)return 0;
    uintptr_t matches[8]{};size_t count=0;
    const auto* section=IMAGE_FIRST_SECTION(nt);
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i,++section) {
        if(!(section->Characteristics&IMAGE_SCN_MEM_EXECUTE))continue;
        ScanForGivePattern(reinterpret_cast<const uint8_t*>(base+section->VirtualAddress),section->Misc.VirtualSize,matches,count,8);
    }
    // Exactly the pair SendTakeDamage / SendGiveDamage, one after the other.
    if(count==2&&matches[1]>matches[0]&&matches[1]-matches[0]<=0x200)return matches[1];
    return 0;
}
using GiveDamageFn=void(__fastcall*)(void*,void*,int,float,int,int);
static GiveDamageFn originalGiveDamage;
static void __fastcall GiveDamageHook(void* self,void* edx,int victim,float damage,int weapon,int bodypart) {
    if(instance)instance->RecordGiveDamage(victim,damage,weapon,bodypart);
    originalGiveDamage(self,edx,victim,damage,weapon,bodypart);
}
void Plugin::RecordGiveDamage(int victim,float damage,int weapon,int bodypart) {
    std::lock_guard<Lock> lock(giveLock_);
    // Only the low 16 bits carry the player id; the caller leaves garbage above them.
    if(giveCount_<giveHits_.size())giveHits_[giveCount_++]={victim&0xFFFF,weapon,damage,GetTickCount64()};
    (void)bodypart;
}
void Plugin::InstallGiveDamageHook() {
    const auto now=GetTickCount64();
    if(giveHooked_||now<giveRetryAt_)return;
    giveRetryAt_=now+1000;
    HMODULE module=nullptr;
#ifdef AK_AMAZING
    module=GetModuleHandleW(L"azmp.dll");
#endif
    if(!module)module=GetModuleHandleW(L"samp.dll");
    if(!module)return;
    const auto address=FindGiveDamage(module);
    if(!address) {
        giveRetryAt_=now+3600000;Log("SendGiveDamage was not found in this client; hit reporting hook disabled");
#ifndef AK_AMAZING
        InstallBulletFallback();
#endif
        return;
    }
    void* target=reinterpret_cast<void*>(address);
    const auto created=MH_CreateHook(target,reinterpret_cast<void*>(&GiveDamageHook),reinterpret_cast<void**>(&originalGiveDamage));
    giveHooked_=created==MH_OK&&MH_EnableHook(target)==MH_OK;
    if(giveHooked_)giveTarget_=address;
    else if(created==MH_OK)MH_RemoveHook(target);
    Log("SendGiveDamage hook %s at %p",giveHooked_?"installed":"FAILED",target);
    if(!giveHooked_){
        giveRetryAt_=now+3600000;
#ifndef AK_AMAZING
        InstallBulletFallback();
#endif
    }
}
#ifdef AK_AMAZING
void Plugin::PollLocalShots() {
    // Amazing Online fires the local player's weapon without going through CWeapon::DoBulletImpact,
    // so shots are detected from the weapon itself and the target is found along the crosshair.
    auto* local=FindPlayerPed();if(!local||!config_.enabled)return;
    const int slot=local->m_nSelectedWepSlot;if(slot<0||slot>=13)return;
    const auto& weapon=local->m_aWeapons[slot];
    const int type=static_cast<int>(weapon.m_eWeaponType),state=static_cast<int>(weapon.m_nState);
    const unsigned ammo=weapon.m_nAmmoInClip;
    const bool sameWeapon=slot==lastSlot_&&type==lastType_;
    const bool fired=sameWeapon&&(ammo<lastAmmo_||(state==1&&lastState_!=1));
    lastSlot_=slot;lastType_=type;lastAmmo_=ammo;lastState_=state;
    if(!fired||(type!=config_.amazingWeaponA&&type!=config_.amazingWeaponB))return;
    const auto& cam=TheCamera.m_aCams[TheCamera.m_nActiveCam<3?TheCamera.m_nActiveCam:0];
    CVector front=cam.m_vecFront;const float frontLength=std::sqrt(front.x*front.x+front.y*front.y+front.z*front.z);
    const CVector from=cam.m_vecSource;
    if(frontLength<0.5f||frontLength>1.5f||!std::isfinite(frontLength)){static int bad=0;if(bad++<5)Log("Shot: camera vector unusable (front length %.3f)",frontLength);return;}
    front=front*(1.f/frontLength);
    const CVector to=from+front*120.f;
    CColPoint point{};CEntity* entity=nullptr;
    auto* previousIgnore=CWorld::pIgnoreEntity;CWorld::pIgnoreEntity=local;
    const bool hit=CWorld::ProcessLineOfSight(from,to,point,entity,true,true,true,true,false,false,false,false);
    CWorld::pIgnoreEntity=previousIgnore;
    auto* ped=hit?static_cast<CPed*>(entity):nullptr;
    const bool isPed=ped&&entity!=static_cast<CEntity*>(local)&&samp::Client::ValidPed(ped);
    static int logged=0;
    if(logged<100)Log("Shot #%d: weapon=%d ammo=%u state=%d from=(%.1f,%.1f,%.1f) dir=(%.2f,%.2f,%.2f) rayHit=%d targetPed=%d health=%.1f",++logged,type,ammo,state,from.x,from.y,from.z,front.x,front.y,front.z,hit?1:0,isPed?1:0,isPed?ped->m_fHealth:-1.f);
    if(!isPed)return;
    const float health=ped->m_fHealth;
    if(!(health>=0.f&&health<config_.amazingMaxHealth))return;
    if(amazingCount_<amazingHits_.size())amazingHits_[amazingCount_++]={reinterpret_cast<uintptr_t>(ped),GetTickCount64()};
}
#endif
// Objects attached to the ped (hats, glasses, backpacks) are separate entities and stay visible on their own.
static void HideAttachments(CPed* ped,std::vector<int>* found) {
    auto* pool=CPools::ms_pObjectPool;if(!pool)return;
    for(int i=0;i<pool->m_nSize;++i) {
        CObject* object=pool->GetAt(i);
        if(!object||object->m_pAttachedTo!=static_cast<CPhysical*>(ped))continue;
        if(found)found->push_back(CPools::GetObjectRef(object));
        object->bIsVisible=false;
    }
}
void Plugin::HidePed(CPed* ped,uint16_t id,float duration) {
    const int handle=CPools::GetPedRef(ped);
    for(auto& entry:hidden_)if(entry.ped==reinterpret_cast<uintptr_t>(ped)&&entry.handle==handle){entry.age=0;entry.duration=duration;ped->bIsVisible=false;ped->bUsesCollision=false;SetRenderHidden(entry.ped,true);SetRenderHook(true);return;}
    int labels=1;const bool labelsKnown=id<samp::MaxPlayers&&client_.Ready()&&client_.DrawLabels(id,labels);
    HiddenPed entry{reinterpret_cast<uintptr_t>(ped),handle,ped->m_pRwClump,ped->m_nModelIndex,ped->bIsVisible,ped->bUsesCollision,labels,labelsKnown,id,0.f,duration,{}};
    // Remember each attachment's own visibility before hiding it.
    if(auto* pool=CPools::ms_pObjectPool)for(int i=0;i<pool->m_nSize;++i) {
        CObject* object=pool->GetAt(i);
        if(object&&object->m_pAttachedTo==static_cast<CPhysical*>(ped))entry.attachments.push_back({CPools::GetObjectRef(object),object->bIsVisible});
    }
    hidden_.push_back(entry);
    ped->bIsVisible=false;ped->bUsesCollision=false;
    SetRenderHidden(entry.ped,true);
    SetRenderHook(true);
    HideAttachments(ped,nullptr);
    if(labelsKnown)client_.SetDrawLabels(id,0);
    Log("Ped %u hidden for %.2f s with %zu attached objects",id,duration,entry.attachments.size());
}
void Plugin::RestoreHidden(size_t index) {
    const auto entry=hidden_[index];
    SetRenderHidden(entry.ped,false);
    if(!renderHiddenCount)SetRenderHook(false);
    auto* ped=CPools::ms_pPedPool?CPools::GetPed(entry.handle):nullptr;
    const bool pedSame=samp::Client::ValidPed(ped)&&reinterpret_cast<uintptr_t>(ped)==entry.ped&&ped->m_pRwClump==entry.clump&&ped->m_nModelIndex==entry.model;
    if(pedSame) {
        ped->bIsVisible=entry.visible;ped->bUsesCollision=entry.collision;
        for(const auto& attachment:entry.attachments) {
            auto* object=CPools::ms_pObjectPool?CPools::GetObject(attachment.handle):nullptr;
            if(object&&object->m_pAttachedTo==static_cast<CPhysical*>(ped))object->bIsVisible=attachment.visible;
        }
    }
    if(entry.labelsKnown&&client_.Ready())client_.SetDrawLabels(entry.id,entry.labels);
    hidden_.erase(hidden_.begin()+index);
}
void Plugin::RestoreAllHidden() {while(!hidden_.empty())RestoreHidden(hidden_.size()-1);}
void Plugin::TickHidden(float dt) {
    for(size_t i=0;i<hidden_.size();) {
        auto& entry=hidden_[i];entry.age+=dt;
        auto* ped=CPools::ms_pPedPool?CPools::GetPed(entry.handle):nullptr;
        const bool same=samp::Client::ValidPed(ped)&&reinterpret_cast<uintptr_t>(ped)==entry.ped&&ped->m_pRwClump==entry.clump&&ped->m_nModelIndex==entry.model;
        if(!same||entry.age>=entry.duration||!config_.enabled){RestoreHidden(i);continue;}
        // The client may re-enable these every frame, and new attachments can appear.
        ped->bIsVisible=false;ped->bUsesCollision=false;
        HideAttachments(ped,nullptr);
        if(entry.labelsKnown)client_.SetDrawLabels(entry.id,0);
        ++i;
    }
}
#ifdef AK_AMAZING
void Plugin::TrackHealth() {
    // Remember since when each player's reported health has been above zero.
    if(!client_.Ready())return;
    static std::array<float,samp::MaxPlayers> health;
    client_.ReadAllHealth(health.data());
    const auto now=GetTickCount64();
    for(uint16_t id=0;id<samp::MaxPlayers;++id) {
        if(health[id]>0.f){if(!healthySince_[id])healthySince_[id]=now;}
        else healthySince_[id]=0;
    }
}
void Plugin::ProcessAmazing() {
    {
        // Convert reported hits into targets; the ped must exist and be weak enough.
        std::array<GiveHit,16> hits;size_t count=0;
        {std::lock_guard<Lock> lock(giveLock_);count=giveCount_;std::copy_n(giveHits_.begin(),count,hits.begin());giveCount_=0;}
        for(size_t i=0;i<count;++i) {
            auto* ped=client_.Ready()&&hits[i].victim>=0&&hits[i].victim<samp::MaxPlayers?client_.PlayerPed(static_cast<uint16_t>(hits[i].victim)):nullptr;
            // The game ped can hold a fixed 1000; the health the server reports is what the nametag shows.
            float reported=-1.f,armour=-1.f;
            const bool haveReported=ped&&client_.ReportedVitals(static_cast<uint16_t>(hits[i].victim),reported,armour);
            const float health=haveReported?reported:(ped?ped->m_fHealth:-1.f);
            static int logged=0;
            if(logged<100)Log("GiveDamage #%d: victim=%d weapon=%d damage=%.1f ped=%d reportedHealth=%.1f armour=%.1f pedHealth=%.1f",++logged,hits[i].victim,hits[i].weapon,hits[i].damage,ped?1:0,reported,armour,ped?ped->m_fHealth:-1.f);
            if(!ped||(hits[i].weapon!=config_.amazingWeaponA&&hits[i].weapon!=config_.amazingWeaponB))continue;
            // A player's health is zero (or still the old one) until the server has set it: after streaming in or
            // respawning it must have been valid for a moment before a hit counts.
            const uint16_t victimId=static_cast<uint16_t>(hits[i].victim);
            const auto since=healthySince_[victimId];
            if(!(health>0.f&&health<config_.amazingMaxHealth))continue;
            if(!since||GetTickCount64()-since<1500)continue;
            if(amazingCount_<amazingHits_.size())amazingHits_[amazingCount_++]={reinterpret_cast<uintptr_t>(ped),GetTickCount64(),static_cast<uint16_t>(hits[i].victim)};
        }
    }
    // The ped is never removed or hidden: only the visual effect is spawned.
    const auto count=amazingCount_;amazingCount_=0;
    if(!count)return;
    if(!config_.enabled||!renderer_.Initialize(GameDevice()))return;
    const auto now=GetTickCount64();
    for(size_t i=0;i<count;++i) {
        auto* ped=reinterpret_cast<CPed*>(amazingHits_[i].ped);
        if(!samp::Client::ValidPed(ped)||ped==FindPlayerPed())continue;
        bool recent=false;
        for(auto& entry:amazingRecent_)if(entry.ped==amazingHits_[i].ped&&now-entry.time<2000)recent=true;
        if(recent)continue;
        if(effects_.Spawn(ped,samp::InvalidId,config_)) {
            // The live model hides the effect, so it is made invisible until the effect is over.
            const float duration=config_.randomEffect?5.f:(config_.variation==0?config_.styles[config_.mode]:config_.variationStyles[config_.variation-1]).duration;
            (void)duration;
            HidePed(ped,amazingHits_[i].id,config_.amazingHideSeconds);
            size_t slot=0;for(size_t j=1;j<amazingRecent_.size();++j)if(amazingRecent_[j].time<amazingRecent_[slot].time)slot=j;
            amazingRecent_[slot]={amazingHits_[i].ped,now};
            Log("Amazing effect spawned on ped %p",static_cast<void*>(ped));
        }
    }
}
#endif
#ifndef AK_AMAZING
void Plugin::WatchDeaths() {
    // Any player who dies is kept out of sight for a moment: bodies sometimes freeze in a death animation.
    if(!client_.Ready()||!config_.enabled||config_.deathHideSeconds<=0.f)return;
    static std::array<float,samp::MaxPlayers> health;
    client_.ReadAllHealth(health.data());
    for(uint16_t id=0;id<samp::MaxPlayers;++id) {
        const float value=health[id];
        if(value<0.f){deathAlive_[id]=false;continue;}
        if(value>0.f){deathAlive_[id]=true;continue;}
        if(!deathAlive_[id])continue;
        deathAlive_[id]=false;
        if(client_.IsSuppressed(id))continue;
        CPed* ped=client_.PlayerPed(id);
        if(ped&&samp::Client::ValidPed(ped))HidePed(ped,id,config_.deathHideSeconds);
    }
}
void Plugin::KillPlayer(uint16_t id,CPed* ped,float health,float armour,float damage,const char* reason) {
    const auto now=GetTickCount64();
    if(lastEffect_[id]&&now-lastEffect_[id]<2000)return;
    if(!ped||!config_.enabled||!renderer_.Initialize(GameDevice()))return;
    if(effects_.Spawn(ped,id,config_)) {
        if(!client_.SuppressPlayer(id,ped,90.f))Log("Cannot safely detach player %u",id);
        lastEffect_[id]=now;
        Log("Kill effect on player %u (%s: health %.1f armour %.1f, damage %.2f)",id,reason,health,armour,damage);
    }
}
void Plugin::ProcessSamp() {
    // The server reports health a little after each hit, so a kill is recognised in two ways: a hit that is
    // predicted to take the last health (counting my earlier hits the server has not reported yet), and a
    // victim whose reported health falls to zero shortly after one of my hits.
    std::array<GiveHit,16> hits;size_t count=0;
    {std::lock_guard<Lock> lock(giveLock_);count=giveCount_;std::copy_n(giveHits_.begin(),count,hits.begin());giveCount_=0;}
    const auto now=GetTickCount64();
    for(size_t i=0;i<count;++i) {
        uint16_t id=samp::InvalidId;CPed* ped=nullptr;
        if(hits[i].ped) {
            ped=reinterpret_cast<CPed*>(hits[i].ped);
            if(!samp::Client::ValidPed(ped)||!client_.FindId(ped,id))continue;
        } else {
            if(hits[i].victim<0||hits[i].victim>=samp::MaxPlayers||hits[i].victim==client_.LocalId())continue;
            id=static_cast<uint16_t>(hits[i].victim);ped=client_.PlayerPed(id);
        }
        if(!ped)continue;
        float health=-1.f,armour=0.f;
        const bool known=client_.ReportedVitals(id,health,armour);
        const float damage=hits[i].damage*0.33f;
        auto& track=track_[id];
        // Reported health changed: the earlier hits are now included in it.
        if(known&&std::abs(health-track.reported)>0.01f)track.pending=0.f;
        const float before=known?health-track.pending:-1.f;
        static int logged=0;
        if(logged<150)Log("Hit #%d: player %u weapon=%d damage=%.2f health=%.1f (estimated %.1f) armour=%.1f",++logged,id,hits[i].weapon,damage,health,before,armour);
        track.reported=known?health:track.reported;track.lastHit=now;track.alive=known&&health>0.f;track.pending+=damage;
        if(!known||health<=0.f)continue;
        // The kill itself is confirmed below, once the server reports the death; predicting it from stale
        // health played the effect on players that were still alive.
        (void)before;
    }
    if(count)lastAnyHit_=now;
    // Confirmation: a player I hit in the last moments whose health has just reached zero.
    if(!lastAnyHit_||now-lastAnyHit_>3500)return;
    for(uint16_t id=0;id<samp::MaxPlayers;++id) {
        auto& track=track_[id];
        if(!track.lastHit||now-track.lastHit>3000)continue;
        float health=0.f,armour=0.f;
        if(!client_.ReportedVitals(id,health,armour))continue;
        if(health>0.f){track.alive=true;continue;}
        if(!track.alive)continue;
        track.alive=false;
        if(auto* ped=client_.PlayerPed(id))KillPlayer(id,ped,health,armour,0.f,"confirmed");
    }
}
#endif
void Plugin::SetRenderHook(bool enabled) {
    void* target=reinterpret_cast<void*>(pedRenderAddress);
    if(enabled&&!renderCreated_) {
        renderCreated_=MH_CreateHook(target,reinterpret_cast<void*>(&PedRenderHook),reinterpret_cast<void**>(&originalPedRender))==MH_OK;
        if(!renderCreated_)return;
    }
    if(!renderCreated_||enabled==renderHooked_)return;
    renderHooked_=enabled?MH_EnableHook(target)==MH_OK:MH_DisableHook(target)!=MH_OK;
}
#ifndef AK_AMAZING
void Plugin::InstallBulletFallback() {
    if(bulletHooked_)return;
    void* target=reinterpret_cast<void*>(bulletAddress);
    bulletHooked_=MH_CreateHook(target,reinterpret_cast<void*>(&BulletHook),reinterpret_cast<void**>(&originalBullet))==MH_OK&&MH_EnableHook(target)==MH_OK;
}
#endif
Plugin::Plugin() {
    if(!plugin::IsGameVersion10us())return;
    instance=this;
    plugin::Events::gameProcessEvent.before+=[]{instance->Before();};
    plugin::Events::gameProcessEvent+=[]{instance->Tick();};
    plugin::Events::renderEffectsEvent+=[]{instance->DrawEffects();};
    plugin::Events::drawAfterFadeEvent+=[]{instance->DrawMenu();};
    plugin::Events::d3dLostEvent+=[]{instance->menu_.Lost();instance->renderer_.Lost();};
    plugin::Events::d3dResetEvent+=[]{instance->renderer_.Reset();instance->menu_.Reset();};
    plugin::Events::restartGameEvent+=[]{instance->client_.RestorePlayers();instance->effects_.Clear();instance->lastEffect_.fill(0);instance->hits_.fill(HitState{});
        instance->RestoreAllHidden();
    };
    plugin::Events::shutdownRwEvent+=[]{instance->Shutdown();};
}
void Plugin::Before() {if(initialized_&&!stopped_)menu_.Input();}
void Plugin::Tick() {
    if(stopped_)return;
    if(!initialized_) {
        gameThread_=GetCurrentThreadId();HMODULE self{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&OnEvent),&self);
        wchar_t file[32768]{};GetModuleFileNameW(self,file,32768);
        #ifdef AK_AMAZING
        ini_=std::filesystem::path(file).parent_path()/L"AetherKillAmazing.ini";
        SetLogPath(ini_.parent_path()/L"AetherKillAmazing.log");
#else
        ini_=std::filesystem::path(file).parent_path()/L"AetherKill.ini";
        SetLogPath(ini_.parent_path()/L"AetherKill.log");
#endif
config_.Load(ini_);
        if(!std::filesystem::exists(ini_)&&!config_.Save(ini_))Log("Cannot create AetherKill.ini");
        const auto status=MH_Initialize();minHookOwned_=status==MH_OK;
        if(status==MH_OK||status==MH_ERROR_ALREADY_INITIALIZED) {
            // The bullet and ped-render hooks are installed only when they are needed (see SetRenderHook and
            // InstallBulletFallback), so an idle plugin leaves the game's functions untouched.
        }
        Log("AetherKill build %s %s",__DATE__,__TIME__);
        Log("AetherKill: safe world detachment + swept particle collisions. %s",plugin::GetGameVersionName());
        initialized_=true;
    }
    input_.Tick(&OnMenuCommand);
    if(menuRequested_.exchange(false)) {menu_.Toggle();Log("/3dkill: menu %s",menu_.Open()?"opened":"closed");}
    const uint32_t frame=CTimer::m_FrameCounter;
    if(lastFrame_==frame)return;
    lastFrame_=frame;
    const auto now=GetTickCount64();
#ifndef AK_AMAZING
    if(!client_.Ready()&&now>=retryAt_) {client_.Initialize(&OnEvent);retryAt_=now+2000;}
    InstallGiveDamageHook();
    ProcessSamp();
    if((frame&3u)==0)WatchDeaths();
#else
    if(!client_.Ready()&&now>=retryAt_){client_.Initialize(&OnEvent,true);retryAt_=now+2000;}
    InstallGiveDamageHook();
    if((frame&3u)==0)TrackHealth();
    ProcessAmazing();
#endif
    const auto pool=client_.PoolAddress();
    if(pool_!=pool) {client_.RestorePlayers();effects_.Clear();lastEffect_.fill(0);hits_.fill(HitState{});pool_=pool;}
    std::array<samp::Event,64> pending;size_t count=0;
    {std::lock_guard<Lock> lock(pendingMutex_);count=pendingCount_;std::copy_n(pending_.begin(),count,pending.begin());pendingCount_=0;}
    for(size_t i=0;i<count;++i)Process(pending[i]);
    if(!config_.enabled){client_.RestorePlayers();effects_.Clear();}
    const float dt=CTimer::m_UserPause||CTimer::m_CodePause?0.f:Limit(CTimer::ms_fTimeStep*0.02f,0.f,0.1f,0.f);
    client_.TickSuppressed(dt);effects_.Tick(dt);
    TickHidden(dt);
    if(menu_.TakePreview()&&renderer_.Initialize(GameDevice()))effects_.Spawn(FindPlayerPed(),samp::InvalidId,config_,true);
}
void Plugin::SampleHits() {
    // CPed::m_pLastEntityDamage names who last damaged each streamed player.
    auto* local=FindPlayerPed();if(!local||!client_.Ready())return;
    const double seconds=GetTickCount64()/1000.0;
    // Until the CRemotePlayer layout is learned each lookup scans memory; keep that bounded.
    static uint16_t cursor=0;const bool learned=client_.LayoutKnown();
    for(uint16_t visited=0;visited<samp::MaxPlayers;++visited) {
        if(!learned&&visited>=4)break;
        const uint16_t id=learned?visited:static_cast<uint16_t>((cursor+visited)%samp::MaxPlayers);
        auto* ped=client_.PlayerPed(id);
        if(!ped){if(hits_[id].seen)ResetHits(hits_[id]);continue;}
        const HitSample sample{reinterpret_cast<uintptr_t>(ped->m_pLastEntityDamage),ped->m_fHealth,ped->m_fArmour,static_cast<int>(ped->m_nLastWeaponDamage)};
        // The bullet hook is precise; the damage-owner field is only a fallback when it is unavailable.
        if(!bulletHooked_)ObserveHit(hits_[id],sample,reinterpret_cast<uintptr_t>(local),seconds);
        else hits_[id].seen=true;
        for(size_t i=0;i<bulletCount_;++i) {
            if(bullets_[i].victim!=reinterpret_cast<uintptr_t>(ped))continue;
            (bullets_[i].mine?hits_[id].lastMine:hits_[id].lastOther)=bullets_[i].time;
            if(bullets_[i].mine)Log("Player %u: hit by the local player",id);
        }
    }
    if(learned)bulletCount_=0;
    if(!learned)cursor=static_cast<uint16_t>((cursor+4)%samp::MaxPlayers);
}
void Plugin::Event(const samp::Event& event) {
    if(GetCurrentThreadId()==gameThread_) {Process(event);return;}
    std::lock_guard<Lock> lock(pendingMutex_);
    if(pendingCount_<pending_.size())pending_[pendingCount_++]=event;
}
void Plugin::Process(const samp::Event& e) {
    if(!initialized_||stopped_||e.victim>=samp::MaxPlayers)return;
    if(e.kind==samp::EventKind::StreamIn||e.kind==samp::EventKind::StreamOut) {
        client_.RestorePlayer(e.victim);
        ResetHits(hits_[e.victim]);
        track_[e.victim]=Track{};
        if(e.kind==samp::EventKind::StreamIn)lastEffect_[e.victim]=0;
        return;
    }
    // Deaths are recognised from the hit itself (ProcessSamp); the death animation is no longer used.
}
void Plugin::DrawEffects() {
    // SA-MP can replace gameProcessEvent after ASI loading; render hooks still run.
    Tick();Before();
    if(!initialized_||stopped_||!config_.enabled)return;
    const uint32_t active=effects_.VariationMask();
    if(!active){renderer_.Begin(false);return;}
    for(int variation=0;variation<static_cast<int>(Variation::Count);++variation) {
        if(!(active&(1u<<static_cast<unsigned>(variation))))continue;
        const auto drawConfig=config_.RenderConfig(variation);
        renderer_.Begin(variation!=0);effects_.Draw(renderer_,drawConfig);renderer_.Render(drawConfig);
    }
}
void Plugin::DrawMenu() {
    Tick();Before();
    if(!initialized_||stopped_)return;
    if(!menu_.Open()&&!menu_.Initialized())return;
    auto* device=GameDevice();if(!device)return;
    renderer_.Initialize(device);menu_.Initialize(device);
    menu_.Draw(config_,ini_,effects_,renderer_,client_);
}
void Plugin::Shutdown() {
    if(stopped_)return;stopped_=true;
    RestoreAllHidden();
    if(giveHooked_&&giveTarget_){MH_DisableHook(reinterpret_cast<void*>(giveTarget_));MH_RemoveHook(reinterpret_cast<void*>(giveTarget_));giveHooked_=false;}
    if(renderCreated_){MH_DisableHook(reinterpret_cast<void*>(pedRenderAddress));MH_RemoveHook(reinterpret_cast<void*>(pedRenderAddress));renderHooked_=renderCreated_=false;renderHiddenCount=0;}
    if(bulletHooked_){MH_DisableHook(reinterpret_cast<void*>(bulletAddress));MH_RemoveHook(reinterpret_cast<void*>(bulletAddress));bulletHooked_=false;}
    if(initialized_){config_.Save(ini_);effects_.Clear();input_.Shutdown();menu_.Shutdown();client_.Shutdown();renderer_.Lost();if(minHookOwned_)MH_Uninitialize();}
}
static Plugin plugin;
}
