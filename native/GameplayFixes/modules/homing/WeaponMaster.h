// 武器大师: weapon switches trigger a backstep attack. Motion and enchantment determine the wave.

// Included by LionVolley.cpp inside its anonymous namespace before MultiShot.h (uses gameBase, resolve, Read, Usable, ModuleLog).
// While SpEffect 8972161 (stateInfo 2389) is on, every backstep attack (030400/032400) fires two probes 9790000 on the right
// weapon's dummy 120 (blade tip) two frames apart, then the wave 9790001 (dummy 220) and the ground wave 9790002 (dummy 280).
// Create: the local player's 9790001 / 9790002 become the variant of the right weapon's shape and element; the one that does
//   not fit the shape is not created. Shape = EquipParamWeapon.wepType (thrust: thrusting swords, spears; strike: hammers,
//   flails, colossal weapons, fists; else slash). Element = the right-hand enchant (an active SpEffect of spCategory 162, its
//   spAttribute), else the weapon's own: the largest non-physical base damage when it is at least half the physical one,
//   else the first of its behavior SpEffects (EquipParamWeapon.spEffectBehaviorId0-2) whose SpEffectParam row has an
//   ailment spAttribute (read from the loaded param table, so new weapons need nothing), else none. Replicas arrive
//   with the variant id and are left alone.
// Spawn: a slash variant (and its lightning arcs) turns around its flight axis so that its width follows the blade: the
//   new side axis = the tip's movement between the owner's last two probes, taken across the flight direction (the sign
//   closest to the old side axis, handedness kept). Absolute, so a second pass changes nothing.
// Moves: nightreign.exe 0x140668B30 (PlayerIns vtable
//   +0x328, slot 0x142C30B20; 5 args: chr, judge, hand, flags, byte allow-arrow-offset) returns the BehaviorParam_PC id of a TAE
//   judge: hero variation first, then V, then V//100*100 for judges < 1000. While the trigger 8972161 is on, a native move-hit id
//   comes back as its private copy (WeaponMasterMoves.h: no guard-counter / backstep tags, guard-counter MV).
#include "WeaponMasterMoves.h"
#include "../WeaponMasterFull.h"
namespace weaponmaster {
constexpr int kProbe=9790000,kWave=9790001,kGround=9790002,kSlash=9790010,kThrust=9790030,kStrike=9790050,kTrail=9790090;
constexpr int kElements=12;
constexpr uintptr_t kReqBulletId=0x04,kReqOwner=0x10,kEmitterBullet=0x334,kEmitterOwner=0x340;
// Right weapon: PlayerIns+0x670 equipment E (0x14066CDB8 MOV RCX,[RCX+0x670]); current right slot = E+8 (0x1403812C6
// MOV EDX,1 -> 0x1404CD79E MOV EAX,[RCX+RBX*4+4]) as index 2*slot+1 of the param id array E+0x9C (0x1403818D1).
constexpr uintptr_t kPlayerEquip=0x670,kEquipRightSlot=0x08,kEquipIds=0x9c;
constexpr uintptr_t kEquipRva=0x66cdb8;constexpr uint8_t kEquipBytes[]={0x48,0x8b,0x89,0x70,0x06,0x00,0x00};
constexpr uintptr_t kSlotRva=0x3812c6;constexpr uint8_t kSlotBytes[]={0xba,0x01,0x00,0x00,0x00,0xe8,0x90,0xc4,0x14,0x00};
constexpr uintptr_t kSlotReadRva=0x4cd79e;constexpr uint8_t kSlotReadBytes[]={0x8b,0x44,0x99,0x04};
constexpr uintptr_t kIdReadRva=0x3818d1;constexpr uint8_t kIdReadBytes[]={0x8b,0x84,0x93,0x9c,0x00,0x00,0x00};
// EquipParamWeapon row lookup (Core WeaponSell.h Rarity: wrap init 0xEA9A60, find 0xEA7FC0, row at wrap+8; drops +N digits).
constexpr uintptr_t kRowRva=0xea7fc0;constexpr uint8_t kRowBytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48};
constexpr uintptr_t kWrapRva=0xea9a60;constexpr uint8_t kWrapBytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57};
// Param tables: CS::SoloParamRepository = [0x143C28880] (0x140EA8000 MOV RCX,[RIP+0x2D80879] in the weapon find);
// GetParamResCap 0x140E9E680: slot i < 0xFE at repo+0x48*i, +0x80 count, +0x88 first res cap; res+0x80 -> +0x80 = the PARAM
// file. Find by id (0x140EA806F..0x140EA811D): index {u32 id, s32 row} at align16(t + s32[t-0x10]), count s32[t-0xC], sorted
// unsigned; row data offset by format t[0x2D]&0x7F: 2 u32 t+row*12+0x34; 3 u32 +0x44; 4 u64 t+row*24+0x48 if t[0x2E]&2 else
// u32 +0x44; 5 the same but u64 only when t[0x2D]&0x80 too. Param type: t[0x2D]&0x80 -> chars at t+u64[t+0x10], else t+0x0C.
constexpr uintptr_t kRepoRva=0x3c28880;
constexpr uintptr_t kRepoLoadRva=0xea8000;constexpr uint8_t kRepoLoadBytes[]={0x48,0x8b,0x0d,0x79,0x08,0xd8,0x02};
constexpr uintptr_t kResCapRva=0xe9e680;constexpr uint8_t kResCapBytes[]={0x81,0xfa,0xfe,0x00,0x00,0x00,0x7d,0x24,0x48,0x63,0xd2,0x48,0x8d,0x04,0xd2,
    0x44,0x3b,0x84,0xc1,0x80,0x00,0x00,0x00,0x73,0x13,0x41,0x8b,0xc0,0x48,0x8d,0x14,0xd2,0x48,0x03,0xd0,0x48,0x8b,0x84,0xd1,0x88,0x00,0x00,0x00,0xc3};
constexpr uintptr_t kFindRva=0xea806f;constexpr uint8_t kFindBytes[]={0x4c,0x63,0x52,0xf0,0x49,0x83,0xc2,0x0f,0x49,0x83,0xe2,0xf0,0x4c,0x03,0xd2,0x8b,
    0xf3,0x44,0x8b,0x42,0xf4,0x41,0x83,0xe8,0x01};
constexpr uintptr_t kFormatRva=0xea80b5;constexpr uint8_t kFormatBytes[]={0x45,0x8b,0x44,0xc2,0x04,0x45,0x85,0xc0,0x78,0x61,0x44,0x0f,0xb6,0x4a,0x2d,
    0x41,0x8b,0xc9,0x83,0xe1,0x7f,0x83,0xe9,0x02,0x74,0x46,0x83,0xe9,0x01,0x74,0x37,0x83,0xe9,0x01,0x74,0x1b,0x83,0xf9,0x01,0x75,0x3f,
    0x4b,0x8d,0x04,0x40,0x45,0x84,0xc9,0x79,0x1e,0xf6,0x42,0x2e,0x02,0x74,0x18,0x48,0x8b,0x5c,0xc2,0x48,0xeb,0x29,0x4b,0x8d,0x04,0x40,
    0xf6,0x42,0x2e,0x02,0x74,0x07,0x48,0x8b,0x5c,0xc2,0x48,0xeb,0x18,0x8b,0x5c,0x82,0x44,0xeb,0x12,0x4b,0x8d,0x0c,0x40,0x8b,0x5c,0x8a,
    0x44,0xeb,0x08,0x4b,0x8d,0x0c,0x40,0x8b,0x5c,0x8a,0x34,0x48,0x03,0xda};
// EquipParamWeapon fields (paramdef; rarity 0x240 = Core's runtime read): base damage, ailment behaviors, wepType.
constexpr uintptr_t kWepPhys=0xc8,kWepMag=0xca,kWepFire=0xcc,kWepThun=0xce,kWepDark=0x18c,kWepBehavior=0x44,kWepType=0x1a6;
// Local player (multishot proof 0x1403D4180: MOV RAX,[0x143C0F0A8]; CMP [RAX+0x174E8],RCX).
constexpr uintptr_t kLocalRva=0x3d4180;
constexpr uint8_t kLocalBytes[]={0x48,0x8b,0x05,0x21,0xaf,0x83,0x03,0x48,0x85,0xc0,0x74,0x0c,0x48,0x39,0x88,0xe8,0x74,0x01,0x00};
constexpr uintptr_t kWorldRva=0x3c0f0a8,kWorldLocalPlayer=0x174e8;
// SpEffect list (multishot proof): ChrIns+0x190 controller (+0x10 owner, +0x08 head); node +0 param row, +0x38 next,
// +0x68 flags (0x800C0003 = not active). SpEffectParam row: spCategory s16 +0x13E (WylderEnchantGuard), spAttribute u8 +0x155.
constexpr uintptr_t kChrEffects=0x190,kListOwner=0x10,kListHead=0x08,kNodeParam=0x00,kNodeNext=0x38,kNodeFlags=0x68;
constexpr uint32_t kNodeInactive=0x800C0003u;
constexpr uintptr_t kSpCategory=0x13e,kSpAttribute=0x155;
constexpr int16_t kRightEnchant=162;

using WrapFn=void(__fastcall*)(void*,int);
using RowFn=void(__fastcall*)(void*,int);
bool ready=false;
WrapFn wrapInit=nullptr;RowFn findRow=nullptr;
volatile LONG made[3]{},dropped=0,foreign=0,rolled=0,unrolled=0,createLogs=0,rollLogs=0,paramLogs=0;
volatile LONG spSlot=-1,paramState=0;   // SpEffectParam slot in the repository; 0 unchecked, 1 table lookup agrees with the game, -1 off

template<size_t N> bool Same(uintptr_t rva,const uint8_t (&bytes)[N]) noexcept {
    return memcmp(reinterpret_cast<const void*>(gameBase+rva),bytes,N)==0;
}
bool Guard() noexcept {
    if(!(Same(kEquipRva,kEquipBytes)&&Same(kSlotRva,kSlotBytes)&&Same(kSlotReadRva,kSlotReadBytes)&&Same(kIdReadRva,kIdReadBytes)&&
         Same(kRowRva,kRowBytes)&&Same(kWrapRva,kWrapBytes)&&Same(kLocalRva,kLocalBytes)))return false;
    if(!(Same(kRepoLoadRva,kRepoLoadBytes)&&Same(kResCapRva,kResCapBytes)&&Same(kFindRva,kFindBytes)&&Same(kFormatRva,kFormatBytes)))
        InterlockedExchange(&paramState,-1);   // weapon ailments off, the rest stays
    wrapInit=reinterpret_cast<WrapFn>(gameBase+kWrapRva);findRow=reinterpret_cast<RowFn>(gameBase+kRowRva);
    return true;
}
void* LocalPlayer() noexcept {
    const auto* world=*reinterpret_cast<uint8_t* const*>(gameBase+kWorldRva);
    return world?*reinterpret_cast<void* const*>(world+kWorldLocalPlayer):nullptr;
}
int FromAttribute(uint8_t a) noexcept {
    switch(a){case 10:return 1;case 11:return 2;case 12:return 3;case 13:return 4;case 22:return 5;case 23:return 6;
              case 20:return 7;case 21:return 8;case 24:return 9;case 25:return 10;case 26:return 11;default:return 0;}
}
// The PARAM file of repository slot i, or null.
const uint8_t* SlotTable(const uint8_t* repo,int i) noexcept {
    if(!repo||i<0||i>=0xfe||Read<uint32_t>(repo,0x80+0x48*i)==0)return nullptr;
    const auto* res=Read<const uint8_t*>(repo,0x88+0x48*i);if(!res)return nullptr;
    const auto* file=Read<const uint8_t*>(res,0x80);return file?Read<const uint8_t*>(file,0x80):nullptr;
}
bool TypeIs(const uint8_t* t,const char* type) noexcept {
    const bool offset=(Read<uint8_t>(t,0x2d)&0x80)!=0;
    const uint64_t at=offset?Read<uint64_t>(t,0x10):0x0c;
    if(offset&&(at<0x30||at>(64ull<<20)))return false;
    return strncmp(reinterpret_cast<const char*>(t+at),type,32)==0;
}
// Same lookup as the game's find (see kFindRva / kFormatRva).
const uint8_t* ParamRow(const uint8_t* t,uint32_t id) noexcept {
    const auto* index=t+((static_cast<int64_t>(Read<int32_t>(t-0x10,0))+15)&~int64_t(15));
    int lo=0,hi=Read<int32_t>(t-0xc,0)-1,row=-1;
    while(lo<=hi){
        const int mid=(lo+hi)>>1;const uint32_t key=Read<uint32_t>(index,8*static_cast<uintptr_t>(mid));
        if(key==id){row=Read<int32_t>(index,8*static_cast<uintptr_t>(mid)+4);break;}
        if(id<key)hi=mid-1;else lo=mid+1;
    }
    if(row<0)return nullptr;
    const uint8_t f=Read<uint8_t>(t,0x2d);const bool wide=(Read<uint8_t>(t,0x2e)&2)!=0;const uintptr_t r=static_cast<uintptr_t>(row);
    uint64_t at=0;
    switch(f&0x7f){
        case 2:at=Read<uint32_t>(t,r*12+0x34);break;
        case 3:at=Read<uint32_t>(t,r*12+0x44);break;
        case 4:at=wide?Read<uint64_t>(t,r*24+0x48):Read<uint32_t>(t,r*12+0x44);break;
        case 5:at=(wide&&(f&0x80))?Read<uint64_t>(t,r*24+0x48):Read<uint32_t>(t,r*12+0x44);break;
        default:return nullptr;
    }
    return at?t+at:nullptr;
}
const uint8_t* Repo() noexcept {return *reinterpret_cast<const uint8_t* const*>(gameBase+kRepoRva);}
// SpEffectParam row by id; null when the table lookup is off or the row is missing.
const uint8_t* SpEffectRow(int id) noexcept {
    if(id<=0||paramState<0)return nullptr;
    const auto* repo=Repo();
    int slot=spSlot;
    const uint8_t* t=slot>=0?SlotTable(repo,slot):nullptr;
    if(!t||!TypeIs(t,"SP_EFFECT_PARAM_ST")){
        t=nullptr;
        for(int i=0;i<0xfe&&!t;++i){const auto* c=SlotTable(repo,i);if(c&&TypeIs(c,"SP_EFFECT_PARAM_ST")){t=c;slot=i;}}
        if(!t)return nullptr;
        InterlockedExchange(&spSlot,slot);
    }
    return ParamRow(t,static_cast<uint32_t>(id));
}
// Once: the same lookup on EquipParamWeapon (slot 0) must give the game's own row for this weapon, else the lookup stays off.
void CheckParams(int weapon,const uint8_t* native) noexcept {
    if(paramState!=0||weapon<0||!native)return;
    bool ok=false;
    __try{const auto* t=SlotTable(Repo(),0);ok=t&&TypeIs(t,"EQUIP_PARAM_WEAPON_ST")&&ParamRow(t,static_cast<uint32_t>(weapon/100*100))==native;}
    __except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
    InterlockedExchange(&paramState,ok?1:-1);
    char line[128]{};sprintf_s(line,"WEAPON_MASTER_PARAMS|weapon=%d|agree=%u",weapon,unsigned(ok));ModuleLog(line);
}
// Ailment element of a behavior SpEffect (5..11), else 0.
int FromAilment(int sp) noexcept {
    __try{
        const auto* row=SpEffectRow(sp);if(!row)return 0;
        const int e=FromAttribute(Read<uint8_t>(row,kSpAttribute));return e>=5?e:0;
    }__except(EXCEPTION_EXECUTE_HANDLER){
        if(InterlockedExchange(&paramState,-1)>=0)ModuleLog("WEAPON_MASTER_PARAMS|fault|ailments_off");
        return 0;
    }
}
// 0 slash, 1 thrust, 2 strike (EquipParamWeapon.wepType)
int ShapeOf(uint16_t type) noexcept {
    switch(type){case 15:case 16:case 25:case 28:case 90:return 1;
                 case 21:case 23:case 24:case 33:case 35:case 41:case 88:return 2;default:return 0;}
}
int EnchantElement(uint8_t* chr) noexcept {
    auto* list=Read<uint8_t*>(chr,kChrEffects);
    if(!list||Read<uint8_t*>(list,kListOwner)!=chr)return 0;
    auto* node=Read<uint8_t*>(list,kListHead);
    for(unsigned i=0;node&&i<1024;++i){
        if(!(Read<uint32_t>(node,kNodeFlags)&kNodeInactive)){
            const auto* param=Read<const uint8_t*>(node,kNodeParam);
            if(param&&Read<int16_t>(param,kSpCategory)==kRightEnchant){const int e=FromAttribute(Read<uint8_t>(param,kSpAttribute));if(e)return e;}
        }
        auto* next=Read<uint8_t*>(node,kNodeNext);if(next==node)break;node=next;
    }
    return 0;
}
int RightWeapon(uint8_t* player) noexcept {
    auto* equip=Read<uint8_t*>(player,kPlayerEquip);if(!equip)return -1;
    const int slot=Read<int>(equip,kEquipRightSlot);if(slot<0||slot>2)return -1;
    return Read<int>(equip,kEquipIds+4*(2*slot+1));
}
const uint8_t* WeaponRow(int id) noexcept {
    alignas(8) uint8_t w[0x40]{};
    *reinterpret_cast<int*>(w)=-1;*reinterpret_cast<int*>(w+0x10)=-1;*reinterpret_cast<int*>(w+0x18)=-1;
    wrapInit(w+0x18,-1);findRow(w,id);
    return *reinterpret_cast<const uint8_t**>(w+8);
}
int WeaponElement(const uint8_t* row) noexcept {
    const unsigned phys=Read<uint16_t>(row,kWepPhys);
    const unsigned v[4]={Read<uint16_t>(row,kWepMag),Read<uint16_t>(row,kWepFire),Read<uint16_t>(row,kWepThun),Read<uint16_t>(row,kWepDark)};
    int best=-1;unsigned top=0;
    for(int i=0;i<4;++i)if(v[i]>top){top=v[i];best=i;}
    if(best>=0&&top*2>=phys)return best+1;
    for(int k=0;k<3;++k){const int e=FromAilment(Read<int>(row,kWepBehavior+4*k));if(e)return e;}
    return 0;
}
// Called from HookCreate for 9790001 / 9790002; true = do not create this one.
bool OnCreate(uint8_t* request,int id) noexcept {
    if(!ready)return false;
    void* owner=nullptr;
    const uint64_t handle=Read<uint64_t>(request,kReqOwner);
    if(Usable(handle))owner=resolve(handle);
    if(!owner||owner!=LocalPlayer()){InterlockedIncrement(&foreign);return false;}
    auto* chr=static_cast<uint8_t*>(owner);
    const int weapon=RightWeapon(chr);
    const uint8_t* row=weapon>=0?WeaponRow(weapon):nullptr;
    CheckParams(weapon,row);
    const uint16_t type=row?Read<uint16_t>(row,kWepType):0xffff;
    const int shape=row?ShapeOf(type):0;
    if((id==kGround)!=(shape==2)){InterlockedIncrement(&dropped);return true;}
    int element=EnchantElement(chr);const bool enchant=element!=0;
    if(!enchant&&row)element=WeaponElement(row);
    const int to=(shape==0?kSlash:shape==1?kThrust:kStrike)+element;
    *reinterpret_cast<int*>(request+kReqBulletId)=to;
    InterlockedIncrement(&made[shape]);
    wm6::Wave(chr,to,false);
    InterlockedIncrement(&createLogs);{
        char line[160]{};
        sprintf_s(line,"WEAPON_MASTER_WAVE|weapon=%d|wepType=%d|shape=%d|element=%d|enchant=%u|bullet=%d",weapon,row?int(type):-1,shape,element,
                  unsigned(enchant),to);
        ModuleLog(line);
    }
    return false;
}

// Separate histories prevent same-frame A,A,B,B from replacing A with B.
struct Probes {uint64_t owner;float p[2][3];ULONGLONG t[2];unsigned n;};
Probes samples[2][8]{};
SRWLOCK probeLock=SRWLOCK_INIT;
constexpr ULONGLONG kProbeGapMs=500,kProbeAgeMs=1500;
constexpr float kMinSwing=0.03f;   // m across the flight direction; less = no roll
void Record(uint64_t owner,const float* m,bool carian=false) noexcept {
    auto& probes=samples[carian?1:0];
    const ULONGLONG now=GetTickCount64();
    AcquireSRWLockExclusive(&probeLock);
    Probes* slot=nullptr;Probes* oldest=&probes[0];
    for(auto& s:probes){if(s.owner==owner){slot=&s;break;}if(s.t[1]<oldest->t[1])oldest=&s;}
    if(!slot){slot=oldest;*slot=Probes{};slot->owner=owner;}
    slot->p[0][0]=slot->p[1][0];slot->p[0][1]=slot->p[1][1];slot->p[0][2]=slot->p[1][2];slot->t[0]=slot->t[1];
    slot->p[1][0]=m[3];slot->p[1][1]=m[7];slot->p[1][2]=m[11];slot->t[1]=now;
    if(slot->n<2)++slot->n;
    ReleaseSRWLockExclusive(&probeLock);
}
bool Swing(uint64_t owner,float* d,bool carian=false) noexcept {
    const auto& probes=samples[carian?1:0];
    const ULONGLONG now=GetTickCount64();bool ok=false;
    AcquireSRWLockShared(&probeLock);
    for(const auto& s:probes){
        if(s.owner!=owner||s.n<2)continue;
        if(s.t[1]-s.t[0]<=kProbeGapMs&&now-s.t[1]<=kProbeAgeMs){for(int i=0;i<3;++i)d[i]=s.p[1][i]-s.p[0][i];ok=true;}
        break;
    }
    ReleaseSRWLockShared(&probeLock);
    return ok;
}
// m = 3 rows of the spawn 4x4: column 0 side, 1 up, 2 forward, 3 position. False = left unchanged; deg = the turn made.
bool RollTo(float* m,const float* d,float* deg) noexcept {
    float f[3]={m[2],m[6],m[10]},s[3]={m[0],m[4],m[8]},u[3]={m[1],m[5],m[9]};
    const float lf=std::sqrt(f[0]*f[0]+f[1]*f[1]+f[2]*f[2]),ls=std::sqrt(s[0]*s[0]+s[1]*s[1]+s[2]*s[2]),lu=std::sqrt(u[0]*u[0]+u[1]*u[1]+u[2]*u[2]);
    if(!(lf>1e-4f)||!(ls>1e-4f)||!(lu>1e-4f))return false;
    for(auto& x:f)x/=lf;
    const float along=d[0]*f[0]+d[1]*f[1]+d[2]*f[2];
    float n[3]={d[0]-along*f[0],d[1]-along*f[1],d[2]-along*f[2]};
    const float ln=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
    if(!(ln>=kMinSwing))return false;
    for(auto& x:n)x/=ln;
    if(n[0]*s[0]+n[1]*s[1]+n[2]*s[2]<0)for(auto& x:n)x=-x;
    const float c[3]={f[1]*s[2]-f[2]*s[1],f[2]*s[0]-f[0]*s[2],f[0]*s[1]-f[1]*s[0]};   // f x s
    const float hand=(c[0]*u[0]+c[1]*u[1]+c[2]*u[2])<0?-1.f:1.f;
    const float up[3]={hand*(f[1]*n[2]-f[2]*n[1]),hand*(f[2]*n[0]-f[0]*n[2]),hand*(f[0]*n[1]-f[1]*n[0])};
    const float cosr=(n[0]*s[0]+n[1]*s[1]+n[2]*s[2])/ls;
    m[0]=n[0]*ls;m[4]=n[1]*ls;m[8]=n[2]*ls;
    m[1]=up[0]*lu;m[5]=up[1]*lu;m[9]=up[2]*lu;
    *deg=std::acos(cosr>1.f?1.f:cosr<-1.f?-1.f:cosr)*57.29578f;
    return true;
}
// ---- moves ----
constexpr int kTrigger=8972161;
constexpr uintptr_t kBehaviorRva=0x668b30,kBehaviorSlotRva=0x2c30b20;   // PlayerIns vtable 0x142C307F8 index 101
constexpr uint8_t kBehaviorBytes[]={0x89,0x54,0x24,0x10,0x55,0x56,0x57,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0x6c,0x24,0xd9,
    0x48,0x81,0xec,0x88,0x00,0x00,0x00,0x48,0x8b,0x01,0x45,0x8b,0xf9,0x41,0x8b,0xf0};
constexpr uintptr_t kNodeId=0x08;   // SpEffect node id (MultiShot.h proof 0x1405060D9)
bool movesReady=false;
volatile LONG movesSwapped=0,movesLogs=0;
bool BehaviorGuard() noexcept {
    return Same(kBehaviorRva,kBehaviorBytes)&&
           Read<uintptr_t>(reinterpret_cast<const void*>(gameBase+kBehaviorSlotRva),0)==gameBase+kBehaviorRva;
}
// Private copy of a native move-hit row, -1 when the id is not one.
int PrivateMove(int id) noexcept {
    int lo=0,hi=kMoveRowCount-1;
    while(lo<=hi){
        const int mid=(lo+hi)>>1;const int key=kMoveRows[mid][0];
        if(key==id)return kMoveRows[mid][1];
        if(id<key)hi=mid-1;else lo=mid+1;
    }
    return -1;
}
bool HasEffect(uint8_t* chr,int id) noexcept {
    auto* list=Read<uint8_t*>(chr,kChrEffects);
    if(!list||Read<uint8_t*>(list,kListOwner)!=chr)return false;
    auto* node=Read<uint8_t*>(list,kListHead);
    for(unsigned i=0;node&&i<1024;++i){
        if(Read<int>(node,kNodeId)==id&&!(Read<uint32_t>(node,kNodeFlags)&kNodeInactive))return true;
        auto* next=Read<uint8_t*>(node,kNodeNext);if(next==node)break;node=next;
    }
    return false;
}

#include "WeaponMasterLink.h"
// The native resolver receives its original judge, flags, hand and arrow mode.
// Every private fallback is an inert row even when the module is unavailable.
int LinkedJudge(void* actor,int token) noexcept {
    if(!movesReady||!ready||!actor||token<9720||token>=9740)return 0;
    __try{
        auto* chr=static_cast<uint8_t*>(actor);
        if(!HasEffect(chr,kTrigger))return 0;
        const auto& route=dispatch[token-9720];
        return HasEffect(chr,route[1])?route[0]:0;
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}

// Private hits retain the native reach, impact, statuses and grip. Scale only the
// physical/element MV sum to the previous switch; no intercept of a normal R2.
int FullMove(void* actor,int id) noexcept {
    int lo=0,hi=static_cast<int>(sizeof(heavyHits)/sizeof(heavyHits[0]));
    while(lo<hi){
        const int m=lo+(hi-lo)/2;
        if(heavyHits[m][0]<id)lo=m+1;else hi=m;
    }
    constexpr int n=static_cast<int>(sizeof(heavyHits)/sizeof(heavyHits[0]));
    if(lo==n||heavyHits[lo][0]!=id)return -1;
    __try{
        auto* chr=static_cast<uint8_t*>(actor);
        if(!HasEffect(chr,kTrigger))return -1;
        const int key=autoheavy::Lookup(RightWeapon(chr),1);
        for(int j=lo;j<n && heavyHits[j][0]==id;++j)if(heavyHits[j][1]==key)return heavyHits[j][2];
    }__except(EXCEPTION_EXECUTE_HANDLER){return -1;}
    return -1;
}
// Missing 9xxx affix rows fall back to an unrelated melee row. Use the corresponding
// native, same-affix projectile only inside LinkedJudge, after validating the gate.
int LinkedRow(int judge,int nativeId) noexcept {
 if(judge>=9000&&judge<=9085&&nativeId==900000000+judge-9000)return 900200000+judge-9000;
 return nativeId;
}
// The internal 11000 has no Type1 140/380. Only its automatic swing may use the class donor.
int InternalMove(void* actor,int judge,int nativeId) noexcept {
 if(nativeId>0||!actor||!movesReady||(judge!=140&&judge!=380))return nativeId;
 __try{
  auto* chr=static_cast<uint8_t*>(actor);
  if(RightWeapon(chr)/100==110&&HasEffect(chr,kTrigger))return 101800000+judge;
 }__except(EXCEPTION_EXECUTE_HANDLER){}
 return nativeId;
}
// Called from HookBehavior with the native result (any player, so teammates' replicas match their owner).
int OnBehavior(void* chr,int id) noexcept {
    if(!movesReady||id<=0||!chr)return id;
    const int normal=PrivateMove(id);
    const int to=normal>=0?normal:FullMove(chr,id);if(to<0)return id;
    bool on=false;
    __try{on=HasEffect(static_cast<uint8_t*>(chr),kTrigger);}__except(EXCEPTION_EXECUTE_HANDLER){on=false;}
    if(!on)return id;
    InterlockedIncrement(&movesSwapped);
    // Store the first/last resolution per switch, not one disk write per hit frame.
    InterlockedIncrement(&movesLogs);wm6::Hit(chr,id,to);
    return to;
}
// Called from multishot::HookSpawn for every bullet spawn.
void OnSpawn(const uint8_t* emitter,float* m) noexcept {
    if(!ready)return;
    const int id=Read<int>(emitter,kEmitterBullet);
    if(id==kProbe){Record(Read<uint64_t>(emitter,kEmitterOwner),m);return;}
    if(!((id>=kSlash&&id<kSlash+kElements)||id==kTrail))return;
    float d[3]{},deg=-1.f;
    const bool turned=Swing(Read<uint64_t>(emitter,kEmitterOwner),d)&&RollTo(m,d,&deg);
    InterlockedIncrement(turned?&rolled:&unrolled);
    if(InterlockedIncrement(&rollLogs)<=32){
        char line[160]{};
        sprintf_s(line,"WEAPON_MASTER_ROLL|bullet=%d|turned=%u|deg=%.1f|swing=%.2f,%.2f,%.2f",id,unsigned(turned),deg,d[0],d[1],d[2]);
        ModuleLog(line);
    }
}
}   // namespace weaponmaster
