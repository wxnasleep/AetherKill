#pragma once
#include "Protocol.h"
#include "SampDiscovery.h"
#include "SampRemoval.h"
#include <Windows.h>
#include <array>
#include <string>

class CPed;
namespace ak::samp {
class Client {
public:
    using Handler=void(*)(const Event&);
    // lookupOnly: resolve players without installing any RPC hooks (Amazing Online).
    bool Initialize(Handler handler,bool lookupOnly=false);
    void Shutdown();
    bool Ready() const {return ready_;}
    const std::string& Status() const {return status_;}
    const std::string& Version() const {return version_;}
    uint16_t LocalId() const;
    CPed* PlayerPed(uint16_t id) const;
    uint32_t PoolAddress() const;
    // CRemotePlayer::m_fReportedHealth/m_fReportedArmour (R3 layout, +1B0/+1AC): what the nametag bar shows.
    bool ReportedVitals(uint16_t id,float& health,float& armour) const;
    bool FindId(CPed* ped,uint16_t& id) const;
    // Fills health[0..MaxPlayers) with the server-reported health, -1 where the player is unknown.
    void ReadAllHealth(float* health) const;
    bool IsSuppressed(uint16_t id) const {for(const auto& entry:suppressed_)if(entry.id==id)return true;return false;}
    // CRemotePlayer::m_bDrawLabels (+10): the nickname and health bar above a player.
    bool DrawLabels(uint16_t id,int& value) const;
    bool SetDrawLabels(uint16_t id,int value) const;
    bool LayoutKnown() const {return remotePedOffset_!=0xFFFFFFFF;}
    bool SuppressPlayer(uint16_t id,CPed* ped,float restoreAfter=12.f);
    void TickSuppressed(float seconds);
    void RestorePlayer(uint16_t id);
    void RestorePlayers();
    static bool ValidPed(CPed* ped);
private:
    bool ready_=false;
    HMODULE module_{};
    Image image_{};
    Bindings bindings_{};
    RemovalBindings removal_{};
    struct Suppressed {
        uint16_t id;uint32_t pool,remote,wrapper;int handle;
        WorldBindings world;void* clump;short model;
        bool visible,collision,inWorld,seenDead;int labels;
        std::array<float,3> position;float age,restoreAfter;
    };
    std::vector<Suppressed> suppressed_;
    DWORD ownerThread_{};
    mutable uint32_t remotePedOffset_=0xFFFFFFFF;
    uint32_t healthOffset_=0x1B0; // CRemotePlayer::m_fReportedHealth, found in the image (R3 +1B0, R1 +1BC)
    std::array<void*,3> targets_{};
    std::string status_="Ожидание samp.dll",version_="Не загружен";
    uint32_t RemoteAddress(uint16_t id) const;
    bool SameOwner(const Suppressed& entry,CPed* ped) const;
    bool ApplySuppression(const Suppressed& entry,CPed* ped);
    void RestoreAt(size_t index);
};
}
