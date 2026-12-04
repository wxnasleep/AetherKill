#include "SampClient.h"
#include "Config.h"
#include <MinHook.h>
#include <CPools.h>
#include <CPed.h>
#include <CWorld.h>
#include <cstring>
#include <cmath>

namespace ak::samp {
// Only the stable first two fields of RPCParameters are used.
struct RpcParameters { const uint8_t* input; uint32_t bits; };
using RpcHandler=void(__cdecl*)(RpcParameters*);
static std::array<RpcHandler,3> originals{};
static Client::Handler notify{};
static bool minHookOwned=false;
template<class T> static T SafeRead(uintptr_t address) {
    T result{};
    __try { if(address>=0x10000) std::memcpy(&result,reinterpret_cast<void*>(address),sizeof(T)); }
    __except(EXCEPTION_EXECUTE_HANDLER) {result=T{};}
    return result;
}
static void Dispatch(unsigned slot,RpcParameters* params) {
    Event event{}; bool valid=false;
    if(params) {
        const auto rpc=SafeRead<RpcParameters>(reinterpret_cast<uintptr_t>(params));
        // SA-MP owns this memory throughout the native callback. Copy only bounded data.
        std::array<uint8_t,520> bytes{};
        const auto n=std::min<size_t>(rpc.bits/8,bytes.size());
        bool copied=false;
        __try {if(rpc.input && n) {std::memcpy(bytes.data(),rpc.input,n);copied=true;}}
        __except(EXCEPTION_EXECUTE_HANDLER) {}
        if(copied) {
            if(slot==0) valid=ParseAnimation(bytes.data(),n*8,event);
            else if(n>=2 && ReadId(bytes.data())<MaxPlayers) {
                event={slot==1?EventKind::StreamIn:EventKind::StreamOut,InvalidId,ReadId(bytes.data()),0};valid=true;
            }
        }
    }
    // Capture the posed mesh before the native callback can remove the ped.
    if(valid&&notify) notify(event);
}
template<unsigned Slot> static void __cdecl Hook(RpcParameters* p) {
    Dispatch(Slot,p);
    if(originals[Slot]) originals[Slot](p);
}
static constexpr RpcHandler hooks[]={&Hook<0>,&Hook<1>,&Hook<2>};

// CRemotePlayer::Spawn stores 100.0f into m_fReportedHealth: mov dword ptr [reg+disp32],42C80000h.
// The displacement differs between clients, and the armour field lies right before it.
static uint32_t FindReportedHealthOffset(const uint8_t* begin,size_t length) {
    uint32_t found[4]{};size_t count=0;
    __try {
        for(size_t i=0;i+10<=length;++i) {
            if(begin[i]!=0xC7||begin[i+1]<0x80||begin[i+1]>0x87||begin[i+6]!=0x00||begin[i+7]!=0x00||begin[i+8]!=0xC8||begin[i+9]!=0x42)continue;
            uint32_t disp=0;std::memcpy(&disp,begin+i+2,4);
            if(disp<0x100||disp>0x300)continue;
            bool known=false;for(size_t k=0;k<count;++k)known|=found[k]==disp;
            if(!known&&count<4)found[count++]=disp;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {return 0;}
    return count==1?found[0]:0;
}
bool Client::Initialize(Handler handler,bool lookupOnly) {
    if(ready_) return true;
    HMODULE module=nullptr;
#ifdef AK_AMAZING
    module=GetModuleHandleW(L"azmp.dll"); // Amazing Online ships its SA-MP 0.3.7 R3 client under this name
#endif
    if(!module)module=GetModuleHandleW(L"samp.dll");
    if(!module) return false;
    if(module_==module) return false; // A rejected image is never patched by repeated retries.
    module_=module;
    const auto base=reinterpret_cast<uintptr_t>(module);
    const auto dos=SafeRead<IMAGE_DOS_HEADER>(base);
    if(dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<=0||dos.e_lfanew>0x100000) {status_="Неверный PE-заголовок SA-MP";return false;}
    const auto nt=SafeRead<IMAGE_NT_HEADERS32>(base+dos.e_lfanew);
    if(nt.Signature!=IMAGE_NT_SIGNATURE||nt.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR32_MAGIC||nt.OptionalHeader.SizeOfImage>0x1000000) {
        status_="Неподдерживаемый образ SA-MP";return false;
    }
    image_={reinterpret_cast<const uint8_t*>(base),nt.OptionalHeader.SizeOfImage,static_cast<uint32_t>(base),{}};
    const auto sectionBase=base+dos.e_lfanew+offsetof(IMAGE_NT_HEADERS32,OptionalHeader)+nt.FileHeader.SizeOfOptionalHeader;
    for(unsigned i=0;i<nt.FileHeader.NumberOfSections&&i<32;++i) {
        const auto section=SafeRead<IMAGE_SECTION_HEADER>(sectionBase+i*sizeof(IMAGE_SECTION_HEADER));
        if(section.VirtualAddress<image_.size && section.Misc.VirtualSize<=image_.size-section.VirtualAddress)
            image_.sections.push_back({section.VirtualAddress,section.Misc.VirtualSize,(section.Characteristics&IMAGE_SCN_MEM_EXECUTE)!=0});
    }
    version_=VersionName(nt.OptionalHeader.AddressOfEntryPoint);
    for(const auto& section:image_.sections) {
        if(!section.executable)continue;
        const auto offset=FindReportedHealthOffset(image_.data+section.rva,section.size);
        if(offset){healthOffset_=offset;break;}
    }
    Log("Reported health field: CRemotePlayer+%X",healthOffset_);
    if(!Discover(image_,bindings_,status_)) {Log("%s: discovery rejected: %s",version_.c_str(),status_.c_str());return false;}
    const bool removalFound=DiscoverRemoval(image_,removal_);
    if(!removalFound) {
        Log("%s: native CRemotePlayer::Remove discovery rejected",version_.c_str());
        // Looking players up does not need the hiding fields; the ped member is then found by scanning.
        if(!lookupOnly) {status_="Не удалось проверить поля скрытия игрока; доступен предпросмотр";return false;}
    }
    remotePedOffset_=removalFound?removal_.ped:0xFFFFFFFF;ownerThread_=GetCurrentThreadId();
    if(lookupOnly) {
        ready_=true;status_="Готово: только поиск игроков, перехваты RPC не устанавливаются";
        Log("%s: player lookup ready (no RPC hooks) net=%08X pools=+%X players=+%X array=+%X remote=+%X localId=+%X",version_.c_str(),bindings_.netGameGlobal,bindings_.netPools,bindings_.poolsPlayers,bindings_.playerArray,bindings_.infoRemote,bindings_.localId);
        return true;
    }
    const auto init=MH_Initialize();
    if(init!=MH_OK && init!=MH_ERROR_ALREADY_INITIALIZED) {status_="Ошибка инициализации MinHook";return false;}
    minHookOwned=init==MH_OK;
    const uint32_t addresses[]={bindings_.animationRpc,bindings_.streamInRpc,bindings_.streamOutRpc};
    constexpr unsigned rpcIds[]={86,32,163};
    notify=handler;
    for(unsigned i=0;i<targets_.size();++i) {
        if(!addresses[i]) continue;
        auto target=reinterpret_cast<void*>(addresses[i]);
        const auto created=MH_CreateHook(target,reinterpret_cast<void*>(hooks[i]),reinterpret_cast<void**>(&originals[i]));
        if(created!=MH_OK) {Log("RPC %u hook failed: %s",rpcIds[i],MH_StatusToString(created));continue;}
        if(MH_EnableHook(target)!=MH_OK) {MH_RemoveHook(target);originals[i]=nullptr;continue;}
        targets_[i]=target;
    }
    if(!targets_[0]) {Shutdown();status_="Не удалось установить обработчик RPC 86";return false;}
    ready_=true;
    status_=targets_[1]&&targets_[2]?"Готово: анимации, скрытие из мира и события игроков проверены":"Готово: анимации и скрытие из мира проверены";
    Log("%s: RPC86=%08X RPC32=%08X RPC163=%08X net=%08X pools=+%X players=+%X array=+%X remote=+%X localId=+%X",version_.c_str(),bindings_.animationRpc,bindings_.streamInRpc,bindings_.streamOutRpc,bindings_.netGameGlobal,bindings_.netPools,bindings_.poolsPlayers,bindings_.playerArray,bindings_.infoRemote,bindings_.localId);
    Log("Remote layout: ped=+%X state=+%X labels=+%X; destructive removal disabled",removal_.ped,removal_.state,removal_.labels);
    return true;
}
void Client::Shutdown() {
    RestorePlayers();
    notify=nullptr;
    for(size_t i=0;i<targets_.size();++i) if(targets_[i]) {
        MH_DisableHook(targets_[i]);MH_RemoveHook(targets_[i]);targets_[i]=nullptr;originals[i]=nullptr;
    }
    if(minHookOwned) {MH_Uninitialize();minHookOwned=false;}
    ready_=false;
}
uint32_t Client::PoolAddress() const {
    if(!ready_) return 0;
    const auto net=SafeRead<uint32_t>(bindings_.netGameGlobal);if(!net) return 0;
    const auto pools=SafeRead<uint32_t>(net+bindings_.netPools);if(!pools) return 0;
    return SafeRead<uint32_t>(pools+bindings_.poolsPlayers);
}
uint16_t Client::LocalId() const {
    const auto pool=PoolAddress();if(!pool) return InvalidId;
    const auto id=SafeRead<uint16_t>(pool+bindings_.localId);return id<MaxPlayers?id:InvalidId;
}
uint32_t Client::RemoteAddress(uint16_t id) const {
    const auto pool=PoolAddress();if(!pool||id>=MaxPlayers||id==LocalId())return 0;
    const auto info=SafeRead<uint32_t>(pool+bindings_.playerArray+id*4);
    return info?SafeRead<uint32_t>(info+bindings_.infoRemote):0;
}
static bool SetLabels(uint32_t remote,const RemovalBindings& layout,int value);
bool Client::DrawLabels(uint16_t id,int& value) const {
    const auto remote=RemoteAddress(id);if(!remote)return false;
    // The field moves between clients (R1 +B3, R3 +10); use the discovered offset when there is one.
    value=SafeRead<int>(remote+(removal_.labels?removal_.labels:0x10));return true;
}
bool Client::SetDrawLabels(uint16_t id,int value) const {
    const auto remote=RemoteAddress(id);if(!remote)return false;
    if(removal_.labels)return SetLabels(remote,removal_,value);
    __try{*reinterpret_cast<int*>(remote+0x10)=value;return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void Client::ReadAllHealth(float* health) const {
    for(uint16_t i=0;i<MaxPlayers;++i)health[i]=-1.f;
    if(!ready_)return;
    const auto pool=PoolAddress();if(!pool)return;
    const auto local=LocalId();
    for(uint16_t id=0;id<MaxPlayers;++id) {
        if(id==local)continue;
        const auto info=SafeRead<uint32_t>(pool+bindings_.playerArray+id*4);if(!info)continue;
        const auto remote=SafeRead<uint32_t>(info+bindings_.infoRemote);if(!remote)continue;
        const float value=SafeRead<float>(remote+healthOffset_);
        if(std::isfinite(value)&&value>=0.f&&value<=10000.f)health[id]=value;
    }
}
bool Client::FindId(CPed* ped,uint16_t& id) const {
    for(uint16_t i=0;i<MaxPlayers;++i)if(PlayerPed(i)==ped){id=i;return true;}
    return false;
}
bool Client::ReportedVitals(uint16_t id,float& health,float& armour) const {
    const auto remote=RemoteAddress(id);if(!remote)return false;
    health=SafeRead<float>(remote+healthOffset_);armour=SafeRead<float>(remote+healthOffset_-4);
    return std::isfinite(health)&&health>=0.f&&health<=10000.f&&std::isfinite(armour);
}
static bool SetLabels(uint32_t remote,const RemovalBindings& layout,int value) {
    __try {return WriteDrawLabels(reinterpret_cast<void*>(remote),0x400,layout,value);}
    __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
static bool WorldCall(uint32_t function,uint32_t wrapper) {
    __try {reinterpret_cast<void(__thiscall*)(void*)>(function)(reinterpret_cast<void*>(wrapper));return true;}
    __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
bool Client::SameOwner(const Suppressed& entry,CPed* ped) const {
    return PoolAddress()==entry.pool&&RemoteAddress(entry.id)==entry.remote&&
        SafeRead<uint32_t>(entry.remote+removal_.ped)==entry.wrapper&&
        SafeRead<CPed*>(entry.wrapper+0x40)==ped;
}
bool Client::ApplySuppression(const Suppressed& entry,CPed* ped) {
    // Keep both SA-MP pointers and the remote state valid for subsequent RPCs.
    // ScrAttachObjectToPlayer in R3 dereferences m_pPed without a null check.
    if(!SetLabels(entry.remote,removal_,0))return false;
    ped->bIsVisible=false;ped->bUsesCollision=false;
    return !ped->m_pMovingList||WorldCall(entry.world.remove,entry.wrapper);
}
bool Client::SuppressPlayer(uint16_t id,CPed* ped,float restoreAfter) {
    if(!ready_||GetCurrentThreadId()!=ownerThread_||!ValidPed(ped)||PlayerPed(id)!=ped)return false;
    for(auto& entry:suppressed_)if(entry.id==id&&SameOwner(entry,ped)&&entry.handle==CPools::GetPedRef(ped)) {
        entry.age=0;entry.restoreAfter=std::max(12.f,restoreAfter);
        if(ApplySuppression(entry,ped))return true;
        RestorePlayer(id);return false;
    }
    RestorePlayer(id);
    const auto remote=RemoteAddress(id);if(!remote)return false;
    const auto wrapper=SafeRead<uint32_t>(remote+removal_.ped);
    if(!wrapper||SafeRead<CPed*>(wrapper+0x40)!=ped)return false;
    WorldBindings world{};
    if(!ReadWorldMethods(image_,SafeRead<uint32_t>(wrapper),world)) {
        Log("Player %u: cannot verify non-destructive world methods",id);return false;
    }
    const auto& position=ped->GetPosition();
    suppressed_.push_back({id,PoolAddress(),remote,wrapper,CPools::GetPedRef(ped),world,ped->m_pRwClump,ped->m_nModelIndex,
        ped->bIsVisible,ped->bUsesCollision,ped->m_pMovingList!=nullptr,ped->m_fHealth<=0,SafeRead<int>(remote+removal_.labels),
        {position.x,position.y,position.z},0,std::max(12.f,restoreAfter)});
    if(!ApplySuppression(suppressed_.back(),ped)){RestoreAt(suppressed_.size()-1);return false;}
    Log("Player %u: detached from world, collision and labels disabled; RPC ped retained",id);return true;
}
void Client::RestoreAt(size_t index) {
    const auto entry=suppressed_[index];
    // A skin/respawn can replace the GTA ped while keeping the same remote.
    if(PoolAddress()==entry.pool&&RemoteAddress(entry.id)==entry.remote)
        SetLabels(entry.remote,removal_,entry.labels);
    auto* ped=CPools::ms_pPedPool?CPools::GetPed(entry.handle):nullptr;
    if(ValidPed(ped)&&SameOwner(entry,ped)) {
        if(entry.inWorld&&!ped->m_pMovingList)WorldCall(entry.world.add,entry.wrapper);
        ped->bIsVisible=entry.visible;ped->bUsesCollision=entry.collision;
    }
    suppressed_.erase(suppressed_.begin()+index);
}
void Client::RestorePlayer(uint16_t id) {
    for(size_t i=0;i<suppressed_.size();)if(suppressed_[i].id==id)RestoreAt(i);else++i;
}
void Client::RestorePlayers() {while(!suppressed_.empty())RestoreAt(suppressed_.size()-1);}
void Client::TickSuppressed(float seconds) {
    if(!ready_||GetCurrentThreadId()!=ownerThread_)return;
    for(size_t i=0;i<suppressed_.size();) {
        auto& entry=suppressed_[i];entry.age+=seconds;
        auto* ped=CPools::ms_pPedPool?CPools::GetPed(entry.handle):nullptr;
        if(!ValidPed(ped)||!SameOwner(entry,ped)){RestoreAt(i);continue;}
        const auto& position=ped->GetPosition();
        const float x=position.x-entry.position[0],y=position.y-entry.position[1],z=position.z-entry.position[2];
        // The game ped always holds 1000 health; the server-reported value says whether the player died and
        // whether they have spawned again. A hit that did not kill is released after a short grace period.
        float health=0,armour=0;
        const bool known=ReportedVitals(entry.id,health,armour);
        if(known&&health<=0)entry.seenDead=true;
        // Back in the world after the respawn, or still alive well after the hit (the hit did not kill).
        const bool spawned=known&&health>0&&((entry.seenDead&&entry.age>1.0f)||entry.age>8.f);
        if(ped->m_pRwClump!=entry.clump||ped->m_nModelIndex!=entry.model||x*x+y*y+z*z>400.f||
            spawned||entry.age>entry.restoreAfter||!ApplySuppression(entry,ped)) {
            RestoreAt(i);continue;
        }
        ++i;
    }
}
bool Client::ValidPed(CPed* ped) {
    auto* pool=CPools::ms_pPedPool;if(!ped||!pool||!pool->m_pObjects||pool->m_nSize<=0) return false;
    const auto address=reinterpret_cast<uintptr_t>(ped),begin=reinterpret_cast<uintptr_t>(pool->m_pObjects);
    const auto stride=sizeof(*pool->m_pObjects);
    if(address<begin || address-begin>=stride*static_cast<size_t>(pool->m_nSize) || (address-begin)%stride) return false;
    return pool->GetAt(static_cast<int>((address-begin)/stride))==ped;
}
CPed* Client::PlayerPed(uint16_t id) const {
    const auto pool=PoolAddress();if(!pool||id>=MaxPlayers||id==LocalId()) return nullptr;
    const auto info=SafeRead<uint32_t>(pool+bindings_.playerArray+id*4);if(!info) return nullptr;
    const auto remote=SafeRead<uint32_t>(info+bindings_.infoRemote);if(!remote) return nullptr;
    const auto resolve=[&](uint32_t offset)->CPed* {
        const auto wrapper=SafeRead<uint32_t>(remote+offset);if(!wrapper) return nullptr;
        const auto vtable=SafeRead<uint32_t>(wrapper);
        if(!image_.Contains(vtable,4) || image_.Executable(vtable) || !image_.Executable(SafeRead<uint32_t>(vtable))) return nullptr;
        // CEntity::m_pGameEntity from the provided SAMP-API, common to the six clients.
        auto* ped=SafeRead<CPed*>(wrapper+0x40);return ValidPed(ped)?ped:nullptr;
    };
    // Once the layout is known, a null result simply means the player is not streamed in.
    if(remotePedOffset_!=0xFFFFFFFF) return resolve(remotePedOffset_);
    CPed* found=nullptr;uint32_t member=0;
    // Packed classes can put pointer fields at unaligned offsets.
    for(uint32_t offset=0;offset<0x400;++offset) if(auto* ped=resolve(offset)) {
        if(found&&found!=ped) return nullptr;
        found=ped;member=offset;
    }
    if(found) {remotePedOffset_=member;Log("CRemotePlayer::ped resolved at +%X",member);}
    return found;
}
}
