#include "SampDiscovery.h"
#include <hde/hde32.h>
#include <algorithm>
#include <set>

namespace ak::samp {
bool Image::Executable(uint32_t a) const {
    if (!Contains(a)) return false;
    const auto rva=a-base;
    for (auto s:sections) if(s.executable && rva>=s.rva && rva-s.rva<s.size) return true;
    return false;
}
const char* VersionName(uint32_t ep) {
    switch(ep) {
    case 0x31DF13:return "SA-MP 0.3.7 R1";
    case 0x3195DD:return "SA-MP 0.3.7 R2";
    case 0xCC4D0:return "SA-MP 0.3.7 R3-1";
    case 0xCBCB0:return "SA-MP 0.3.7 R4";
    case 0xCBC90:return "SA-MP 0.3.7 R5-1";
    case 0xFDB60:return "SA-MP 0.3.DL R1";
    default:return "Неизвестная SA-MP (поиск по структуре кода)";
    }
}
static uint32_t Displacement(const hde32s& d) {
    return d.flags&F_DISP32 ? d.disp.disp32 : d.flags&F_DISP8 ? d.disp.disp8 : 0;
}
static bool Decode(const Image& im,uint32_t a,hde32s& d) {
    return im.Contains(a,16) && hde32_disasm(im.data+a-im.base,&d)>0 && !(d.flags&F_ERROR);
}
static bool Member(const hde32s& d,unsigned base) {
    return d.opcode==0x8B && d.modrm_mod!=3 && d.modrm_rm==base && d.modrm_rm!=4;
}
static uint32_t FindRpc(const Image& im,uint32_t id,bool* ambiguous=nullptr) {
    std::set<uint32_t> matches;
    for(auto s:im.sections) if(s.executable && s.rva<im.size && std::min(s.size,im.size-s.rva)>=18) {
        const uint32_t end=s.rva+std::min(s.size,im.size-s.rva)-18;
        for(uint32_t i=s.rva;i<=end;++i) {
            const auto a=im.base+i;
            // RegisterAsRemoteProcedureCall(&id, callback), vtable slot 22.
            if(im.data[i]!=0x68 || im.data[i+5]!=0x68) continue;
            const auto fn=im.Read<uint32_t>(a+1), idPtr=im.Read<uint32_t>(a+6);
            if(!im.Executable(fn) || !im.Contains(idPtr,4) || im.Executable(idPtr) || im.Read<uint32_t>(idPtr)!=id) continue;
            bool registration=false;
            for(uint32_t j=10;j<=15;++j)
                if(im.data[i+j]==0xFF && (im.data[i+j+1]&0xF8)==0x50 && im.data[i+j+2]==0x58) registration=true;
            if(registration) matches.insert(fn);
        }
    }
    if(ambiguous)*ambiguous=matches.size()>1;
    return matches.size()==1 ? *matches.begin() : 0;
}
static uint32_t FindAnimation(const Image& im) {
    // R1 protects RPC registration, but its ApplyAnimation decoder remains native.
    // Require its entry and both 256-byte string buffers, not a version-specific RVA.
    const uint8_t entry[]={0x55,0x8B,0xEC,0x83,0xE4,0xF8,0x6A,0xFF};
    const uint8_t buffers[]={0x33,0xC0,0xB9,0x40,0,0,0,0x8D,0xBC,0x24,0x30,1,0,0,0xF3,0xAB,
        0x6A,1,0xB9,0x40,0,0,0,0x8D,0xBC,0x24,0x34,2,0,0,0xF3,0xAB};
    const uint8_t stringRead[]={0x0F,0xB6,0x54,0x24,0x06,0x52,0x8D,0x84,0x24,0x34,1,0,0,0x50,0x8D,0x4C,0x24,0x20,0xE8};
    std::set<uint32_t> matches;
    for(auto s:im.sections)if(s.executable&&s.rva<im.size&&std::min(s.size,im.size-s.rva)>=512) {
        const auto end=s.rva+std::min(s.size,im.size-s.rva)-512;
        for(uint32_t i=s.rva;i<=end;++i) {
            if(std::memcmp(im.data+i,entry,sizeof(entry)))continue;
            const auto first=im.data+i,last=first+256;
            if(std::search(first,last,std::begin(buffers),std::end(buffers))!=last&&
                std::search(first,last,std::begin(stringRead),std::end(stringRead))!=last)matches.insert(im.base+i);
        }
    }
    return matches.size()==1?*matches.begin():0;
}
static bool FindAnimationPools(const Image& im,Bindings& b) {
    for(uint32_t p=b.animationRpc;p-b.animationRpc<768;) {
        hde32s d{};if(!Decode(im,p,d))break;
        if(d.opcode==0xC3||d.opcode==0xC2)break;
        uint32_t global=0;unsigned reg=8;
        if(d.opcode==0xA1){global=im.Read<uint32_t>(p+1);reg=0;}
        if(d.opcode==0x8B&&d.modrm_mod==0&&d.modrm_rm==5){global=d.disp.disp32;reg=d.modrm_reg;}
        if(reg<8&&im.Contains(global,4)&&!im.Executable(global)) {
            for(uint32_t q=p+d.len;q-p<48;) {
                hde32s e{},f{};if(!Decode(im,q,e))break;
                if(Member(e,reg)&&Displacement(e)>0x100&&Displacement(e)<0x2000&&
                    Decode(im,q+e.len,f)&&Member(f,e.modrm_reg)&&Displacement(f)<64) {
                    const unsigned poolReg=f.modrm_reg;
                    for(uint32_t r=q+e.len+f.len;r-q<80;) {
                        hde32s local{};if(!Decode(im,r,local))break;
                        if(Member(local,poolReg)&&local.p_66&&Displacement(local)<0x4000) {
                            b.netGameGlobal=global;b.netPools=Displacement(e);b.poolsPlayers=Displacement(f);
                            b.localId=Displacement(local);return true;
                        }
                        if(local.opcode==0xC3||local.opcode==0xC2)break;
                        r+=local.len;
                    }
                }
                q+=e.len;
            }
        }
        p+=d.len;
    }
    return false;
}
static bool FindPools(const Image& im,Bindings& b) {
    std::set<uint32_t> localIds;
    unsigned poolReg=8;
    for(uint32_t p=b.deathRpc;p<b.deathRpc+180;) {
        hde32s d{},e{},f{};
        if(!Decode(im,p,d)) return false;
        unsigned reg=8; uint32_t global=0;
        if(d.opcode==0xA1) {reg=0;global=im.Read<uint32_t>(p+1);}
        if(d.opcode==0x8B && d.modrm_mod==0 && d.modrm_rm==5) {reg=d.modrm_reg;global=d.disp.disp32;}
        if(reg<8 && im.Contains(global,4) && !im.Executable(global) && Decode(im,p+d.len,e) && Member(e,reg)
            && Decode(im,p+d.len+e.len,f) && Member(f,e.modrm_reg)
            && Displacement(e)>0x100 && Displacement(e)<0x2000 && Displacement(f)<64) {
            b.netGameGlobal=global; b.netPools=Displacement(e); b.poolsPlayers=Displacement(f); poolReg=f.modrm_reg; break;
        }
        p+=d.len;
    }
    if(poolReg==8) return false;
    // The invalid-victim branch returns before the useful local-ID comparisons.
    // Follow both sides of conditional branches, rather than stopping at the first RET.
    std::vector<uint32_t> work{b.deathRpc};std::set<uint32_t> visited;
    const auto inFunction=[&](uint32_t a){return a>=b.deathRpc&&a-b.deathRpc<4096&&im.Executable(a);};
    while(!work.empty()&&visited.size()<1024) {
        uint32_t p=work.back();work.pop_back();
        while(inFunction(p)&&visited.size()<1024&&visited.insert(p).second) {
            hde32s d{};if(!Decode(im,p,d))break;
            if((d.opcode==0x3B||d.opcode==0x39)&&d.p_66&&d.modrm_mod!=3&&d.modrm_rm==poolReg&&Displacement(d)<0x4000)
                localIds.insert(Displacement(d));
            if(d.opcode==0xC3||d.opcode==0xC2)break;
            const uint32_t next=p+d.len;
            if(d.opcode==0xE9||d.opcode==0xEB) {
                p=next+(d.opcode==0xEB?static_cast<int8_t>(d.imm.imm8):static_cast<int32_t>(d.imm.imm32));continue;
            }
            if((d.opcode>=0x70&&d.opcode<=0x7F)||(d.opcode==0x0F&&d.opcode2>=0x80&&d.opcode2<=0x8F)) {
                const uint32_t target=next+(d.opcode==0x0F?static_cast<int32_t>(d.imm.imm32):static_cast<int8_t>(d.imm.imm8));
                if(inFunction(target))work.push_back(target);
            }
            p=next;
        }
    }
    if(localIds.size()!=1) return false;
    b.localId=*localIds.begin(); return true;
}
static bool FindPlayers(const Image& im,Bindings& b) {
    std::set<std::pair<uint32_t,uint32_t>> matches;
    const uint8_t start[]={0x66,0x8B,0x44,0x24,0x04};
    for(auto s:im.sections) if(s.executable && s.rva<im.size && std::min(s.size,im.size-s.rva)>=80) {
        const auto end=s.rva+std::min(s.size,im.size-s.rva)-80;
        for(uint32_t i=s.rva;i<=end;++i) {
            if(std::memcmp(im.data+i,start,sizeof(start))) continue;
            bool limit=false, array=false,remote=false,returns=false;
            uint32_t arrayOffset=0, remoteOffset=0;unsigned pointerReg=8;
            for(uint32_t p=im.base+i;p<im.base+i+64;) {
                hde32s d{}; if(!Decode(im,p,d)) break;
                if(d.opcode==0x3D && d.p_66 && d.imm.imm16==1004) limit=true;
                if(d.opcode==0x8B && d.modrm_rm==4 && d.modrm_mod!=3 && d.sib_base==1 && d.sib_index!=4 && d.sib_scale==2) {
                    arrayOffset=Displacement(d); array=arrayOffset<0x4000;pointerReg=d.modrm_reg;
                } else if(array && Member(d,pointerReg) && d.modrm_reg==0 && Displacement(d)<=64) {
                    remoteOffset=Displacement(d);remote=true;
                }
                if(d.opcode==0xC2) {returns=d.imm.imm16==4; break;}
                if(d.opcode==0xC3) break;
                p+=d.len;
            }
            if(limit&&array&&remote&&returns) matches.emplace(arrayOffset,remoteOffset);
        }
    }
    if(matches.size()!=1) return false;
    b.playerArray=matches.begin()->first; b.infoRemote=matches.begin()->second; return true;
}
bool Discover(const Image& im,Bindings& out,std::string& error) {
    Bindings b{};
    bool ambiguous=false;
    b.animationRpc=FindRpc(im,86,&ambiguous);
    if(ambiguous){error="Неоднозначная регистрация RPC 86";return false;}
    if(!b.animationRpc)b.animationRpc=FindAnimation(im);
    if(!b.animationRpc){error="Не удалось однозначно проверить обработчик анимаций RPC 86";return false;}
    b.deathRpc=FindRpc(im,55);
    if(!(b.deathRpc&&FindPools(im,b))&&!FindAnimationPools(im,b)) {error="Не удалось проверить цепочку пула игроков и локальный ID";return false;}
    if(!FindPlayers(im,b)) {error="Не удалось однозначно проверить структуру CPlayerPool::GetPlayer";return false;}
    b.worldDeathRpc=FindRpc(im,166);
    b.streamInRpc=FindRpc(im,32); b.streamOutRpc=FindRpc(im,163);
    out=b; error.clear();return true;
}
}
