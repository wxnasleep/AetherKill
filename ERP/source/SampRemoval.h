#pragma once
#include "SampDiscovery.h"
#include <hde/hde32.h>
#include <algorithm>

namespace ak::samp {
struct RemovalBindings {
    // The destructive Remove address is deliberately never retained or called.
    uint32_t ped{},state{},labels{};
};
inline bool WriteDrawLabels(void* remote,size_t bytes,const RemovalBindings& layout,int value) {
    if(!remote||bytes<sizeof(value)||layout.labels>bytes-sizeof(value))return false;
    const auto overlaps=[&](uint32_t offset,uint32_t count){return layout.labels<offset+count&&offset<layout.labels+sizeof(value);};
    if(overlaps(layout.ped,4)||overlaps(layout.state,1))return false;
    std::memcpy(static_cast<uint8_t*>(remote)+layout.labels,&value,sizeof(value));return true;
}
struct WorldBindings {uint32_t add{},remove{};};
inline bool WorldBridge(const Image& im,uint32_t address,uint32_t target) {
    constexpr uint8_t prefix[]={0x55,0x8B,0xEC,0x53,0xFF,0x75,0x08,0xBB};
    return im.Executable(address)&&im.Contains(address,18)&&
        !std::memcmp(im.data+address-im.base,prefix,sizeof(prefix))&&
        im.Read<uint32_t>(address+8)==target&&im.Read<uint16_t>(address+12)==0xD3FF;
}
inline bool ReadWorldMethods(const Image& im,uint32_t vtable,WorldBindings& out) {
    if(!im.Contains(vtable,12)||im.Executable(vtable))return false;
    const auto add=im.Read<uint32_t>(vtable+4),remove=im.Read<uint32_t>(vtable+8);
    // CEntity::Remove detaches the GTA entity from CWorld. Unlike
    // CRemotePlayer::Remove it neither destroys nor nulls the network ped.
    constexpr uint8_t removePrefix[]={0x8B,0x41,0x40,0x85,0xC0,0x74,0x18,
        0x81,0x38,0x40,0x3C,0x86,0,0x74,0x10,0x8B,0x88,0xB4,0,0,0,
        0x85,0xC9,0x74,0x06,0x50,0xE8};
    constexpr uint8_t addPrefix[]={0x83,0xEC,0x58,0x56,0x8B,0xF1,0x8B,0x46,0x40,0x85,0xC0,
        0x0F,0x84,0xB9,0,0,0,0x81,0x38,0x40,0x3C,0x86,0,0x0F,0x84,0xAD,0,0,0,
        0x8B,0x88,0xB4,0,0,0,0x85,0xC9,0x0F,0x85,0x9F,0,0,0};
    constexpr uint8_t addCall[]={0x8B,0x46,0x40,0x50,0xE8};
    constexpr uint8_t addTail[]={0x5F,0x5B,0x5E,0x83,0xC4,0x58,0xC3};
    if(!im.Executable(add)||!im.Executable(remove)||!im.Contains(add,207)||!im.Contains(remove,32)||
        std::memcmp(im.data+remove-im.base,removePrefix,sizeof(removePrefix))||im.Read<uint8_t>(remove+31)!=0xC3||
        std::memcmp(im.data+add-im.base,addPrefix,sizeof(addPrefix))||
        std::memcmp(im.data+add-im.base+157,addCall,sizeof(addCall))||
        std::memcmp(im.data+add-im.base+200,addTail,sizeof(addTail)))return false;
    if(!WorldBridge(im,remove+31+im.Read<uint32_t>(remove+27),0x563280)||
        !WorldBridge(im,add+166+im.Read<uint32_t>(add+162),0x563220))return false;
    out={add,remove};return true;
}
inline uint32_t RemovalDisplacement(const hde32s& d) {
    return d.flags&F_DISP32?d.disp.disp32:d.flags&F_DISP8?d.disp.disp8:0;
}
inline bool RemovalMember(const hde32s& d) {
    return d.modrm_mod!=3&&d.modrm_rm==6;
}
inline bool ReadRemoval(const Image& im,uint32_t address,RemovalBindings& out) {
    uint32_t p=address;
    const auto take=[&](hde32s& d) {
        if(!im.Contains(p,16)||!im.Executable(p)||!hde32_disasm(im.data+(p-im.base),&d)||(d.flags&F_ERROR))return false;
        p+=d.len;return true;
    };
    hde32s d{};
    if(!take(d)||d.opcode!=0x56||!take(d)||d.opcode!=0x8B||d.modrm!=0xF1)return false;
    if(!take(d)||d.opcode!=0x83||d.modrm_reg!=7||!RemovalMember(d)||d.imm.imm8!=0)return false;
    const auto ped=RemovalDisplacement(d);if(ped>=0x400)return false;
    if(!take(d)||d.opcode!=0x74)return false;
    const uint32_t skip=p+static_cast<int8_t>(d.imm.imm8);
    if(!take(d)||d.opcode!=0xE8||!im.Executable(p+static_cast<int32_t>(d.imm.imm32)))return false;
    if(!take(d)||d.opcode!=0x8B||d.modrm_reg!=0||!RemovalMember(d)||RemovalDisplacement(d)!=ped)return false;
    if(!take(d)||d.opcode!=0x8B||d.modrm!=0x0D||!im.Contains(d.disp.disp32,4)||im.Executable(d.disp.disp32))return false;
    if(!take(d)||d.opcode!=0x50||!take(d)||d.opcode!=0xE8)return false;
    const uint32_t destroy=p+static_cast<int32_t>(d.imm.imm32);
    if(!im.Executable(destroy)||!im.Contains(destroy,64))return false;
    // CGame::DeletePed invokes the wrapper's deleting virtual destructor.
    constexpr uint8_t deleting[]={0x6A,0x01,0xFF,0x10};
    const auto first=im.data+(destroy-im.base),last=first+64;
    if(std::search(first,last,std::begin(deleting),std::end(deleting))==last)return false;
    if(!take(d)||d.opcode!=0xC7||d.modrm_reg!=0||!RemovalMember(d)||RemovalDisplacement(d)!=ped||d.imm.imm32!=0||p!=skip)return false;
    if(!take(d)||d.opcode!=0xC6||d.modrm_reg!=0||!RemovalMember(d)||d.imm.imm8!=0)return false;
    const auto state=RemovalDisplacement(d);
    if(!take(d)||d.opcode!=0xC7||d.modrm_reg!=0||!RemovalMember(d)||d.imm.imm32!=1)return false;
    const auto labels=RemovalDisplacement(d);
    if(state>=0x400||labels>=0x400||state==ped||labels==ped||state==labels)return false;
    if(!take(d)||d.opcode!=0x5E||!take(d)||d.opcode!=0xC3)return false;
    out={ped,state,labels};return true;
}
inline bool DiscoverRemoval(const Image& im,RemovalBindings& out) {
    RemovalBindings found{};bool matched=false;
    for(auto section:im.sections)if(section.executable&&section.rva<im.size) {
        const auto size=std::min(section.size,im.size-section.rva);if(size<64)continue;
        for(uint32_t i=section.rva;i<=section.rva+size-64;++i) {
            if(im.data[i]!=0x56||im.data[i+1]!=0x8B||im.data[i+2]!=0xF1)continue;
            RemovalBindings candidate{};
            if(!ReadRemoval(im,im.base+i,candidate))continue;
            if(matched)return false;
            found=candidate;matched=true;
        }
    }
    if(!matched)return false;out=found;return true;
}
}
