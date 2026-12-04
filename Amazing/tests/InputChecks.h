#pragma once
#include "SampInput.h"

inline std::vector<uint8_t> InputFixture() {
    std::vector<uint8_t> bytes(0xA000);
    // Native AddCommand instructions, identical in the supplied R1 and R3 images.
    const uint8_t add[]={
        0x57,0x8B,0xB9,0xDC,0x14,0,0,0x81,0xFF,0x90,0,0,0,0x7D,0x49,0x8B,
        0x54,0x24,0x08,0x56,0x8B,0xC2,0x8D,0x70,0x01,0x53,0x8D,0x9B,0,0,0,0,
        0x8A,0x18,0x40,0x84,0xDB,0x75,0xF9,0x2B,0xC6,0x83,0xF8,0x20,0x5B,0x73,
        0x28,0x8B,0x44,0x24,0x10,0x89,0x44,0xB9,0x0C,0x8B,0x81,0xDC,0x14,0,0,
        0x6B,0xC0,0x21,0x8D,0xB4,0x08,0x4C,0x02,0,0,0x8A,0x02,0x42,0x88,0x06,
        0x46,0x84,0xC0,0x75,0xF6,0xFF,0x81,0xDC,0x14,0,0,0x5E,0x5F,0xC2,0x08,0};
    std::memcpy(bytes.data()+0x1000,add,sizeof(add));
    const auto write=[&](uint32_t offset,uint32_t value){std::memcpy(bytes.data()+offset,&value,4);};
    for(uint32_t offset:{0x2000u,0x2020u}) {
        bytes[offset]=0x8B;bytes[offset+1]=0x0D;write(offset+2,0x10009000);
        bytes[offset+6]=0x68;write(offset+7,0x10003000);
        bytes[offset+11]=0x68;write(offset+12,0x10009100+(offset-0x2000)*2);
        bytes[offset+16]=0xE8;write(offset+17,0x1000-offset-21);
    }
    std::memcpy(bytes.data()+0x9100,"first",6);std::memcpy(bytes.data()+0x9140,"second",7);
    return bytes;
}
template<class Check> void RunInputChecks(Check check) {
    using namespace ak::samp;
    const auto view=[](const std::vector<uint8_t>& b){return Image{b.data(),static_cast<uint32_t>(b.size()),0x10000000,{{0x1000,0x6000,true},{0x9000,0x1000,false}}};};
    auto bytes=InputFixture();InputBindings bindings{};
    check(DiscoverInput(view(bytes),bindings)&&bindings.global==0x10009000&&bindings.addCommand==0x10001000,"CInput resolved from native table writes and registrations without version offsets");
    auto missing=bytes;missing[0x1000]=0x90;
    check(!DiscoverInput(view(missing),bindings),"Missing AddCommand decoder is rejected");
    auto duplicate=bytes;std::memcpy(duplicate.data()+0x5000,bytes.data()+0x1000,92);
    check(!DiscoverInput(view(duplicate),bindings),"Ambiguous AddCommand implementations are rejected");
    auto global=bytes;
    for(uint32_t offset:{0x2040u,0x2060u}) {
        std::memcpy(global.data()+offset,bytes.data()+0x2000,21);
        const uint32_t pointer=0x10009004,call=0x1000-offset-21;
        std::memcpy(global.data()+offset+2,&pointer,4);std::memcpy(global.data()+offset+17,&call,4);
    }
    check(!DiscoverInput(view(global),bindings),"Ambiguous CInput globals are rejected");
    InputTable table{};table.count=3;table.handlers[0]=10;table.handlers[1]=20;table.handlers[2]=30;
    std::memcpy(table.names[0].data(),"first",6);std::memcpy(table.names[1].data(),"3DKILL",7);std::memcpy(table.names[2].data(),"last",5);
    check(FindMenuCommand(table)==1,"CInput command names match case-insensitively");
    check(!RemoveMenuCommand(table,99)&&table.count==3&&table.handlers[1]==20,"Another plugin's 3dkill handler is never removed");
    check(RemoveMenuCommand(table,20)&&table.count==2&&table.handlers[0]==10&&table.handlers[1]==30&&table.names[1][0]=='l'&&!table.handlers[2],"Unregistering 3dkill preserves neighboring commands and compacts the table");
    check(FindMenuCommand(table)==-1,"Unregistered 3dkill is no longer discoverable");
    table.count=InputCommandLimit+1;
    check(FindMenuCommand(table)==-1&&!RemoveMenuCommand(table,10),"Corrupt CInput command counts are rejected before indexing");
}
