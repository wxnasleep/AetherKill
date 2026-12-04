#include "FxMath.h"
#include "Protocol.h"
#include "SampDiscovery.h"
#include "Config.h"
#include "R3Fixture.h"
#include "R1Fixture.h"
#include "ProtocolChecks.h"
#include "InputChecks.h"
#include "RemovalChecks.h"
#include "VariationChecks.h"
#include "HitChecks.h"
#include "CollisionChecks.h"
#include <Windows.h>
#include <iostream>
#include <fstream>
#include <iterator>
#include <limits>
#include <cstdlib>
#include <array>

using namespace ak;
using namespace ak::samp;
static int checks=0;
static void Check(bool value,const char* label) {++checks;if(!value){std::cerr<<"FAIL: "<<label<<'\n';std::exit(1);}}
static Image View(const std::vector<uint8_t>& b) {return {b.data(),static_cast<uint32_t>(b.size()),0x10000000,{{0x1000,0xe4000,true},{0xe5000,0x192000,false}}};}
// Map a DLL for static analysis only: no imports, TLS callbacks or DllMain run.
static Image PeView(const std::vector<uint8_t>& file,std::vector<uint8_t>& mapped,uint32_t& entryPoint) {
    const auto contains=[&](size_t offset,size_t count){return offset<=file.size()&&count<=file.size()-offset;};
    Check(contains(0,sizeof(IMAGE_DOS_HEADER)),"Complete DOS header");
    IMAGE_DOS_HEADER dos{};std::memcpy(&dos,file.data(),sizeof(dos));
    Check(dos.e_magic==IMAGE_DOS_SIGNATURE&&dos.e_lfanew>=0,"Valid DOS header");
    const size_t pe=static_cast<size_t>(dos.e_lfanew);
    Check(contains(pe,sizeof(IMAGE_NT_HEADERS32)),"Complete PE32 headers");
    IMAGE_NT_HEADERS32 nt{};std::memcpy(&nt,file.data()+pe,sizeof(nt));
    Check(nt.Signature==IMAGE_NT_SIGNATURE&&nt.FileHeader.Machine==IMAGE_FILE_MACHINE_I386&&
        nt.OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR32_MAGIC&&
        nt.FileHeader.SizeOfOptionalHeader>=sizeof(IMAGE_OPTIONAL_HEADER32),"x86 PE32 image");
    const auto& opt=nt.OptionalHeader;
    Check(opt.SizeOfImage>0&&opt.SizeOfImage<=64*1024*1024&&
        opt.ImageBase<=UINT32_MAX-opt.SizeOfImage,"Bounded PE32 image");
    Check(opt.SizeOfHeaders<=opt.SizeOfImage&&contains(0,opt.SizeOfHeaders),"Bounded PE headers");
    const size_t sections=pe+sizeof(DWORD)+sizeof(IMAGE_FILE_HEADER)+nt.FileHeader.SizeOfOptionalHeader;
    Check(nt.FileHeader.NumberOfSections>0&&nt.FileHeader.NumberOfSections<=96&&
        contains(sections,size_t(nt.FileHeader.NumberOfSections)*sizeof(IMAGE_SECTION_HEADER)),"Bounded PE section table");
    mapped.assign(opt.SizeOfImage,0);std::memcpy(mapped.data(),file.data(),opt.SizeOfHeaders);
    Image image{mapped.data(),opt.SizeOfImage,opt.ImageBase,{}};
    for(unsigned i=0;i<nt.FileHeader.NumberOfSections;++i) {
        IMAGE_SECTION_HEADER section{};std::memcpy(&section,file.data()+sections+i*sizeof(section),sizeof(section));
        const auto size=std::max(section.Misc.VirtualSize,section.SizeOfRawData);
        Check(section.VirtualAddress<=image.size&&size<=image.size-section.VirtualAddress&&
            contains(section.PointerToRawData,section.SizeOfRawData),"Bounded PE section");
        std::memcpy(mapped.data()+section.VirtualAddress,file.data()+section.PointerToRawData,section.SizeOfRawData);
        image.sections.push_back({section.VirtualAddress,size,(section.Characteristics&IMAGE_SCN_MEM_EXECUTE)!=0});
    }
    entryPoint=opt.AddressOfEntryPoint;return image;
}
static void Write32(std::vector<uint8_t>& b,uint32_t offset,uint32_t value) {std::memcpy(b.data()+offset,&value,4);}
static void DiscoveryTests() {
    auto bytes=R3Fixture();auto im=View(bytes);Bindings b{};std::string error;
    const bool discovered=Discover(im,b,error);
    Check(discovered,error.c_str());
    Check(b.deathRpc==0x1001D610&&b.animationRpc==0x1001A260,"R3 RPC handler addresses");
    Check(b.streamInRpc==0x100107D0&&b.streamOutRpc==0x10010AC0&&b.worldDeathRpc==0x10010A00,"R3 lifecycle handler addresses");
    Check(b.netGameGlobal==0x1026E8DC&&b.netPools==0x3DE&&b.poolsPlayers==8,"R3 native pool chain");
    Check(b.localId==0x2F1C&&b.playerArray==4&&b.infoRemote==0,"R3 player fields");
    std::cout<<"R3 fixture: RPC55="<<std::hex<<b.deathRpc<<" pools="<<b.netPools<<" localId="<<b.localId<<std::dec<<'\n';
    // Different compiler layouts, deliberately not labelled as real R2/R4 binaries.
    for(auto layout: {std::array<uint32_t,5>{0x3CD,24,4,0x2E,0},std::array<uint32_t,5>{0x3DE,4,0x1F90,4,16}}) {
        auto variant=bytes;
        std::fill_n(variant.data()+0x1D610,1200,uint8_t{0x90});
        const uint8_t chain[]={0xA1,0xDC,0xE8,0x26,0x10,0x8B,0x88,0,0,0,0,0x8B,0x71,0,0x66,0x3B,0x86,0,0,0,0,0x66,0x3B,0x86,0,0,0,0,0xC3};
        std::memcpy(variant.data()+0x1D610,chain,sizeof(chain));
        Write32(variant,0x1D617,layout[0]);variant[0x1D61D]=static_cast<uint8_t>(layout[1]);
        Write32(variant,0x1D621,layout[2]);Write32(variant,0x1D628,layout[2]);
        const uint8_t getter[]={0x66,0x8B,0x44,0x24,0x04,0x66,0x3D,0xEC,0x03,0x77,0x13,0x0F,0xB7,0xC0,0x8B,0x84,0x81,0,0,0,0,0x85,0xC0,0x74,0x06,0x8B,0x40,0,0xC2,0x04,0x00,0x33,0xC0,0xC2,0x04,0x00};
        std::fill_n(variant.data()+0x10F0,64,uint8_t{0x90});std::memcpy(variant.data()+0x10F0,getter,sizeof(getter));
        Write32(variant,0x1101,layout[3]);variant[0x110B]=static_cast<uint8_t>(layout[4]);
        Check(Discover(View(variant),b,error),"Adaptive discovery with changed packed layouts");
        Check(b.netPools==layout[0]&&b.poolsPlayers==layout[1]&&b.localId==layout[2]&&b.playerArray==layout[3]&&b.infoRemote==layout[4],"Adaptive field extraction");
    }
    auto ambiguous=bytes;std::memcpy(ambiguous.data()+0x8000,bytes.data()+0x1DC3A,18);
    Write32(ambiguous,0x8001,0x10005000);
    Check(!Discover(View(ambiguous),b,error),"Ambiguous RPC registration is rejected");
    auto missing=bytes;missing[0x1DC3A]=0x90;
    Check(!Discover(View(missing),b,error),"Missing animation RPC is rejected");
    std::vector<uint8_t> tiny(8);
    Check(!Discover(View(tiny),b,error),"Truncated image sections are bounded");
    Check(!im.Contains(0x0FFFFFFF)&&!im.Contains(0xFFFFFFFF,4),"Image range checks");
    for(auto ep:{0x31DF13u,0x3195DDu,0xCC4D0u,0xCBCB0u,0xCBC90u,0xFDB60u})
        Check(std::string(VersionName(ep)).find("SA-MP 0.3")!=std::string::npos,"Six known version labels");
    auto r1=R1Fixture();
    const auto r1View=[&](const std::vector<uint8_t>& image){return Image{image.data(),static_cast<uint32_t>(image.size()),0x10000000,{{0x1000,0xD2000,true},{0xD3000,0x14D000,false}}};};
    Check(Discover(r1View(r1),b,error),"R1 discovers native animation decoder despite protected registration");
    Check(b.animationRpc==0x10016FA0&&b.deathRpc==0,"Animation discovery does not depend on DeathMessage");
    Check(b.netGameGlobal==0x1021A0F8&&b.netPools==0x3CD&&b.poolsPlayers==0x18&&b.localId==4,"R1 animation pool chain and local ID");
    Check(b.playerArray==0x2E&&b.infoRemote==0,"R1 packed player fields");
    auto duplicate=r1;std::memcpy(duplicate.data()+0x8000,r1.data()+0x16FA0,508);
    Check(!Discover(r1View(duplicate),b,error),"Ambiguous animation decoder bodies are rejected");
    auto badPools=r1;Write32(badPools,0x170EB,0);
    Check(!Discover(r1View(badPools),b,error),"Animation fallback rejects malformed pool instructions");
    r1[0x16FA0]=0x90;
    Check(!Discover(r1View(r1),b,error),"Unrecognized animation decoder is rejected");
}
static void ProtocolTests() {
    Event e{};uint8_t death[]={7,0,19,0,24};
    Check(ParseDeath(death,40,e)&&e.killer==7&&e.victim==19&&e.weapon==24,"Death killer/victim wire order");
    for(size_t bits=0;bits<40;++bits)Check(!ParseDeath(death,bits,e),"Truncated death packet");
    death[2]=0xFF;death[3]=0xFF;Check(!ParseDeath(death,40,e),"Invalid victim sentinel");
    uint8_t animation[]={19,0,3,'P','E','D',13,'K','O','_','s','h','o','t','_','f','r','o','n','t'};
    Check(ParseAnimation(animation,sizeof(animation)*8,e)&&e.victim==19,"Provided plugin's death animation");
    for(size_t n=0;n<sizeof(animation);++n)Check(!ParseAnimation(animation,n*8,e),"Truncated sized strings");
    animation[2]=255;Check(!ParseAnimation(animation,sizeof(animation)*8,e),"Oversized animation library");
}
static void MathTests() {
    Check(Pulse(-1,.16f,1.1f,2)==0&&Pulse(0,.16f,1.1f,2)==0,"Light has no pre-flash");
    Check(Pulse(0.8f,.16f,1.1f,2)>0.99f,"Cinematic light sustains across many frames");
    Check(Pulse(3.3f,.16f,1.1f,2)==0,"Light ends at its decay boundary");
    Style s;s.duration=std::numeric_limits<float>::quiet_NaN();s.size=-20;s.particles=999999;Sanitize(s);
    Check(std::isfinite(s.duration)&&s.size==.005f&&s.particles==6000,"Finite settings and bounded budget");
    Random random{12345};
    for(int i=0;i<10000;++i) {
        const auto p=SurfaceSample({0,0,0},{1,0,0},{0,1,0},random.Unit(),random.Unit());
        Check(p.x>=0&&p.y>=0&&p.x+p.y<=1.00001f&&p.z==0,"Dust stays on the sampled triangle");
    }
    for(int mode=0;mode<static_cast<int>(Mode::Count);++mode)
        for(int i=0;i<=100;++i)Check(Finite(Drift(static_cast<Mode>(mode),{1,2,3},{1,2,2},{.2f,-.3f,.7f},i*.1f,Style{})),"Particle motion remains finite");
}
static void ConfigTests() {
    const auto path=std::filesystem::absolute("build/checks/config-selftest.ini");
    Config original;original.mode=4;original.randomMode=true;original.randomEffect=true;original.variation=3;
    original.variationStyles[0].spin=4.1f;original.variationStyles[2].lift=5.2f;
    original.variationGlow[1].strength=2.1f;original.variationGlow[1].bloom=false;
    original.bloomStrength=1.25f;original.styles[3].duration=7.25f;original.styles[1].secondary={0.12f,0.34f,0.56f};
    Check(original.Save(path),"Atomic INI save");Config restored;restored.Load(path);
    Check(restored.mode==4&&restored.randomMode,"General INI roundtrip");
    Check(restored.variation==3&&std::abs(restored.variationStyles[0].spin-4.1f)<0.0001f&&std::abs(restored.variationStyles[2].lift-5.2f)<0.0001f,"Distinct variation settings survive reload");
    Check(restored.randomEffect,"Random effect selection survives saving and loading");
    Check(!restored.variationGlow[1].bloom&&std::abs(restored.variationGlow[1].strength-2.1f)<0.0001f,"Independent variation bloom survives reload");
    Check(std::abs(restored.bloomStrength-1.25f)<0.0001f&&std::abs(restored.styles[3].duration-7.25f)<0.0001f,"Independent presets survive reload");
    Check(std::abs(restored.styles[1].secondary.g-.34f)<0.0001f,"Preset color roundtrip");
    Check(!std::filesystem::exists(path.wstring()+L".tmp"),"Atomic save leaves no temporary file");
    {std::ofstream f(path);f<<"[General]\nMode=0\nMaxEffects=5\nMaxDistance=66\nBloom=0\nLensStreaks=0\nOcclusion=0\n[Effect0]\nDuration=1.59\nDissolve=0.84\nLift=1.08\nSpread=0.44\nParticleSize=0.01\nParticles=377\nLightIntensity=0\nPrimaryR=1\nPrimaryG=0\nPrimaryB=0\nSecondaryR=0\nSecondaryG=0\nSecondaryB=0\n";}
    Config legacy;legacy.Load(path);
    Check(legacy.variation==0&&legacy.mode==0&&legacy.maxEffects==5&&legacy.maxDistance==66&&!legacy.bloom&&!legacy.streaks&&!legacy.occlusion,"Legacy user preferences remain the first variation without resetting global settings");
    const auto& saved=legacy.styles[0];
    Check(saved.particles==377&&std::abs(saved.duration-1.59f)<0.0001f&&std::abs(saved.dissolve-.84f)<0.0001f&&std::abs(saved.lift-1.08f)<0.0001f&&std::abs(saved.spread-.44f)<0.0001f&&saved.size==.01f&&saved.light==0&&saved.primary.r==1&&saved.primary.g==0&&saved.secondary.r==0,"Current custom dust appearance is preserved");
    legacy.variation=2;legacy.variationStyles[1].spread=4.5f;
    Check(legacy.Save(path),"Migrated configuration can be saved");
    Config migrated;migrated.Load(path);
    Check(migrated.variation==2&&migrated.styles[0].particles==377&&migrated.styles[0].light==0&&!migrated.bloom&&migrated.variationStyles[1].spread==4.5f,"Tuning a new variation leaves original appearance intact after save and reload");
    {std::ofstream f(path);f<<"[General]\nVariation=9999\nMode=-80\nMaxEffects=200000\nBloomStrength=nan\n[Effect0]\nDuration=nan\nParticles=inf\nParticleSize=-3\n";}
    Config malformed;malformed.Load(path);
    Check(malformed.variation==static_cast<int>(Variation::Count)-1&&malformed.mode==0&&malformed.maxEffects==12&&std::isfinite(malformed.bloomStrength),"Malformed INI values are bounded");
    Check(std::isfinite(malformed.styles[0].duration)&&malformed.styles[0].particles<=6000&&malformed.styles[0].size==.005f,"Malformed preset cannot create invalid particles");
    std::filesystem::remove(path);
}
int main(int argc,char** argv) {
    DiscoveryTests();ProtocolTests();RunAnimationProtocolChecks(Check);RunInputChecks(Check);RunRemovalChecks(Check);RunVariationChecks(Check);RunHitChecks(Check);RunCollisionChecks(Check);MathTests();ConfigTests();
    if(argc>1) {
        std::ifstream file(argv[1],std::ios::binary);Check(bool(file),"Full analysis image can be opened");
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)),{});Bindings b{};std::string error;
        const bool pe=bytes.size()>=2&&bytes[0]=='M'&&bytes[1]=='Z';
        std::vector<uint8_t> mapped;uint32_t entryPoint=0;
        const auto image=pe?PeView(bytes,mapped,entryPoint):View(bytes);
        const bool result=Discover(image,b,error);
        if(!result)std::cerr<<"Full image discovery: "<<error<<'\n';
        Check(result,"Complete image discovery");
        InputBindings inputBindings{};
        Check(DiscoverInput(image,inputBindings),"Complete image CInput discovery");
        RemovalBindings removal{};
        Check(DiscoverRemoval(image,removal),"Complete image native remote-player removal discovery");
        WorldBindings world{};
        Check(FindWorldMethodsForTest(image,world),"Complete image non-destructive world methods verified");
        std::cout<<"World methods: Add RVA="<<std::hex<<world.add-image.base<<" Remove RVA="<<world.remove-image.base<<std::dec<<'\n';
        std::cout<<"Remote layout: ped="<<std::hex<<removal.ped<<" state="<<removal.state<<" labels="<<removal.labels<<std::dec<<'\n';
        std::cout<<"CInput: global RVA="<<std::hex<<inputBindings.global-image.base
            <<" AddCommand RVA="<<inputBindings.addCommand-image.base<<std::dec<<'\n';
        if(pe) {
            Check(b.animationRpc!=0,"Required animation handler resolved");
            const auto rva=[&](uint32_t address){return address?address-image.base:0;};
            std::cout<<VersionName(entryPoint)<<": RPC55 RVA="<<std::hex<<rva(b.deathRpc)
                <<" RPC86 RVA="<<rva(b.animationRpc)<<" RPC166 RVA="<<rva(b.worldDeathRpc)
                <<" RPC32 RVA="<<rva(b.streamInRpc)<<" RPC163 RVA="<<rva(b.streamOutRpc)
                <<" netGame RVA="<<b.netGameGlobal-image.base<<" pools="<<b.netPools<<" players="<<b.poolsPlayers
                <<" localId="<<b.localId<<" playerArray="<<b.playerArray<<" infoRemote="<<b.infoRemote<<std::dec<<'\n';
        } else Check(b.deathRpc==0x1001D610&&b.playerArray==4&&b.localId==0x2F1C,"Complete R3 image native addresses");
    }
    std::cout<<"PASS: "<<checks<<" checks\n";
}
