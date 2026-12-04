#pragma once
#include "FxMath.h"
#include <array>
#include <filesystem>
#include <string>

namespace ak {
struct GlowSettings {
    bool bloom=true,streaks=true,occlusion=true;
    float strength=0.85f,radius=1.4f;
};
struct Config {
    bool enabled=true, randomMode=false,randomEffect=false;
    bool bloom=true, streaks=true, occlusion=true;
    bool onlyMyKills=true;
    int styleVersion=2; // 1: pre-tuning styles, replaced once on load
    float myKillWindow=5.f;
    // Amazing Online build: effect on a Deagle hit that leaves the victim below this health.
    float amazingMaxHealth=45.f,amazingHideSeconds=0.5f;
    float deathHideSeconds=2.f; // SA-MP: how long a dead player is kept out of sight (stuck death animations)
    int amazingWeaponA=24,amazingWeaponB=91,amazingMenuKey=45;
    int variation=0, mode=0, maxEffects=6;
    float maxDistance=80.f, bloomStrength=0.85f, bloomRadius=1.4f;
    std::array<Style,static_cast<size_t>(Mode::Count)> styles;
    std::array<Style,static_cast<size_t>(Variation::Count)-1> variationStyles;
    std::array<GlowSettings,static_cast<size_t>(Variation::Count)-1> variationGlow;
    Config();
    void Clamp();
    void Load(const std::filesystem::path& path);
    bool Save(const std::filesystem::path& path) const;
    Config RenderConfig(int index) const;
};
// Logging costs a file open per line and is compiled out; define AK_LOGGING to bring it back.
#ifdef AK_LOGGING
void Log(const char* format,...);
void SetLogPath(const std::filesystem::path& path);
#else
inline void Log(const char*,...) {}
inline void SetLogPath(const std::filesystem::path&) {}
#endif
}
