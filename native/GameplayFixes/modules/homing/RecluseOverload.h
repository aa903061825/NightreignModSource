#pragma once
// Single-/two-affinity Elemental Overload. Only the casting player draws; the native magic shot
// sends the actual private Magic + slot. A replica never advances a local random stream.
// Pose, technique source, emitter keys, cost clearing and native guards follow Core 6cde07ad
// PlayerClone.h (SourcePose / EmitAsPlayerEx). No clone, action request or extra hook.
namespace recluse_overload {
constexpr int kProbe=9795200,kMagic=9795210,kCount=10;
struct Recipe {int effect,count,dmy[3];};
constexpr Recipe kRecipes[kCount]={
    {0,1,{5001}}, {0,1,{5002}}, {1800200,1,{5900}}, {1800300,0,{}},
    {0,2,{5001,5001}}, {0,1,{5085}}, {0,3,{5001,5001,5001}},
    {0,2,{5080,5001}}, {0,1,{5085}}, {1801500,1,{5072}}
};
constexpr bool Probe(int id) noexcept {return id>=kProbe && id<kProbe+kCount;}
constexpr int Choose(int src,unsigned draw) noexcept {
    const int first=src<4?0:4;
    const int pick=first+static_cast<int>(draw%(src<4?3u:5u));
    return pick>=src?pick+1:pick;
}
using UP=uintptr_t;
struct alignas(16) Vec {float x,y,z,w;};
struct alignas(16) Mat {float m[4][4];};
struct Guard {UP rva; uint8_t code[24];};
constexpr UP kDmyMatrixRva = 0x3CF760u;
constexpr UP kMatrixEulerRva = 0x600690u;
constexpr UP kChrMatrixRva = 0x3D1290u;
constexpr UP kShotEmitterRva = 0x4B1B90u;
constexpr UP kShotInitRva = 0x383AC0u;
constexpr UP kShotPoseRva = 0x384130u;
constexpr UP kShotFireRva = 0x383D20u;
constexpr UP kShotFreeRva = 0x383BA0u;
constexpr UP kShotMagicRva = 0x384800u;
constexpr Guard kGuards[]={
    {kDmyMatrixRva, {0x48,0x83,0xec,0x28,0x4d,0x8b,0xd0,0x48,0x8d,0x44,0x24,0x30,0x48,0x89,0x44,0x24,0x38,0x8b,0x02,0x89,0x44,0x24,0x30,0x48}},
    {kMatrixEulerRva, {0x48,0x8b,0xc4,0x48,0x89,0x58,0x18,0x55,0x48,0x8d,0x68,0xd8,0x48,0x81,0xec,0x20,0x01,0x00,0x00,0x0f,0x29,0x70,0xe8,0x48}},
    {kChrMatrixRva, {0x48,0x8b,0x41,0x60,0x0f,0x10,0x80,0x40,0x02,0x00,0x00,0x0f,0x10,0x88,0x50,0x02,0x00,0x00,0x0f,0x29,0x02,0x0f,0x10,0x80}},
    {kShotEmitterRva, {0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x48,0x83,0xec,0x20,0x49,0x8b,0xe8,0x8b,0xda,0x48,0x8b}},
    {kShotInitRva, {0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x89,0x11,0x48,0xc7,0x41,0x08,0xff,0xff,0xff,0xff,0xc7,0x41,0x10,0xff}},
    {kShotPoseRva, {0x48,0x8b,0xc4,0x53,0x48,0x81,0xec,0xc0,0x00,0x00,0x00,0x0f,0x29,0x70,0xe8,0x48,0x8b,0xd9,0x0f,0x29,0x78,0xd8,0x44,0x0f}},
    {kShotFireRva, {0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x55,0x48,0x8d,0x6c,0x24,0xa0,0x48,0x81,0xec,0x60,0x01,0x00,0x00,0x48}},
    {kShotFreeRva, {0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x8b,0x89,0x98,0x00,0x00,0x00,0x48,0x85,0xc9,0x74,0x2b,0x8b,0x41,0x18}},
    {kShotMagicRva, {0x48,0x89,0x5c,0x24,0x08,0x44,0x89,0x44,0x24,0x18,0x89,0x54,0x24,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41}},
};
bool Check() noexcept {
    for(const auto& g:kGuards)
        if(memcmp(reinterpret_cast<const void*>(gameBase+g.rva),g.code,sizeof g.code))return false;
    return true;
}
#ifdef OVERLOAD_SELF_TEST
UP TestNative(UP rva) noexcept;
template<typename T> T Native(UP rva) noexcept {return reinterpret_cast<T>(TestNative(rva));}
#else
template<typename T> T Native(UP rva) noexcept {return reinterpret_cast<T>(gameBase+rva);}
#endif
bool Finite(const Vec& v) noexcept {return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
bool Pose(uint8_t* actor,int dmy,Vec& pos,Vec& rot) noexcept {
    Mat root{},weapon{};
    Native<Mat*(__fastcall*)(void*,Mat*)>(kChrMatrixRva)(actor,&root);
    auto get=Native<bool(__fastcall*)(void*,const int*,Mat*)>(kDmyMatrixRva);
    const int body=dmy%1000;
    const bool found=get(actor,&dmy,&weapon)||get(actor,&body,&weapon);
    const auto& m=found?weapon:root;
    pos={m.m[3][0],m.m[3][1],m.m[3][2],1.f};
    if(!found&&body!=900)pos.y+=1.2f;
    // The hand can be in any other spell's windup. Use the player's forward axis for flight.
    Native<Vec*(__fastcall*)(Vec*,const Mat*)>(kMatrixEulerRva)(&rot,&root);
    rot.w=1.f;
    return Finite(pos)&&Finite(rot);
}
void Aim(uint8_t* request,Vec& pos,Vec& rot) noexcept {
    const auto* t=Read<uint8_t*>(request,kReqTargetBegin);
    if(!t||t==Read<uint8_t*>(request,kReqTargetEnd)||t[kTargetKind]!=kTargetChr)return;
    const uint64_t handle=Read<uint64_t>(t,kTargetHandle);
    void* foe=Usable(handle)?resolve(handle):nullptr;
    if(!foe)return;
    Vec at{};chrPosition(foe,&at.x);
    const float x=at.x-pos.x,z=at.z-pos.z;
    if(Finite(at)&&x*x+z*z>0.01f)rot.y=std::atan2(x,z);
}
bool Shoot(uint8_t* actor,uint8_t* request,int which,int ref,bool big) noexcept {
    Vec pos{},rot{};
    if(!Pose(actor,kRecipes[which].dmy[ref],pos,rot))return false;
    if(which==0||which==1||which==4||which==5||which==7)Aim(request,pos,rot);
    if(which==7&&ref==1){pos.x+=1.2f*std::sin(rot.y);pos.z+=1.2f*std::cos(rot.y);}
    const int slot=ref+(big?4:0);
    void* emitter=Native<void*(__fastcall*)(void*,int,void*)>(kShotEmitterRva)(actor+0x338,1000001+10*slot,actor);
    if(!emitter)return false;
    alignas(16) uint8_t shot[0x100]{};
    Native<void*(__fastcall*)(void*,void*)>(kShotInitRva)(shot,actor);
    bool ok=false;
    __try{
        Native<void(__fastcall*)(void*,int,int,int)>(kShotMagicRva)(shot,kMagic+which,slot,6);
        memset(shot+0xb4,0,0xd0-0xb4);
        Native<void(__fastcall*)(void*,const Vec*,const Vec*)>(kShotPoseRva)(shot,&pos,&rot);
        *reinterpret_cast<uint16_t*>(shot+0x40)=0x0101;
        *reinterpret_cast<int*>(shot+0x44)=0;
        // No magic/technique weapon fallback: never emit an unscaled or unrelated attack.
        if(Read<int>(shot,0xc)==kMagic+which&&Read<int>(shot,0x38)==6&&Read<int>(shot,0x18)>0)
            ok=Native<bool(__fastcall*)(void*,void*)>(kShotFireRva)(shot,emitter);
    }__finally{Native<void(__fastcall*)(void*)>(kShotFreeRva)(shot);}
    return ok;
}
bool Grant(uint8_t* actor,int id) noexcept {
    // Same game-guarded normal add as Core SinnerNative::ApplyEffect. Core/RF may own the entry detour.
    // Both native rows sync on add and expire normally.
    (void)Native<UP(__fastcall*)(void*,int,bool)>(0x3c7fd0)(actor,id,false);
    return true;
}
bool Draw(unsigned& value) noexcept {
    // 2^32-1 is divisible by both 3 and 5.
    do {
        if(BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&value),sizeof value,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)return false;
    }while(value==0xffffffffu);
    return true;
}
#ifdef OVERLOAD_SELF_TEST
auto drawRandom=&Draw;
#else
constexpr auto drawRandom=&Draw;
#endif
bool ready=false;
volatile LONG logged=0;
bool Dispatch(int id,uint8_t* request) {
    if(!ready||!Probe(id)||!request||!Read<uint8_t>(request,multishot::kReqOneShot))return false;
    const uint64_t handle=Read<uint64_t>(request,kReqOwner);
    auto* actor=Usable(handle)?static_cast<uint8_t*>(resolve(handle)):nullptr;
    if(!actor||actor!=weaponmaster::LocalPlayer()||
       !weaponmaster::HasEffect(actor,recluse_latent_gf::kCardOverload))return false;
    unsigned draw=0;
    if(!drawRandom(draw)){ModuleLog("COCKTAIL_OVERLOAD_RNG_FAILED");return false;}
    const int src=id-kProbe,which=Choose(src,draw);
    const auto& r=kRecipes[which];
    const bool big=weaponmaster::HasEffect(actor,recluse_latent_gf::kCardCocktailUp);
    bool ok=!r.effect||Grant(actor,r.effect);
    const int self=r.effect?int(weaponmaster::HasEffect(actor,r.effect)):-1;   // logs whether the self effect is really on
    for(int i=0;i<r.count;++i)if(!Shoot(actor,request,which,i,big))ok=false;
    if(!ok)InterlockedIncrement(&recluse_latent_gf::overloadFailed);
    if(InterlockedIncrement(&logged)<=48){
        char line[128]{};
        sprintf_s(line,"COCKTAIL_OVERLOAD|from=%d|to=%d|enlarged=%d|ok=%d|self=%d",src<4?8000+src:8006+src,
                  which<4?8000+which:8006+which,int(big),int(ok),self);
        ModuleLog(line);
    }
    return ok;
}
}

