#pragma once
#include "SampDiscovery.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <map>

namespace ak::samp {
constexpr int InputCommandLimit=144;
struct InputTable {
    uint32_t device{},dialog{},editbox{};
    std::array<uint32_t,InputCommandLimit> handlers{};
    std::array<std::array<char,33>,InputCommandLimit> names{};
    int count{};
};
static_assert(offsetof(InputTable,handlers)==0xC&&offsetof(InputTable,names)==0x24C&&offsetof(InputTable,count)==0x14DC);
inline bool IsMenuCommand(const std::array<char,33>& name) {
    constexpr char command[]="3dkill";
    for(size_t i=0;i<sizeof(command);++i) {
        const char c=name[i]>='A'&&name[i]<='Z'?name[i]+('a'-'A'):name[i];
        if(c!=command[i])return false;
    }
    return true;
}
inline int FindMenuCommand(const InputTable& table) {
    if(table.count<0||table.count>InputCommandLimit)return -1;
    for(int i=0;i<table.count;++i)if(IsMenuCommand(table.names[i]))return i;
    return -1;
}
inline bool RemoveMenuCommand(InputTable& table,uint32_t handler) {
    const int index=FindMenuCommand(table);
    if(index<0||table.handlers[index]!=handler)return false;
    for(int i=index;i+1<table.count;++i) {
        table.handlers[i]=table.handlers[i+1];table.names[i]=table.names[i+1];
    }
    --table.count;table.handlers[table.count]=0;table.names[table.count]={};return true;
}
struct InputBindings {uint32_t global{},addCommand{};};
inline bool DiscoverInput(const Image& im,InputBindings& out) {
    // Native CInput::AddCommand verifies 144 slots, a 32-character limit, and
    // writes the handler/name/count fields used by the local SAMP-API layout.
    constexpr uint8_t add[]={
        0x57,0x8B,0xB9,0xDC,0x14,0,0,0x81,0xFF,0x90,0,0,0,0x7D,0x49,0x8B,
        0x54,0x24,0x08,0x56,0x8B,0xC2,0x8D,0x70,0x01,0x53,0x8D,0x9B,0,0,0,0,
        0x8A,0x18,0x40,0x84,0xDB,0x75,0xF9,0x2B,0xC6,0x83,0xF8,0x20,0x5B,0x73,
        0x28,0x8B,0x44,0x24,0x10,0x89,0x44,0xB9,0x0C,0x8B,0x81,0xDC,0x14,0,0,
        0x6B,0xC0,0x21,0x8D,0xB4,0x08,0x4C,0x02,0,0,0x8A,0x02,0x42,0x88,0x06,
        0x46,0x84,0xC0,0x75,0xF6,0xFF,0x81,0xDC,0x14,0,0,0x5E,0x5F,0xC2,0x08,0};
    uint32_t function=0;
    for(auto section:im.sections)if(section.executable&&section.rva<im.size) {
        const auto size=std::min(section.size,im.size-section.rva);
        if(size<sizeof(add))continue;
        for(uint32_t i=section.rva;i<=section.rva+size-sizeof(add);++i) {
            if(std::memcmp(im.data+i,add,sizeof(add)))continue;
            if(function)return false;
            function=im.base+i;
        }
    }
    if(!function)return false;
    std::map<uint32_t,unsigned> globals;
    for(auto section:im.sections)if(section.executable&&section.rva<im.size) {
        const auto size=std::min(section.size,im.size-section.rva);
        if(size<21)continue;
        for(uint32_t i=section.rva;i<=section.rva+size-21;++i) {
            // mov ecx,[CInput*]; push callback; push name; call AddCommand
            if(im.data[i]!=0x8B||im.data[i+1]!=0x0D||im.data[i+6]!=0x68||im.data[i+11]!=0x68||im.data[i+16]!=0xE8)continue;
            const uint32_t address=im.base+i,global=im.Read<uint32_t>(address+2),handler=im.Read<uint32_t>(address+7),name=im.Read<uint32_t>(address+12);
            if(address+21+im.Read<uint32_t>(address+17)!=function||!im.Contains(global,4)||im.Executable(global)||!im.Executable(handler)||!im.Contains(name,33)||im.Executable(name))continue;
            bool valid=false;
            for(unsigned n=0;n<32;++n) {
                const auto c=im.Read<uint8_t>(name+n);
                if(!c){valid=n>0;break;}
                if(c<0x21||c>0x7E)break;
            }
            if(valid)++globals[global];
        }
    }
    uint32_t global=0;
    for(auto [candidate,references]:globals)if(references>=2) {if(global)return false;global=candidate;}
    if(!global)return false;
    out={global,function};return true;
}
class Input {
public:
    using Handler=void(*)();
    void Tick(Handler handler);
    void Shutdown();
    bool Registered() const {return registered_;}
    const std::string& Status() const {return status_;}
private:
    uintptr_t module_{};
    InputBindings bindings_{};
    uint64_t retryAt_{};
    bool registered_=false;
    std::string status_="Waiting for SA-MP CInput";
    void Status(const char* value);
};
}
