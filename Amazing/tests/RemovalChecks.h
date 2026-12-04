#pragma once
#include "SampRemoval.h"

inline std::vector<uint8_t> RemovalFixture(bool r3=false) {
    std::vector<uint8_t> bytes(0x6000);
    const uint8_t entry[]={0x56,0x8B,0xF1,0x83,0x3E,0,0x74,0x19,0xE8,0,0,0,0,
        0x8B,0x06,0x8B,0x0D,0,0,0,0,0x50,0xE8,0,0,0,0,0xC7,0x06,0,0,0,0};
    // CRemotePlayer::Remove field stores taken from the actual R1/R3 bodies.
    const uint8_t r1Fields[]={0xC6,0x46,0x09,0,0xC7,0x86,0xB3,0,0,0,1,0,0,0,0x5E,0xC3};
    const uint8_t r3Fields[]={0xC6,0x86,0x0A,1,0,0,0,0xC7,0x46,0x10,1,0,0,0,0x5E,0xC3};
    std::memcpy(bytes.data()+0x1000,entry,sizeof(entry));
    std::memcpy(bytes.data()+0x1000+sizeof(entry),r3?r3Fields:r1Fields,sizeof(r1Fields));
    const auto write=[&](uint32_t offset,uint32_t value){std::memcpy(bytes.data()+offset,&value,4);};
    write(0x1009,0x1800-0x100D);write(0x1011,0x10005000);write(0x1017,0x1900-0x101B);
    bytes[0x1800]=0xC3;
    const uint8_t destroy[]={0x6A,0x01,0xFF,0x10,0xC2,0x04,0};
    std::memcpy(bytes.data()+0x1900,destroy,sizeof(destroy));return bytes;
}
inline std::vector<uint8_t> WorldFixture() {
    auto bytes=RemovalFixture();
    const auto write=[&](uint32_t offset,uint32_t value){std::memcpy(bytes.data()+offset,&value,4);};
    write(0x5000,0x10001000);write(0x5004,0x10002000);write(0x5008,0x10002100);
    const uint8_t add[]={0x83,0xEC,0x58,0x56,0x8B,0xF1,0x8B,0x46,0x40,0x85,0xC0,
        0x0F,0x84,0xB9,0,0,0,0x81,0x38,0x40,0x3C,0x86,0,0x0F,0x84,0xAD,0,0,0,
        0x8B,0x88,0xB4,0,0,0,0x85,0xC9,0x0F,0x85,0x9F,0,0,0};
    const uint8_t remove[]={0x8B,0x41,0x40,0x85,0xC0,0x74,0x18,0x81,0x38,0x40,0x3C,0x86,0,
        0x74,0x10,0x8B,0x88,0xB4,0,0,0,0x85,0xC9,0x74,0x06,0x50,0xE8};
    const uint8_t call[]={0x8B,0x46,0x40,0x50,0xE8},tail[]={0x5F,0x5B,0x5E,0x83,0xC4,0x58,0xC3};
    std::memcpy(bytes.data()+0x2000,add,sizeof(add));std::memcpy(bytes.data()+0x2100,remove,sizeof(remove));
    std::memcpy(bytes.data()+0x209D,call,sizeof(call));std::memcpy(bytes.data()+0x20C8,tail,sizeof(tail));
    write(0x20A2,0x2300-0x20A6);write(0x211B,0x2400-0x211F);bytes[0x211F]=0xC3;
    const uint8_t bridge[]={0x55,0x8B,0xEC,0x53,0xFF,0x75,0x08,0xBB,0,0,0,0,0xFF,0xD3,0x5B,0x5D,0xC3};
    std::memcpy(bytes.data()+0x2300,bridge,sizeof(bridge));std::memcpy(bytes.data()+0x2400,bridge,sizeof(bridge));
    write(0x2308,0x563220);write(0x2408,0x563280);return bytes;
}
inline bool FindWorldMethodsForTest(const ak::samp::Image& image,ak::samp::WorldBindings& world) {
    for(auto section:image.sections)if(!section.executable&&section.rva<image.size) {
        const auto size=std::min(section.size,image.size-section.rva);
        if(size<12)continue;
        for(uint32_t p=section.rva;p<=section.rva+size-12;p+=4)
            if(ak::samp::ReadWorldMethods(image,image.base+p,world))return true;
    }
    return false;
}
template<class Check> void RunRemovalChecks(Check check) {
    using namespace ak::samp;
    const auto view=[](const std::vector<uint8_t>& b){return Image{b.data(),static_cast<uint32_t>(b.size()),0x10000000,{{0x1000,0x3000,true},{0x5000,0x1000,false}}};};
    RemovalBindings binding{};
    auto r1=RemovalFixture();
    check(DiscoverRemoval(view(r1),binding)&&binding.ped==0&&binding.state==9&&binding.labels==0xB3,"Native R1 ownership fields are verified without exposing a destructive function");
    const auto r3=RemovalFixture(true);
    check(DiscoverRemoval(view(r3),binding)&&binding.state==0x10A&&binding.labels==0x10,"Native R3 removal adapts to different remote-player fields");
    auto missing=r1;missing[0x1000]=0x90;
    check(!DiscoverRemoval(view(missing),binding),"Missing native remote removal is rejected");
    auto unsafe=r1;unsafe[0x1900]=0x90;
    check(!DiscoverRemoval(view(unsafe),binding),"Removal must call a validated deleting destructor");
    auto duplicate=r1;std::memcpy(duplicate.data()+0x2000,r1.data()+0x1000,49);
    const uint32_t reset=0x1800u-0x200Du,destroy=0x1900u-0x201Bu;
    std::memcpy(duplicate.data()+0x2009,&reset,4);std::memcpy(duplicate.data()+0x2017,&destroy,4);
    check(!DiscoverRemoval(view(duplicate),binding),"Ambiguous native remote removal is rejected");
    auto corrupt=r1;corrupt[0x1007]=0x18;
    check(!DiscoverRemoval(view(corrupt),binding),"Removal's no-ped branch must skip exactly past destruction");
    auto worldBytes=WorldFixture();WorldBindings world{};
    check(ReadWorldMethods(view(worldBytes),0x10005000,world)&&world.add==0x10002000&&world.remove==0x10002100,"World detach and re-add use non-destructive virtual methods");
    auto destructor=worldBytes;const uint32_t deleting=0x10001000;std::memcpy(destructor.data()+0x5008,&deleting,4);
    check(!ReadWorldMethods(view(destructor),0x10005000,world),"Destructive remote removal cannot replace world detachment");
    auto wrongBridge=worldBytes;wrongBridge[0x2408]=0;
    check(!ReadWorldMethods(view(wrongBridge),0x10005000,world),"World detachment must call the correct GTA world method");
    std::array<uint8_t,0x400> remote{};remote.fill(0xCD);
    const RemovalBindings layout{0,0x10A,0x10};
    const uint32_t wrapper=0x10003000,handle=0x4D;int labels=1;
    std::memcpy(remote.data()+layout.ped,&wrapper,4);remote[layout.state]=17;
    std::memcpy(remote.data()+layout.labels,&labels,4);
    std::memcpy(worldBytes.data()+0x3044,&handle,4);
    const auto before=remote;
    check(WriteDrawLabels(remote.data(),remote.size(),layout,0),"Suppressing name labels succeeds without deleting the network ped");
    bool unchanged=true;
    for(size_t i=0;i<remote.size();++i)if(i<layout.labels||i>=layout.labels+4)unchanged&=remote[i]==before[i];
    check(unchanged,"Suppression leaves every ownership and state byte intact");
    uint32_t retained=0;std::memcpy(&retained,remote.data()+layout.ped,4);
    check(retained==wrapper&&view(worldBytes).Read<uint32_t>(retained+0x44)==handle,"R3 attachment RPC can still follow m_pPed plus 44h after suppression");
    check(WriteDrawLabels(remote.data(),remote.size(),layout,1),"Restoring original name visibility succeeds");
    check(!WriteDrawLabels(remote.data(),remote.size(),{0,0x10A,0},0),"Invalid labels offset cannot overwrite the network ped pointer");
}
