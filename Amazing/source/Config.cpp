#include "Config.h"
#include <Windows.h>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <mutex>
#include "Lock.h"
#include <cstdarg>

namespace ak {
#ifdef AK_LOGGING
static std::filesystem::path logPath;
static Lock logMutex;
void SetLogPath(const std::filesystem::path& path) { logPath=path; }
void Log(const char* format,...) {
    char text[1024]{}; va_list args;va_start(args,format);vsnprintf_s(text,sizeof(text),_TRUNCATE,format,args);va_end(args);
    std::lock_guard<Lock> lock(logMutex);
    if(logPath.empty()) return;
    std::ofstream file(logPath,std::ios::app); SYSTEMTIME time{};GetLocalTime(&time);
    file<<'['<<time.wHour<<':'<<time.wMinute<<':'<<time.wSecond<<"] "<<text<<'\n';
}
#endif
Config::Config() {
    styles[1].primary={0.12f,0.9f,1.f}; styles[1].secondary={1.f,0.16f,0.65f};
    styles[1].spread=2.2f; styles[1].particles=1200;styles[1].spin=2.2f;
    styles[2].primary={0.75f,0.85f,1.f};styles[2].secondary={0.35f,0.25f,1.f};
    styles[2].dissolve=0.28f;styles[2].light=1.6f;styles[2].hold=1.1f;styles[2].decay=2.f;
    styles[3].primary={0.25f,0.12f,1.f};styles[3].secondary={0.12f,1.f,0.85f};
    styles[3].duration=4.8f;styles[3].lift=3.2f;styles[3].spin=2.6f;
    styles[4].primary={1.f,0.24f,0.04f};styles[4].secondary={1.f,0.82f,0.25f};
    styles[4].duration=4.5f;styles[4].lift=2.0f;styles[4].size=0.022f;
    auto& fragments=variationStyles[1];
    fragments.duration=3.5f;fragments.dissolve=0.25f;fragments.spread=2.f;fragments.lift=1.7f;fragments.spin=3.f;fragments.particles=2500;
    fragments.primary={0.12f,0.85f,1.f};fragments.secondary={1.f,0.12f,0.6f};
    auto& soul=variationStyles[2];soul.duration=5.2f;soul.dissolve=1.f;soul.lift=2.4f;soul.spin=0.5f;soul.spread=1.f;soul.particles=900;soul.light=1.3f;soul.size=0.03f;
    soul.duration=5.f;soul.dissolve=1.f;soul.lift=2.f;soul.spin=0.5f;soul.spread=1.f;soul.particles=700;soul.light=1.2f;
    soul.primary={0.45f,0.8f,1.f};soul.secondary={0.9f,0.95f,1.f};
    auto& flash=variationStyles[3];flash.duration=2.6f;flash.hold=0.9f;flash.light=2.2f;flash.primary={1.f,0.4f,0.08f};
    auto& rift=variationStyles[4];rift.duration=RiftDuration;rift.dissolve=.35f;rift.spread=2.2f;rift.light=1.4f;rift.primary={1.f,.18f,.4f};rift.secondary={.3f,.95f,1.f};
    auto& press=variationStyles[5];press.duration=3.4f;press.light=1.1f;press.primary={.75f,.03f,.04f};press.secondary={1.f,.6f,.12f};
    auto& crystal=variationStyles[6];crystal.duration=3.6f;crystal.dissolve=.9f;crystal.spread=1.4f;crystal.lift=1.f;crystal.spin=2.2f;crystal.light=.8f;
    crystal.primary={.45f,.85f,1.f};crystal.secondary={.85f,.95f,1.f};crystal.tune[0]=.36f;crystal.tune[1]=.5f;crystal.tune[2]=.5f;
    auto& digital=variationStyles[7];digital.duration=3.6f;digital.dissolve=1.f;digital.spread=1.f;digital.lift=1.6f;digital.spin=0.f;digital.light=.7f;
    digital.primary={.1f,1.f,.55f};digital.secondary={.2f,.65f,1.f};digital.tune[0]=.3f;digital.tune[1]=.5f;digital.tune[2]=.5f;
    auto& singularity=variationStyles[8];singularity.duration=3.2f;singularity.dissolve=1.1f;singularity.spread=1.f;singularity.lift=0.f;singularity.spin=2.2f;singularity.light=1.8f;
    singularity.primary={.55f,.2f,1.f};singularity.secondary={1.f,.85f,.4f};singularity.tune[0]=.48f;singularity.tune[1]=.5f;singularity.tune[2]=.5f;
    auto& stars=variationStyles[9];stars.duration=5.f;stars.dissolve=1.3f;stars.spread=1.2f;stars.lift=2.8f;stars.spin=0.f;stars.light=1.f;
    stars.primary={.55f,.7f,1.f};stars.secondary={1.f,.92f,.65f};stars.tune[0]=.55f;stars.tune[1]=.55f;stars.tune[2]=.6f;
    auto& ash=variationStyles[10];ash.duration=4.6f;ash.dissolve=1.9f;ash.spread=2.f;ash.lift=1.2f;ash.spin=2.2f;ash.light=.5f;
    ash.primary={1.f,.3f,.05f};ash.secondary={1.f,.45f,.1f};ash.tune[0]=.07f;ash.tune[1]=.35f;ash.tune[2]=.65f;
}
void Config::Clamp() {
    variation=std::clamp(variation,0,static_cast<int>(Variation::Count)-1);
    if(variation==static_cast<int>(Variation::Reserved)||variation==static_cast<int>(Variation::Flash))variation=0; // retired slots
    mode=std::clamp(mode,0,static_cast<int>(Mode::Count)-1);maxEffects=std::clamp(maxEffects,1,12);
    maxDistance=Limit(maxDistance,5.f,250.f,80.f);
    myKillWindow=Limit(myKillWindow,0.2f,15.f,5.f);
    amazingMaxHealth=Limit(amazingMaxHealth,1.f,500.f,45.f);
    amazingHideSeconds=Limit(amazingHideSeconds,0.1f,5.f,0.5f);
    deathHideSeconds=Limit(deathHideSeconds,0.f,10.f,2.f);
    amazingWeaponA=std::clamp(amazingWeaponA,0,255);amazingWeaponB=std::clamp(amazingWeaponB,0,255);
    amazingMenuKey=std::clamp(amazingMenuKey,1,254);
    bloomStrength=Limit(bloomStrength,0.f,3.f,0.85f);bloomRadius=Limit(bloomRadius,0.5f,4.f,1.4f);
    for(auto& s:styles) Sanitize(s);
    for(auto& s:variationStyles) Sanitize(s);
    variationStyles[static_cast<int>(Variation::Rift)-1].duration=RiftDuration;
    for(auto& glow:variationGlow) {
        glow.strength=Limit(glow.strength,0.f,3.f,0.85f);glow.radius=Limit(glow.radius,0.5f,4.f,1.4f);
    }
}
Config Config::RenderConfig(int index) const {
    Config result=*this;
    result.variation=std::clamp(index,0,static_cast<int>(Variation::Count)-1);
    if(result.variation>0) {
        const auto& glow=variationGlow[result.variation-1];
        result.bloom=glow.bloom;result.streaks=glow.streaks;result.occlusion=glow.occlusion;
        result.bloomStrength=glow.strength;result.bloomRadius=glow.radius;
    }
    return result;
}
void Config::Load(const std::filesystem::path& path) {
    const auto read=[&](const std::wstring& section,const wchar_t* key,float fallback) {
        wchar_t text[80]{}; const auto def=std::to_wstring(fallback);
        GetPrivateProfileStringW(section.c_str(),key,def.c_str(),text,80,path.c_str());
        wchar_t* end=nullptr;const float value=wcstof(text,&end);return end==text?fallback:value;
    };
    const auto integer=[&](const wchar_t* key,int value){return static_cast<int>(GetPrivateProfileIntW(L"General",key,value,path.c_str()));};
    enabled=integer(L"Enabled",enabled)!=0;randomMode=integer(L"RandomMode",randomMode)!=0;
    randomEffect=integer(L"RandomEffect",randomEffect)!=0;
    bloom=integer(L"Bloom",bloom)!=0;streaks=integer(L"LensStreaks",streaks)!=0;occlusion=integer(L"Occlusion",occlusion)!=0;
    variation=integer(L"Variation",variation);mode=integer(L"Mode",mode);maxEffects=integer(L"MaxEffects",maxEffects);
    maxDistance=read(L"General",L"MaxDistance",maxDistance);
    onlyMyKills=integer(L"OnlyMyKills",onlyMyKills)!=0;myKillWindow=read(L"General",L"MyKillWindow",myKillWindow);
    amazingMaxHealth=read(L"General",L"AmazingMaxHealth",amazingMaxHealth);
    amazingHideSeconds=read(L"General",L"AmazingHideSeconds",amazingHideSeconds);
    deathHideSeconds=read(L"General",L"DeathHideSeconds",deathHideSeconds);
    amazingWeaponA=integer(L"AmazingWeaponA",amazingWeaponA);amazingWeaponB=integer(L"AmazingWeaponB",amazingWeaponB);
    amazingMenuKey=integer(L"AmazingMenuKey",amazingMenuKey);
    bloomStrength=read(L"General",L"BloomStrength",bloomStrength);bloomRadius=read(L"General",L"BloomRadius",bloomRadius);
    for(size_t i=0;i<styles.size()+variationStyles.size();++i) {
        const bool legacy=i<styles.size();
        auto& s=legacy?styles[i]:variationStyles[i-styles.size()];
        const auto section=legacy?L"Effect"+std::to_wstring(i):L"Variation"+std::to_wstring(i-styles.size()+1);
#define AK_READ(field,key) s.field=read(section,L##key,s.field)
        AK_READ(duration,"Duration");AK_READ(dissolve,"Dissolve");AK_READ(lift,"Lift");AK_READ(spread,"Spread");
        AK_READ(size,"ParticleSize");AK_READ(light,"LightIntensity");AK_READ(attack,"LightAttack");AK_READ(hold,"LightHold");
        AK_READ(decay,"LightDecay");AK_READ(spin,"Spin");
        AK_READ(tune[0],"Tune1");AK_READ(tune[1],"Tune2");AK_READ(tune[2],"Tune3");
        const float count=read(section,L"Particles",float(s.particles));
        s.particles=static_cast<int>(Limit(count,100.f,6000.f,1600.f));
        AK_READ(primary.r,"PrimaryR");AK_READ(primary.g,"PrimaryG");AK_READ(primary.b,"PrimaryB");
        AK_READ(secondary.r,"SecondaryR");AK_READ(secondary.g,"SecondaryG");AK_READ(secondary.b,"SecondaryB");
#undef AK_READ
        if(!legacy) {
            auto& glow=variationGlow[i-styles.size()];
            const auto flag=[&](const wchar_t* key,bool fallback){return GetPrivateProfileIntW(section.c_str(),key,fallback,path.c_str())!=0;};
            glow.bloom=flag(L"Bloom",glow.bloom);glow.streaks=flag(L"LensStreaks",glow.streaks);glow.occlusion=flag(L"Occlusion",glow.occlusion);
            glow.strength=read(section,L"BloomStrength",glow.strength);glow.radius=read(section,L"BloomRadius",glow.radius);
        }
    }
    if(integer(L"StyleVersion",1)<2) {
        // One-time switch to the tuned styles of the effects that were set up poorly before.
        const Config defaults;
        for(size_t index:{2,3,4,5,8,9,10})variationStyles[index]=defaults.variationStyles[index];
        styleVersion=2;
    }
    Clamp();
}
bool Config::Save(const std::filesystem::path& path) const {
    const std::filesystem::path tmp=path.wstring()+L".tmp";
    std::ofstream f(tmp,std::ios::trunc); if(!f) return false;
    f<<std::fixed<<std::setprecision(5)<<"; AetherKill. Variation1 retired; saved variation indices retained.\n[General]\n";
#define AK_WRITE(key,value) f<<key<<'='<<value<<'\n'
    AK_WRITE("Enabled",enabled);
    AK_WRITE("RandomEffect",randomEffect);
    AK_WRITE("RandomMode",randomMode);AK_WRITE("Variation",variation);AK_WRITE("Mode",mode);AK_WRITE("MaxEffects",maxEffects);
    AK_WRITE("StyleVersion",styleVersion);
    AK_WRITE("OnlyMyKills",onlyMyKills);AK_WRITE("MyKillWindow",myKillWindow);
    AK_WRITE("AmazingMaxHealth",amazingMaxHealth);AK_WRITE("AmazingHideSeconds",amazingHideSeconds);AK_WRITE("DeathHideSeconds",deathHideSeconds);AK_WRITE("AmazingWeaponA",amazingWeaponA);AK_WRITE("AmazingWeaponB",amazingWeaponB);AK_WRITE("AmazingMenuKey",amazingMenuKey);
    AK_WRITE("MaxDistance",maxDistance);AK_WRITE("Bloom",bloom);AK_WRITE("BloomStrength",bloomStrength);
    AK_WRITE("BloomRadius",bloomRadius);AK_WRITE("LensStreaks",streaks);AK_WRITE("Occlusion",occlusion);
    for(size_t i=0;i<styles.size()+variationStyles.size();++i) {
        const bool legacy=i<styles.size();
        const auto& s=legacy?styles[i]:variationStyles[i-styles.size()];
        f<<(legacy?"\n[Effect":"\n[Variation")<<(legacy?i:i-styles.size()+1)<<"]\n";
        AK_WRITE("Duration",s.duration);AK_WRITE("Dissolve",s.dissolve);AK_WRITE("Lift",s.lift);AK_WRITE("Spread",s.spread);
        AK_WRITE("ParticleSize",s.size);AK_WRITE("Particles",s.particles);AK_WRITE("LightIntensity",s.light);
        AK_WRITE("LightAttack",s.attack);AK_WRITE("LightHold",s.hold);AK_WRITE("LightDecay",s.decay);AK_WRITE("Spin",s.spin);
        AK_WRITE("Tune1",s.tune[0]);AK_WRITE("Tune2",s.tune[1]);AK_WRITE("Tune3",s.tune[2]);
        AK_WRITE("PrimaryR",s.primary.r);AK_WRITE("PrimaryG",s.primary.g);AK_WRITE("PrimaryB",s.primary.b);
        AK_WRITE("SecondaryR",s.secondary.r);AK_WRITE("SecondaryG",s.secondary.g);AK_WRITE("SecondaryB",s.secondary.b);
        if(!legacy) {
            const auto& glow=variationGlow[i-styles.size()];
            AK_WRITE("Bloom",glow.bloom);AK_WRITE("BloomStrength",glow.strength);AK_WRITE("BloomRadius",glow.radius);
            AK_WRITE("LensStreaks",glow.streaks);AK_WRITE("Occlusion",glow.occlusion);
        }
    }
#undef AK_WRITE
    f.close(); if(!f) return false;
    if(!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return false;
    // Drop the Win32 INI cache after replacing the complete file.
    WritePrivateProfileStringW(nullptr,nullptr,nullptr,path.c_str());return true;
}
}
