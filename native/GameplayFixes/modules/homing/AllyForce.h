//  守护者的风: ally projectile protection.
// a player's force field never pushes a player's bullet.
//
// nightreign.exe 0x69E0DC2A, static (re/ in the task):
//  - Bullets with Bullet.attachEffectType 1 Force / 2 / 3 Dark Force / 4 / 5 register a field every frame
//    (0x14034F5E3 switch -> 0x140359C80, node +0x10 handle, +0x39 type). The field pass 0x140361320 walks
//    every field x every bullet: victim flag 0x14034DA70 (1 isHitForceMagic, 2 isHitFlare, 3 isHitDarkForceMagic,
//    4/5 force-erase A/B), then this check, the only caller of which is 0x140361438:
//    bool 0x14052CE40(BulletIns* victim, BulletIns* field, bool ownOnly)
//      ownOnly (type 4): same owner (+0xB0). Otherwise the team of each owner (0x14034D1A0: chr +0x74, charm
//      stateInfo 132 -> 15, chr +0x338 override; world geometry 0x1E; else 0) picks a relation object from
//      0x14398D410[victim*81 + field] that is called with {oppose 1, friendly 0, self 0, same owner}.
//  - Teams 1/2/4 are friends in that table, so natively only enemy bullets get pushed. Players still saw the
//    Guardian's winds push teammates' arrows and 大饼 copies, so some owner reaches a hostile pair; the log
//    line below names both teams so the cause can be found.
//
// Pure part first (self-tested by AllyForceTests.cpp with ALLY_FORCE_LOGIC_ONLY); the runtime part is included
// by LionVolley.cpp inside its anonymous namespace (uses gameBase, resolve, Read, Usable, ModuleLog).
namespace ally_force {
enum Side : int { Other=0, Local=1, Teammate=2 };
// World chr manager (+0x174E8 local player, 0x1403D4180) and the HUD remote-PC list (0x1406AF500, teammates).
constexpr uintptr_t kWorldGlobalRva=0x3c0f0a8, kWorldLocalPlayer=0x174e8;
constexpr uintptr_t kPartyGlobalRva=0x3c13258, kPartyList=0xdc8, kPartyCount=0x14, kPartyHandles=0x28, kPartyStride=0x30;
constexpr int kMaxParty=16;
constexpr uintptr_t kChrHandle=0x08, kBulletOwner=0xb0, kBulletParamId=0xa4;

constexpr bool Blocks(bool pushes,bool ownOnly,int victim,int field) noexcept {
    return pushes&&!ownOnly&&victim!=Other&&field!=Other;
}
// Local player by pointer, teammates by handle in the HUD list. Invading PlayerIns (sinners) are in neither.
inline int SideOf(const uint8_t* chr,const uint8_t* local,const uint8_t* list) noexcept {
    if(!chr)return Other;
    if(chr==local)return Local;
    if(!list)return Other;
    int count=0;memcpy(&count,list+kPartyCount,sizeof count);
    if(count<=0||count>kMaxParty)return Other;
    uint64_t handle=0;memcpy(&handle,chr+kChrHandle,sizeof handle);
    if(static_cast<uint32_t>(handle)==0xffffffffu)return Other;
    for(int i=0;i<count;++i){
        uint64_t h=0;memcpy(&h,list+kPartyHandles+static_cast<uintptr_t>(i)*kPartyStride,sizeof h);
        if(h==handle)return Teammate;
    }
    return Other;
}

#ifndef ALLY_FORCE_LOGIC_ONLY
constexpr uintptr_t kCheckRva=0x52ce40;
constexpr uint8_t kCheckBytes[]={0x40,0x56,0x57,0x48,0x83,0xec,0x28,0x4c,0x8b,0x92,0xb0,0x00,0x00,0x00,0x48,0x8b,0xf1,0x48,0x8b,0x81,0xb0,0x00,0x00,0x00};
constexpr uintptr_t kTeamRva=0x34d1a0;   // uint8_t* Team(BulletIns*, uint8_t* out): the team the check uses
constexpr uint8_t kTeamBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xda,0xc6,0x02,0x00,0x48,0x8b,0x91,0xb0,0x00,0x00,0x00,0x48,0x8b,0xc2,0x48,0xc1};
constexpr uintptr_t kPartyFnRva=0x6af500;   // mov rax,[0x143C13258]; mov rax,[rax+0xDC8]; ret
constexpr uint8_t kPartyFnBytes[]={0x48,0x8b,0x05,0x51,0x3d,0x56,0x03,0x48,0x8b,0x80,0xc8,0x0d,0x00,0x00,0xc3};
constexpr uintptr_t kLocalFnRva=0x3d4180;   // mov rax,[0x143C0F0A8]; ...; cmp [rax+0x174E8],rcx
constexpr uint8_t kLocalFnBytes[]={0x48,0x8b,0x05,0x21,0xaf,0x83,0x03,0x48,0x85,0xc0,0x74,0x0c,0x48,0x39,0x88,0xe8,0x74,0x01,0x00};
constexpr uintptr_t kKindSlot=2;   // entity vtable slot 2: 1 = character

// The caller tests all of eax (0x14036143D) and sets only r8b: return a clean int, pass r8 through untouched.
using CheckFn=int(__fastcall*)(uint8_t*,uint8_t*,uint64_t);
using TeamFn=uint8_t*(__fastcall*)(uint8_t*,uint8_t*);
using KindFn=int(__fastcall*)(void*);
CheckFn originalCheck=nullptr;
TeamFn team=nullptr;
bool ready=false;
volatile LONG blocked=0;

template<size_t N> bool Same(uintptr_t base,uintptr_t rva,const uint8_t (&bytes)[N]) noexcept {
    return memcmp(reinterpret_cast<const void*>(base+rva),bytes,N)==0;
}
bool Guard(uintptr_t base) noexcept {
    if(!Same(base,kCheckRva,kCheckBytes)||!Same(base,kTeamRva,kTeamBytes)||!Same(base,kPartyFnRva,kPartyFnBytes)||!Same(base,kLocalFnRva,kLocalFnBytes))return false;
    team=reinterpret_cast<TeamFn>(base+kTeamRva);
    return true;
}
int OwnerSide(uint8_t* bullet) noexcept {
    __try {
        if(!bullet||!resolve)return Other;
        const uint64_t owner=Read<uint64_t>(bullet,kBulletOwner);
        if(!Usable(owner))return Other;
        auto* chr=static_cast<uint8_t*>(resolve(owner));
        if(!chr)return Other;
        const auto* vtable=*reinterpret_cast<const uintptr_t* const*>(chr);
        if(reinterpret_cast<KindFn>(vtable[kKindSlot])(chr)!=1)return Other;
        auto* world=*reinterpret_cast<uint8_t**>(gameBase+kWorldGlobalRva);
        auto* local=world?*reinterpret_cast<uint8_t**>(world+kWorldLocalPlayer):nullptr;
        auto* party=*reinterpret_cast<uint8_t**>(gameBase+kPartyGlobalRva);
        auto* list=party?*reinterpret_cast<uint8_t**>(party+kPartyList):nullptr;
        return SideOf(chr,local,list);
    } __except(EXCEPTION_EXECUTE_HANDLER){return Other;}
}
void Report(uint8_t* victim,uint8_t* field,int victimSide,int fieldSide,LONG n) noexcept {
    uint8_t victimTeam=0xff,fieldTeam=0xff;int victimId=-1,fieldId=-1;
    __try {
        team(victim,&victimTeam);team(field,&fieldTeam);
        victimId=Read<int>(victim,kBulletParamId);fieldId=Read<int>(field,kBulletParamId);
    } __except(EXCEPTION_EXECUTE_HANDLER){}
    char line[192]{};
    sprintf_s(line,"ALLY_FORCE_BLOCKED|n=%ld|bullet=%d|side=%d|team=%u|field=%d|field_side=%d|field_team=%u",
              n,victimId,victimSide,unsigned(victimTeam),fieldId,fieldSide,unsigned(fieldTeam));
    ModuleLog(line);
}
int __fastcall HookCheck(uint8_t* victim,uint8_t* field,uint64_t r8) {
    const int pushes=originalCheck(victim,field,r8);
    const bool ownOnly=(r8&0xff)!=0;
    if(!pushes||ownOnly)return pushes;
    const int victimSide=OwnerSide(victim);
    if(victimSide==Other)return pushes;   // enemy bullets in a player's wind: pushed as before
    const int fieldSide=OwnerSide(field);
    if(!Blocks(pushes!=0,ownOnly,victimSide,fieldSide))return pushes;   // an enemy's wind still pushes players' arrows
    const LONG n=InterlockedIncrement(&blocked);
    if(n<=16||n%500==0)Report(victim,field,victimSide,fieldSide,n);
    return false;
}
#endif
}
