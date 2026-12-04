#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ak::samp {
struct Section { uint32_t rva{},size{}; bool executable{}; };
struct Image {
    const uint8_t* data{};
    uint32_t size{},base{};
    std::vector<Section> sections;
    bool Contains(uint32_t address,uint32_t bytes=1) const {
        return address>=base && bytes<=size && address-base<=size-bytes;
    }
    template<class T> T Read(uint32_t address) const {
        T value{}; if(Contains(address,sizeof(T))) std::memcpy(&value,data+(address-base),sizeof(T)); return value;
    }
    bool Executable(uint32_t address) const;
};
struct Bindings {
    uint32_t deathRpc{},animationRpc{},worldDeathRpc{},streamInRpc{},streamOutRpc{};
    uint32_t netGameGlobal{},netPools{},poolsPlayers{},localId{},playerArray{},infoRemote{};
};
bool Discover(const Image& image,Bindings& out,std::string& error);
const char* VersionName(uint32_t entryPoint);
}
