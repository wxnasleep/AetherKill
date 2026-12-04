#include "SampInput.h"
#include "Config.h"
#include <Windows.h>

namespace ak::samp {
static Input::Handler commandHandler{};
// Amazing Online ships its SA-MP 0.3.7 R3 client as azmp.dll.
static HMODULE ClientModule() {
#ifdef AK_AMAZING
    if(auto* module=GetModuleHandleW(L"azmp.dll"))return module;
#endif
    return GetModuleHandleW(L"samp.dll");
}
using Command=void(__cdecl*)(const char*);
static void __cdecl MenuCommand(const char*) {if(commandHandler)commandHandler();}
template<class T> static T Read(uintptr_t address) {
    T value{};
    __try {if(address>=0x10000)std::memcpy(&value,reinterpret_cast<const void*>(address),sizeof(T));}
    __except(EXCEPTION_EXECUTE_HANDLER) {value=T{};}
    return value;
}
static bool Add(uintptr_t function,uintptr_t input) {
    __try {reinterpret_cast<void(__thiscall*)(void*,const char*,Command)>(function)(reinterpret_cast<void*>(input),"3dkill",&MenuCommand);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
static void Remove(uintptr_t input) {
    __try {RemoveMenuCommand(*reinterpret_cast<InputTable*>(input),reinterpret_cast<uintptr_t>(&MenuCommand));}
    __except(EXCEPTION_EXECUTE_HANDLER) {}
}
static Image ModuleImage(uintptr_t module) {
    const auto dos=Read<IMAGE_DOS_HEADER>(module);
    if(dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<=0||dos.e_lfanew>0x100000)return {};
    const auto nt=Read<IMAGE_NT_HEADERS32>(module+dos.e_lfanew);
    if(nt.Signature!=IMAGE_NT_SIGNATURE||nt.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR32_MAGIC||!nt.OptionalHeader.SizeOfImage||nt.OptionalHeader.SizeOfImage>0x1000000)return {};
    Image image{reinterpret_cast<const uint8_t*>(module),nt.OptionalHeader.SizeOfImage,static_cast<uint32_t>(module),{}};
    const auto first=module+dos.e_lfanew+offsetof(IMAGE_NT_HEADERS32,OptionalHeader)+nt.FileHeader.SizeOfOptionalHeader;
    for(unsigned i=0;i<nt.FileHeader.NumberOfSections&&i<32;++i) {
        const auto section=Read<IMAGE_SECTION_HEADER>(first+i*sizeof(IMAGE_SECTION_HEADER));
        if(section.VirtualAddress<image.size&&section.Misc.VirtualSize<=image.size-section.VirtualAddress)
            image.sections.push_back({section.VirtualAddress,section.Misc.VirtualSize,(section.Characteristics&IMAGE_SCN_MEM_EXECUTE)!=0});
    }
    return image;
}
void Input::Status(const char* value) {if(status_!=value){status_=value;Log("CInput: %s",value);}}
void Input::Tick(Handler handler) {
    commandHandler=handler;
    const auto now=GetTickCount64();if(now<retryAt_)return;retryAt_=now+500;
    const auto module=reinterpret_cast<uintptr_t>(ClientModule());
    if(!module){registered_=false;Status("Waiting for SA-MP CInput");return;}
    if(module_!=module) {
        module_=module;bindings_={};registered_=false;
        const auto image=ModuleImage(module);
        if(!DiscoverInput(image,bindings_)){Status("Cannot verify CInput command registration");return;}
        Log("CInput: global=%08X AddCommand=%08X",bindings_.global,bindings_.addCommand);
    }
    if(!bindings_.global)return;
    const auto input=Read<uint32_t>(bindings_.global);
    if(!input){registered_=false;Status("Waiting for CInput initialization");return;}
    auto table=Read<InputTable>(input);
    if(table.count<0||table.count>InputCommandLimit||!table.device||!table.editbox){registered_=false;Status("Waiting for valid CInput table");return;}
    const auto callback=reinterpret_cast<uintptr_t>(&MenuCommand);
    int index=FindMenuCommand(table);
    if(index>=0) {
        registered_=table.handlers[index]==callback;
        Status(registered_?"/3dkill registered":"/3dkill is already registered by another plugin");return;
    }
    registered_=false;
    if(table.count==InputCommandLimit){Status("CInput command table is full");return;}
    if(!Add(bindings_.addCommand,input)){Status("CInput AddCommand failed");return;}
    table=Read<InputTable>(input);index=FindMenuCommand(table);
    registered_=index>=0&&table.handlers[index]==callback;
    Status(registered_?"/3dkill registered":"CInput rejected /3dkill");
}
void Input::Shutdown() {
    commandHandler=nullptr;
    if(module_==reinterpret_cast<uintptr_t>(ClientModule())&&bindings_.global) {
        const auto input=Read<uint32_t>(bindings_.global);if(input)Remove(input);
    }
    registered_=false;bindings_={};module_=0;
}
}
