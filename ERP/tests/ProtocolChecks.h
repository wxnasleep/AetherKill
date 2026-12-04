#pragma once
#include "Protocol.h"
#include <string_view>
#include <vector>

template<class Check> void RunAnimationProtocolChecks(Check check) {
    using namespace ak::samp;
    const auto packet=[](std::string_view library,std::string_view name) {
        std::vector<uint8_t> bytes{19,0,static_cast<uint8_t>(library.size())};
        bytes.insert(bytes.end(),library.begin(),library.end());
        bytes.push_back(static_cast<uint8_t>(name.size()));
        bytes.insert(bytes.end(),name.begin(),name.end());
        return bytes;
    };
    constexpr std::string_view deaths[]={"KD_right","KO_shot_face","KO_shot_front","KO_shot_stom","KO_skid_back","KO_skid_front","KO_spin_L","KO_spin_R"};
    Event event{};
    for(auto name:deaths) {
        const auto bytes=packet("PED",name);
        check(ParseAnimation(bytes.data(),bytes.size()*8,event)&&event.kind==EventKind::DeathAnimation&&event.victim==19&&event.killer==InvalidId,"All eight original death animations trigger without killer data");
        for(size_t bits=0;bits<bytes.size()*8;++bits)
            check(!ParseAnimation(bytes.data(),bits,event),"Every truncated death animation packet is rejected");
    }
    for(auto name:{"WALK_player","KO_spin_l","KO_spin_R_extra",""}) {
        const auto bytes=packet("PED",name);
        check(!ParseAnimation(bytes.data(),bytes.size()*8,event),"Non-matching animation names are rejected");
    }
    for(auto library:{"ped","OTHER",""}) {
        const auto bytes=packet(library,"KO_spin_R");
        check(!ParseAnimation(bytes.data(),bytes.size()*8,event),"Only the original PED library is accepted");
    }
    auto invalid=packet("PED","KO_spin_R");invalid[0]=0xEC;invalid[1]=3;
    check(!ParseAnimation(invalid.data(),invalid.size()*8,event),"Death animation rejects out-of-range player IDs");
}
