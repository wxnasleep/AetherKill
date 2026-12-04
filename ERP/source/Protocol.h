#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <string_view>

namespace ak::samp {
constexpr uint16_t InvalidId=0xFFFF;
constexpr uint16_t MaxPlayers=1004;
enum class EventKind { Kill, DeathAnimation, WorldDeath, StreamIn, StreamOut };
struct Event { EventKind kind{}; uint16_t killer=InvalidId,victim=InvalidId; uint8_t weapon{}; };
inline uint16_t ReadId(const uint8_t* p) { return uint16_t(p[0])|(uint16_t(p[1])<<8); }
inline bool ParseDeath(const uint8_t* data,size_t bits,Event& event) {
    if(!data||bits<40) return false;
    const auto killer=ReadId(data),victim=ReadId(data+2);
    if(victim>=MaxPlayers || (killer>=MaxPlayers && killer!=InvalidId)) return false;
    event={EventKind::Kill,killer,victim,data[4]};return true;
}
inline bool ParseAnimation(const uint8_t* data,size_t bits,Event& event) {
    if(!data||bits<32) return false;
    const size_t bytes=bits/8; const auto id=ReadId(data);
    if(id>=MaxPlayers) return false;
    size_t p=2; const size_t lib=data[p++];
    if(lib>bytes-p || lib!=3 || std::memcmp(data+p,"PED",3)) return false;
    p+=lib; if(p>=bytes) return false;
    const size_t n=data[p++]; if(n>bytes-p) return false;
    const std::string_view name(reinterpret_cast<const char*>(data+p),n);
    constexpr std::string_view deaths[]={"KD_right","KO_shot_face","KO_shot_front","KO_shot_stom","KO_skid_back","KO_skid_front","KO_spin_L","KO_spin_R"};
    for(auto death:deaths) if(name==death) {event={EventKind::DeathAnimation,InvalidId,id,0};return true;}
    return false;
}
}
