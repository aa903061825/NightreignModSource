#include "DmGame.h"
#include "DmNative.h"
#include "DmShrinkSpeed.h"
#include "DmBounded.h"
#include "DmRosterAdapter.h"
#include "DmRuntime.h"
#include "AcquisitionContract.generated.h"
#include "BuddyContract.generated.h"
#include "DmFatalHp.h"
#include "ExpansionContract.generated.h"
#include "abyss_flag_api.h"
#include "DmNightlordEntry.h"
#include "DmBossHpTrace.h"
#include "DmBossBodyRead.h"
#include "DmNightlordRead.h"
#include "DmRestage.h"
#include "DmMarks.h"
#include "DmHitGap.h"
#include "MinHook.h"
#include <atomic>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace dm::game {
namespace {
U64 base = 0;
std::atomic_bool imageAccepted{false}, ready{false}, collectionDisabled{false};
std::atomic<U64> captured{0}, dropped{0}, invalid{0}, overlap{0}, sequence{0}, polls{0}, hookCount{0};
std::atomic<U64> recovered{0}, quiet{0}, hookTicks{0}, hookMaxTicks{0}, unusable{0}, foreign{0};
std::array<std::atomic<U64>,HookKinds> calls{}, overlapBy{}, ticksBy{};
std::atomic<U64> periodicWalks{0}, periodicSilentLoss{0};
std::atomic<U64> dotLocalTicks{0}, dotLocalAmount{0}, dotForeignTicks{0}, dotForeignAmount{0}, dotUnknownTicks{0}, dotUnknownAmount{0};
std::atomic<U64> dotMixedTicks{0}, dotMixedLocal{0}, dotMixedForeign{0}, dotMixedUnknown{0}, dotIncompleteTicks{0}, dotIncompleteAmount{0};
BoundedQueue<Event,2048> events;
U64 Ticks() noexcept { LARGE_INTEGER t{}; QueryPerformanceCounter(&t); return static_cast<U64>(t.QuadPart); }
// 钩子里本插件自己花的时间（不含游戏原函数），写进 PERF，回答“会不会拖慢游戏线程”
void AddTicks(HookKind kind,U64 ticks) noexcept {
    hookTicks.fetch_add(ticks,std::memory_order_relaxed); ticksBy[kind].fetch_add(ticks,std::memory_order_relaxed);
    auto most = hookMaxTicks.load(std::memory_order_relaxed);
    while (ticks > most && !hookMaxTicks.compare_exchange_weak(most,ticks,std::memory_order_relaxed)) {}
}
// 按受击者分槽检测跨线程交叠。不同敌人撞到同一槽会互相作废，所以给足槽位、用乘法散列
std::array<IntervalGuard,4096> intervals;
static_assert(std::tuple_size_v<decltype(intervals)> == (1U << 12));
using ApplyFn = void(__fastcall*)(U64,U64,U64);
using PeriodicFn = void(__fastcall*)(U64);
using HudFn = void(__fastcall*)(U64,float);
ApplyFn applyOriginal = nullptr, directOriginal = nullptr;
PeriodicFn periodicOriginal = nullptr;
HudFn hudOriginal = nullptr;
// 女爵重演（DmRestage.h）：挂效果 0x44A340（模块, 倍率）、每帧重放 0x449860（模块, 步长, 跳过效果重放）、
// 重放扣血 0x430F50（受击者伤害模块, 伤害, 削韧）。铁之眼破标 0x487C80（标记模块, 部位, 伤害, 攻击者句柄*）、
// 挂标请求 0x488840（标记模块, 部位, 攻击者句柄*, 秒数）：破标伤害记给挂标记的人（DmMarks.h）。
// 都没有返回值。
using RestageArmFn = void(__fastcall*)(U64,float);
using RestageReplayFn = void(__fastcall*)(U64,U64,std::uint8_t);
using RestageApplyFn = void(__fastcall*)(U64,std::int32_t,float);
using MarkBreakFn = void(__fastcall*)(U64,std::uint8_t,std::int32_t,U64);
using MarkPlaceFn = void(__fastcall*)(U64,std::uint8_t,U64,std::uint16_t);
RestageArmFn restageArmOriginal = nullptr;
RestageReplayFn restageReplayOriginal = nullptr;
RestageApplyFn restageApplyOriginal = nullptr;
MarkBreakFn markBreakOriginal = nullptr;
MarkPlaceFn markPlaceOriginal = nullptr;
constexpr U64 kRestageArmRva = 0x44A340;
constexpr unsigned char kRestageArmBytes[]{0x48,0x89,0x5C,0x24,0x10,0x57,0x48,0x83,0xEC,0x40,0x0F,0x29,0x74,0x24,0x30,0x48,0x8B,0xF9};
constexpr U64 kRestageReplayRva = 0x449860;
constexpr unsigned char kRestageReplayBytes[]{0x48,0x8B,0xC4,0x48,0x89,0x58,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57};
constexpr U64 kRestageApplyRva = 0x430F50;
constexpr unsigned char kRestageApplyBytes[]{0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x56,0x57,0x41,0x56,0x48,0x83,0xEC,0x60};
// 0x430F50 先问 0x519EF0「这个角色归不归本机管」：会话 [base+0x3C21EC8]，+8 为 0 = 没在联机，本机就是主人
constexpr U64 kSessionRva = 0x3C21EC8;
constexpr U64 kSessionUseRva = 0x519F04;
constexpr unsigned char kSessionUseBytes[]{0x48,0x8B,0x05,0xBD,0x7F,0x70,0x03};   // mov rax,[base+0x3C21EC8]
constexpr U64 kSessionTestRva = 0x519F3E;
constexpr unsigned char kSessionTestBytes[]{0x83,0x78,0x08,0x00};                  // cmp dword ptr [rax+8],0
constexpr U64 kMarkBreakRva = 0x487C80;
constexpr unsigned char kMarkBreakBytes[]{0x48,0x89,0x5C,0x24,0x18,0x55,0x56,0x57,0x48,0x8D,0xAC,0x24,0xF0,0xFA,0xFF,0xFF,0x48,0x81,0xEC,0x10,0x06,0x00,0x00};
constexpr U64 kMarkPlaceRva = 0x488840;
constexpr unsigned char kMarkPlaceBytes[]{0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x74,0x24,0x18,0x66,0x44,0x89,0x4C,0x24,0x20,0x88,0x54,0x24,0x10,0x55,0x57,0x41,0x54,0x41,0x56,0x41,0x57};
// 抗性同步包 0x42DB80：收包 0x521FF0 对包 0x85 调它，rcx = 受击者的抗性模块，rdx = 包（+8 类型 0 积累／1 触发，+9 异常下标，+0xC 积累量）。
// 打的那台在 0x42D110 里自己扣积累、积满自己触发（0x42CD70，置 +0xB8 标志位），再把积累量、触发各发一个包；
// 别的机器只走这里改抗性模块（积累最多扣到剩 1，触发只加次数、重置剩余值），不经过任何命中函数。
// 以前轮询看到这些变化，本机 350ms 内也打中过同一个敌人就算成本机的（异常流队友的积累和触发跑到自己头上）。
constexpr U64 kResistSyncRva = 0x42DB80;
constexpr unsigned char kResistSyncBytes[]{0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xEC,0x20,0x44,0x0F,0xB6,0x42,0x08,0x48,0x8B,0xF9,0x0F,0xB6,0x72,0x09};
using ResistSyncFn = void(__fastcall*)(U64,U64);
ResistSyncFn resistSyncOriginal = nullptr;
std::atomic<U64> resistSynced{0};
bool resistSyncReady = false;
bool restageReady = false, markReady = false;
std::atomic_bool markPlaceReady{false};   // 挂标请求钩子装好了：破标才按挂标人记（没装就照旧记给打破的人）
std::atomic_flag markLock;
marks::Table<64> markPlaces;
std::atomic<U64> markPlacesLocal{0}, markPlacesOther{0}, markLocal{0}, markEstimated{0}, markAmount{0};
std::atomic_flag restageLock;   // C++20 起默认就是未置位
restage::ArmTable<64> restageArms;
thread_local U64 restageOwner = 0;   // 正在 0x449860 里重放的敌人：同一次重放顺带扣的关联身体也按它的施放者算
std::atomic<U64> restageArmsLocal{0}, restageArmsForeign{0}, restageArmsUnknown{0}, restageLocal{0}, restageEstimated{0}, restageAmount{0}, markBreaks{0};
// 游戏线程上不写日志：诊断行排队，工作线程在 Poll 里写（RESTAGE_ARM、MARK_BREAK、MARK_PLACE）
struct Diag {
    U64 at = 0, target = 0;
    std::uint32_t kind = 0, a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0;
    float rate = 0;
};
BoundedQueue<Diag,256> diags;
class SpinGuard {
    std::atomic_flag& flag_;
public:
    explicit SpinGuard(std::atomic_flag& flag) noexcept : flag_(flag) { while (flag_.test_and_set(std::memory_order_acquire)) YieldProcessor(); }
    ~SpinGuard() { flag_.clear(std::memory_order_release); }
    SpinGuard(const SpinGuard&) = delete;
    SpinGuard& operator=(const SpinGuard&) = delete;
};
bool SessionOnline() noexcept {
    U64 session = 0; std::uint32_t members = 0;
    return native::Read(base + kSessionRva,session) && native::Pointer(session) && native::Read(session + 8,members) && members != 0;
}
std::atomic<U64> hudRoot{0}, hudAt{0};
bool typesReady = false, buddyReady = false, periodicProofReady = false;

struct Binding {
    U64 actor = 0, handle = 0, owner = 0, ownerHandle = 0, reference = 0, at = 0;
    Owner kind = Owner::Unknown;
    bool summon = false, historical = false;
};
struct Ownership {
    U64 world = 0, player = 0, playerHandle = 0, body = 0, bodyHandle = 0, at = 0;
    bool valid = false;
    std::array<Binding,96> bindings{};
    std::size_t count = 0;
};
// 归属表发布成几份只读快照，钩子按引用“钉住”当前那份用到结算完，不再每次命中整份复制（96 条约 5.4 KB；
// 周期结算每个角色每帧都进，2.6.8 实机 10 秒 3–4 万次）。工作线程只改没人钉着、也不是当前的那份。
struct OwnershipSlot { Ownership data; std::atomic<std::uint32_t> readers{0}; };
std::array<OwnershipSlot,4> ownershipSlots;
std::atomic<int> ownershipCurrent{-1};
Ownership workerOwnership;
class OwnershipPin {
    OwnershipSlot* slot_ = nullptr;
public:
    OwnershipPin() = default;
    OwnershipPin(const OwnershipPin&) = delete;
    OwnershipPin& operator=(const OwnershipPin&) = delete;
    // 没有析构函数：钩子函数里有 __try，不能放要展开的对象。用完由 __finally 或调用方 Release
    bool Acquire() noexcept {
        if (slot_) return true;
        for (unsigned attempt = 0; attempt < 4; ++attempt) {
            const int index = ownershipCurrent.load(std::memory_order_acquire);
            if (index < 0) return false;
            auto& slot = ownershipSlots[static_cast<std::size_t>(index)];
            slot.readers.fetch_add(1,std::memory_order_acq_rel);
            if (ownershipCurrent.load(std::memory_order_acquire) == index) { slot_ = &slot; return true; }
            slot.readers.fetch_sub(1,std::memory_order_acq_rel);
        }
        return false;
    }
    void Release() noexcept { if (slot_) { slot_->readers.fetch_sub(1,std::memory_order_acq_rel); slot_ = nullptr; } }
    bool Held() const noexcept { return slot_ != nullptr; }
    const Ownership& operator*() const noexcept { return slot_->data; }
    const Ownership* operator->() const noexcept { return &slot_->data; }
};
void PublishOwnership(const Ownership& next) noexcept {
    const int current = ownershipCurrent.load(std::memory_order_acquire);
    for (int i = 0; i < static_cast<int>(ownershipSlots.size()); ++i) {
        auto& slot = ownershipSlots[static_cast<std::size_t>(i)];
        if (i == current || slot.readers.load(std::memory_order_acquire) != 0) continue;
        slot.data = next;
        ownershipCurrent.store(i,std::memory_order_release);
        return;
    }
    // 四份都被钉着（钩子嵌套极深时）：这一拍不换，200 毫秒后再来
}
U64 nextRoster = 0, rosterSequence = 0;
struct Reader { template<class T> bool operator()(U64 address,T& out) const noexcept { return native::Read(address,out); } };

bool AddBinding(Ownership& out,const Binding& binding) noexcept {
    if (!native::ValidHandle(binding.handle) || out.count >= out.bindings.size()) return false;
    for (std::size_t i = 0; i < out.count; ++i) {
        const auto& old = out.bindings[i];
        if (old.actor == binding.actor && native::SameHandle(old.handle,binding.handle) && old.historical == binding.historical) return true;
    }
    out.bindings[out.count++] = binding;
    return true;
}
U64 GetBuddy(U64 module,unsigned index) noexcept {
    if (!buddyReady || index >= 3) return 0;
    using Function = U64(__fastcall*)(U64,unsigned);
    __try { return reinterpret_cast<Function>(base + buddy_contract::GetBuddyRva)(module,index); }
    __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void CollectBuddies(Ownership& out,U64 owner,U64 ownerHandle,Owner kind,U64 now) noexcept {
    U64 registry = 0, module = 0, vt = 0, actualOwner = 0, manager = 0;
    if (!buddyReady || !native::Read(owner + 0x1B8,registry) || !native::Pointer(registry)) return;
    // Read through registry+0x160. The slot-0x20 route is
    // accepted only when the same exact module vtable AND owner validate.
    for (const U64 offset : {0x160ULL,0x100ULL}) {
        if (!native::Read(registry + offset,module) || !native::Pointer(module) || !native::Read(module,vt) || vt != base + 0x02C13618 ||
            !native::Read(module + 8,actualOwner) || actualOwner != owner || !native::Read(module + 0x10,manager) || !native::Pointer(manager)) continue;
        for (unsigned slot = 0; slot < 3; ++slot) {
            U64 reference = 0, again = 0, handle = 0, ownerAgain = 0, managerAgain = 0;
            if (!native::Read(manager + 0x10 + slot*0x60,reference) || !reference || reference == UINT64_MAX) continue;
            const U64 actor = GetBuddy(module,slot);
            if (!native::Actor(base,actor,handle) || !native::Read(actor,vt) || vt != base + 0x02C18120 ||
                !native::Read(owner + 8,ownerAgain) || !native::SameHandle(ownerAgain,ownerHandle) ||
                !native::Read(manager + 0x10 + slot*0x60,again) || again != reference ||
                !native::Read(module + 0x10,managerAgain) || managerAgain != manager) continue;
            (void)AddBinding(out,{actor,handle,owner,ownerHandle,reference,now,kind,true,false});
        }
        break;
    }
}
void RefreshOwnership(U64 now) noexcept {
    Ownership next;
    U64 primary = 0, controlled = 0, primaryHandle = 0;
    if (native::Read(base + 0x3C0F0A8,next.world) && native::Pointer(next.world) &&
        native::Read(next.world + 0x174E8,primary) && native::Read(next.world + 0x174F0,controlled)) {
        if (native::Actor(base,primary,primaryHandle,true)) { next.player = primary; next.playerHandle = primaryHandle; }
        else if (workerOwnership.world == next.world && native::Actor(base,workerOwnership.player,primaryHandle,true) && native::SameHandle(primaryHandle,workerOwnership.playerHandle)) {
            next.player = workerOwnership.player; next.playerHandle = primaryHandle;
        }
        next.body = native::Pointer(controlled) ? controlled : primary;
        next.valid = next.player && native::Actor(base,next.body,next.bodyHandle);
        next.at = now;
        if (next.valid) {
            (void)AddBinding(next,{next.player,next.playerHandle,next.player,next.playerHandle,0,now,Owner::Local,false,false});
            (void)AddBinding(next,{next.body,next.bodyHandle,next.player,next.playerHandle,0,now,Owner::Local,false,false});
            // Historical local caster handles remain attributable during body changes.
            if (workerOwnership.world == next.world && native::SameHandle(workerOwnership.playerHandle,next.playerHandle)) {
                for (std::size_t i = 0; i < workerOwnership.count; ++i) {
                    auto binding = workerOwnership.bindings[i];
                    if (binding.kind != Owner::Local || now < binding.at || now - binding.at > 120000) continue;
                    binding.actor = 0; binding.historical = true;
                    (void)AddBinding(next,binding);
                }
            }
            CollectBuddies(next,next.player,next.playerHandle,Owner::Local,now);
            Reader reader;
            NrarRosterSnapshotV1 roster{};
            if (roster::Build(roster,base,now,++rosterSequence,reader)) {
                const auto assessment = roster::Assess(roster,base,now,reader);
                if (assessment.Ready()) for (std::size_t i = 0; i < roster.memberCount; ++i) {
                    const auto& member = roster.members[i];
                    if (!assessment.memberLive[i] || member.local || member.actor == next.player || member.actor == next.body) continue;
                    (void)AddBinding(next,{member.actor,member.handle,member.actor,member.handle,0,now,Owner::Foreign,false,false});
                    CollectBuddies(next,member.actor,member.handle,Owner::Foreign,now);
                }
            }
        }
    }
    workerOwnership = next;
    PublishOwnership(next);
}
// 成功时 pin 钉着当前归属表（调用方用完 Release）；失败时不钉
bool ReadOwnership(OwnershipPin& pin) noexcept {
    if (!pin.Acquire()) return false;
    const Ownership& out = *pin;
    U64 world = 0, playerHandle = 0;
    const U64 now = GetTickCount64();
    const bool fresh = out.valid && now >= out.at && now - out.at <= 1000 &&
        native::Read(base + 0x3C0F0A8,world) && world == out.world &&
        native::Read(out.player + 8,playerHandle) && native::SameHandle(playerHandle,out.playerHandle);
    if (!fresh) pin.Release();
    return fresh;
}
Binding ActorOwner(const Ownership& owners,U64 actor) noexcept {
    U64 handle = 0;
    if (!native::Actor(base,actor,handle)) return {};
    for (std::size_t i = 0; i < owners.count; ++i) {
        const auto& binding = owners.bindings[i];
        if (!binding.historical && binding.actor == actor && native::SameHandle(binding.handle,handle)) return binding;
    }
    // An authenticated PlayerIns that is not the local primary/body is foreign,
    // even before its Steam display name has resolved. Do not mirror its damage.
    U64 vt = 0;
    if (native::Read(actor,vt) && vt == base + 0x02C307F8 && actor != owners.player && actor != owners.body)
        return {actor,handle,actor,handle,0,owners.at,Owner::Foreign,false,false};
    return {};
}
Binding HandleOwner(const Ownership& owners,U64 handle) noexcept {
    if (!native::ValidHandle(handle)) return {};
    for (std::size_t i = 0; i < owners.count; ++i) {
        const auto& binding = owners.bindings[i];
        if (native::SameHandle(handle,binding.handle) || (binding.reference && binding.reference == handle)) return binding;
    }
    return {};
}

// 韧性：registry 槽 8 的 SuperArmor，+0x10 剩余（可为负，最低 -50）、+0x20 破韧状态。
// 认过 RTTI 的虚表记下（敌人就一两种），命中里只比虚表，不再每次拷类型名比较
std::array<std::atomic<U64>,4> armorVtables{};
bool ReadArmor(U64 actor,U64& module,float& remaining,std::uint8_t& broken) noexcept {
    U64 registry = 0, vt = 0, owner = 0;
    if (!native::Read(actor + 0x1B8,registry) || !native::Pointer(registry) || !native::Read(registry + 8*8,module) || !native::Pointer(module) || !native::Read(module,vt)) return false;
    bool known = false;
    for (const auto& v : armorVtables) if (v.load(std::memory_order_relaxed) == vt) { known = true; break; }
    if (!known) {
        if (!native::ArmorType(base,module)) return false;
        for (auto& v : armorVtables) { U64 empty = 0; if (v.compare_exchange_strong(empty,vt,std::memory_order_relaxed) || empty == vt) break; }
    }
    return native::Read(module + 8,owner) && owner == actor && native::Read(module + 0x10,remaining) && std::isfinite(remaining) && native::Read(module + 0x20,broken);
}
struct Resistance {
    U64 module = 0;
    std::array<std::int32_t,7> remaining{}, maximum{};
    std::array<std::uint32_t,7> procs{};
    std::uint32_t flags = 0;   // +0xB8：本帧已触发的异常位（游戏每帧清）
    std::array<bool,7> valid{};
    ResistSide Side(std::size_t i) const noexcept { return {remaining[i],maximum[i],procs[i],((flags >> i) & 1U) != 0}; }
};
Resistance ReadResistance(const native::Victim& victim) noexcept {
    Resistance out;
    U64 registry = 0, vt = 0, owner = 0;
    if (!victim.valid || !native::Read(victim.actor + 0x1B8,registry) || !native::Pointer(registry) ||
        !native::Read(registry + 4*8,out.module) || !native::Pointer(out.module) || !native::Read(out.module,vt) || vt != base + 0x02C113C8 ||
        !native::Read(out.module + 8,owner) || owner != victim.actor ||
        !native::Read(out.module + 0x10,out.remaining) || !native::Read(out.module + 0x2C,out.maximum) || !native::Read(out.module + 0x64,out.procs) ||
        !native::Read(out.module + 0xB8,out.flags)) return {};
    for (std::size_t i = 0; i < 7; ++i) out.valid[i] = out.maximum[i] > 0 && out.maximum[i] < 1000000 && out.remaining[i] >= 0 && out.remaining[i] <= out.maximum[i];
    return out;
}
// 这一下是什么招：命中数据 +0x40 AtkParam 编号、+0x122 种类、+0x124..0x143 标签位、+0x190 武器。
// 0xE70350 造命中数据时写好，0x50F230 拿同一份去比词条的「战技」「技艺」等条件。只读四小段，不调游戏函数
void ReadSource(U64 hit,Event& event) noexcept {
    if (!native::Pointer(hit)) return;
    detail::Tags tags; std::uint32_t attack = 0, weapon = 0;
    if (!native::Read(hit + 0x40,attack) || !native::Read(hit + 0x122,tags.kind) || !native::Read(hit + 0x124,tags.bits)) return;
    event.source = detail::Classify(tags); event.attack = attack;
    if (native::Read(hit + 0x190,weapon) && weapon != UINT32_MAX) event.weapon = weapon;
}
struct Split {
    std::uint32_t total = 0;
    std::array<std::uint32_t,5> parts{};
    bool valid = false;
};
Split ReadSplit(U64 hit) noexcept {
    Split out; std::array<std::int32_t,7> values{};
    if (!typesReady || !native::Pointer(hit) || !native::Copy(hit + 0x280,values.data(),sizeof(values)) || values[0] <= 0 || values[0] > 100000000) return out;
    constexpr unsigned fields[]{4,3,5,6}; // magic, fire, lightning, holy (native writer order differs)
    U64 sum = 0;
    for (unsigned i = 0; i < 4; ++i) {
        if (values[fields[i]] < 0 || values[fields[i]] > values[0]) return out;
        out.parts[i+1] = static_cast<std::uint32_t>(values[fields[i]]); sum += out.parts[i+1];
    }
    out.total = static_cast<std::uint32_t>(values[0]);
    if (sum > out.total) return out;
    out.parts[0] = out.total - static_cast<std::uint32_t>(sum); out.valid = true; return out;
}
void Classify(const Split& split,std::uint32_t amount,U64 nested,std::array<std::uint32_t,5>& out) noexcept {
    if (!split.valid || !amount || nested || amount > split.total) return;
    if (amount == split.total) { out = split.parts; return; }
    unsigned nonzero = 0, last = 0;
    for (unsigned i = 0; i < 5; ++i) if (split.parts[i]) { ++nonzero; last = i; }
    if (nonzero == 1) out[last] = amount; // a mixed overkill has no uniquely observed split
}
// 致命一击附带的最大生命值伤害（Core 的 CritVital.inc）加在同一下命中里：问 Core 这一下原来多少、多加了多少。问过就清掉；旧 Core 没有这个导出就不拆
struct CritShare { std::uint32_t raw = 0, extra = 0; };
CritShare TakeCritShare(U64 hit) noexcept {
    using Query = std::uint32_t(__cdecl*)(U64,std::uint32_t*) noexcept;
    std::uint8_t thrown = 0; CritShare share;
    if (!hit || !native::Read(hit + 0x121,thrown) || thrown != 2) return share;
    const HMODULE core = GetModuleHandleW(L"NightreignRoguelikeCore.dll");
    const auto query = core ? reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(core,"EldenNR_CritShareV1"))) : nullptr;
    if (!query) return share;
    __try { share.extra = query(hit,&share.raw); } __except(EXCEPTION_EXECUTE_HANDLER) { return {}; }
    return share.raw && share.extra ? share : CritShare{};
}
struct Capture {
    const void* stackBase = reinterpret_cast<const NT_TIB*>(NtCurrentTeb())->StackBase;
    Capture* parent = nullptr;
    native::Victim before;
    Resistance resistance;
    OwnershipPin owners;
    Binding source;
    U64 at = 0, attacker = 0, hit = 0, nested = 0;
    std::array<U64,kAilments> nestedBuild{}, nestedProc{};
    DotShares dotShares;   // 持续伤害：各家的预计扣血（PeriodicOwner 填）
    int interval = -1;
    U64 armor = 0; float armorBefore = 0, nestedPoise = 0; std::uint8_t brokenBefore = 0;   // 本机命中前的韧性（只读 OwnedApply）
    bool armorValid = false, nestedBreak = false;
    std::uint32_t entries = 0, childEntries = 0;   // 周期结算（deferred）：开始时这一格的进入次数、其间本线程嵌套命中进入的次数
    HookKind kind = HookApply;
    std::int32_t replayed = 0;   // 重演：这一段的重放量（0x430F50 的第二个参数）
    bool mark = false;           // 0x487C80 破标直接调的扣血（本体、关联身体各一次）
    bool usable = false, dot = false, nestedKill = false, opaque = false, secondary = false, deferred = false;
};
thread_local Capture* current = nullptr;
// 铁之眼破标：0x487C80 里标记血量会归零时挂上，它直接调的 0x4314D0（破标那一下）按挂标人记、并记诊断
struct MarkTrace {
    U64 actor = 0, target = 0;
    std::int32_t markHp = 0, hit = 0;
    std::uint32_t directs = 0, unusable = 0, local = 0, foreign = 0, unknown = 0;
    U64 loss = 0, credited = 0;
    Capture* outer = nullptr;            // 进 0x487C80 时外层的统计（打破标记的那一下命中；网络来的为空）：只认它直接套着的扣血
    marks::Placer placer = marks::Placer::None;
    std::uint8_t part = 0;
    bool attribute = false, summon = false;   // attribute：挂标请求钩子在，按挂标人记
};
thread_local MarkTrace* markTrace = nullptr;
Capture* ValidFrame(Capture* frame) noexcept {
    if (!frame) return nullptr;
    const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
    const auto address = reinterpret_cast<U64>(frame), low = reinterpret_cast<U64>(tib->StackLimit), high = reinterpret_cast<U64>(tib->StackBase);
    if (high < sizeof(Capture) || address < low || address > high - sizeof(Capture) || address % alignof(Capture)) return nullptr;
    return frame->stackBase == tib->StackBase ? frame : nullptr;
}
// 认不出施放者的扣血效果（诊断）：固定 16 格，满了就丢；只在掉了血、链表里有认不出的施放者时才进
std::atomic_flag dotUnownedLock;
std::array<DotUnowned,16> dotUnowned{};
void NoteDotUnowned(std::int32_t effect,U64 caster,double expected) noexcept {
    SpinGuard guard(dotUnownedLock);
    for (auto& e : dotUnowned) {
        if (e.ticks && e.effect != effect) continue;
        e.effect = effect; e.caster = caster; ++e.ticks; e.expected += expected; return;
    }
}
// shares：这一跳每种异常（最后一格 = 不是异常）、每家（本机／队友／认不出）预计扣多少血，用来把实测扣血按比例分开
// silent：效果链表完整走完、没有任何扣血效果——这一次结算不会扣血
// 返回：有本机的效果 → 本机（只记本机那份）；全是队友的 → 队友；其余（含链表没走完）→ 说不清
Binding PeriodicOwner(const native::Victim& victim,const Ownership& owners,DotShares& shares,bool& silent) noexcept {
    Binding local; bool haveLocal = false; shares = {}; silent = false;
    if (!periodicProofReady || !victim.valid || !victim.enemy) return {};
    U64 effects = 0, owner = 0, node = 0;
    if (!native::Read(victim.actor + 0x190,effects) || !native::Pointer(effects) || !native::Read(effects + 0x10,owner) || owner != victim.actor || !native::Read(effects + 8,node)) return {};
    unsigned contributors = 0;
    for (unsigned visited = 0; node && visited < 512; ++visited) {
        U64 next = 0, row = 0, caster = 0; std::uint32_t flags = 0;
        if (!native::Pointer(node) || !native::Read(node + 0x38,next) || !native::Read(node + 0x68,flags) || next == node) return {};
        if ((flags & 0x800C0003U) == 0 && (flags & 4U) != 0) {
            float rate = 0, a = 0, b = 0, c = 0, d = 0; std::int32_t fixed = 0;
            if (!native::Read(node,row) || !native::Pointer(row) || !native::Read(row + 0x9C,rate) || !native::Read(row + 0xA0,fixed) ||
                !native::Read(node + 0x64,a) || !native::Read(node + 0x60,b) || !native::Read(node + 0x58,c) || !native::Read(node + 0x5C,d)) return {};
            const float scale = ((a*b)*c)*d, actualRate = scale*rate, actualFixed = scale*static_cast<float>(fixed);
            if (!std::isfinite(scale) || scale < 0 || !std::isfinite(actualRate) || !std::isfinite(actualFixed)) return {};
            if (actualRate > 0 || actualFixed >= 1.0f) {
                ++contributors;
                std::uint16_t state = 0; std::int32_t effect = 0;
                const bool named = native::Read(row + 0x156,state) && native::Read(node + 8,effect);
                const int ailment = named ? AilmentOfEffect(effect,state) : kAilments;
                const float expected = std::max(0.0f,actualRate) * static_cast<float>(victim.maximum) / 100.0f + std::max(0.0f,actualFixed);
                const float weight = std::isfinite(expected) ? expected : 0.0f;
                const auto slot = static_cast<std::size_t>(ailment);
                shares.all[slot] += weight;
                if (!native::Read(node + 0x70,caster)) return {};
                const auto binding = HandleOwner(owners,caster);
                if (binding.kind == Owner::Local) {
                    shares.local[slot] += weight; ++shares.localN;
                    if (!haveLocal) { local = binding; haveLocal = true; } else local.summon = local.summon && binding.summon;
                } else if (binding.kind == Owner::Foreign) { shares.foreign += weight; ++shares.foreignN; }
                else { shares.unknown[slot] += weight; ++shares.unknownN; NoteDotUnowned(named ? effect : -1,caster,weight); }
            }
        }
        node = next;
    }
    silent = !node && !contributors;
    shares.complete = !node && contributors;
    if (!shares.complete) return {};
    if (haveLocal) return local;
    if (!shares.unknownN) return {0,0,0,0,0,owners.at,Owner::Foreign,false,false};
    return {};
}
// 持续伤害按施放者的诊断计数（只算敌人）
void NoteDotStats(const DotShares& s,std::uint32_t amount,const DotSplit& split) noexcept {
    if (!amount) return;
    const auto add = [](std::atomic<U64>& a,U64 v) { a.fetch_add(v,std::memory_order_relaxed); };
    if (!s.complete) { add(dotIncompleteTicks,1); add(dotIncompleteAmount,amount); return; }
    const unsigned kinds = (s.localN ? 1U : 0U) + (s.foreignN ? 1U : 0U) + (s.unknownN ? 1U : 0U);
    if (kinds > 1) {
        add(dotMixedTicks,1); add(dotMixedLocal,split.local); add(dotMixedUnknown,split.unknown);
        add(dotMixedForeign,amount - std::min<U64>(amount,U64(split.local) + split.unknown));
    } else if (s.localN) { add(dotLocalTicks,1); add(dotLocalAmount,amount); }
    else if (s.foreignN) { add(dotForeignTicks,1); add(dotForeignAmount,amount); }
    else { add(dotUnknownTicks,1); add(dotUnknownAmount,amount); }
}
// 重演那一段算谁的：按重放的那个敌人查挂效果时记下的施放者（DmRestage.h）
Binding RestageSource(const Ownership& owners,const native::Victim& victim) noexcept {
    U64 actor = restageOwner ? restageOwner : victim.actor, handle = 0;
    if (!native::Actor(base,actor,handle)) return {};
    restage::Arm arm;
    { SpinGuard guard(restageLock); arm = restageArms.Find(actor,handle,GetTickCount64()); }
    if (arm.caster == restage::Caster::Local) return {owners.player,owners.playerHandle,owners.player,owners.playerHandle,0,owners.at,Owner::Local,arm.summon,false};
    if (arm.caster == restage::Caster::Foreign) return {0,0,0,0,0,owners.at,Owner::Foreign,false,false};
    return {};
}
// 0x44A340 跑完时：这一次挂上的 stateInfo 601 效果还在敌人效果链表里（就是刚加进去的那个节点触发的），节点 +0x70 是施放者句柄
void NoteRestageArm(U64 module,float rate) noexcept {
    U64 actor = 0, handle = 0;
    if (!native::Pointer(module) || !native::Read(module + 8,actor) || !native::Actor(base,actor,handle)) return;
    OwnershipPin owners;
    const bool owned = ReadOwnership(owners);
    restage::CasterTally tally;
    U64 effects = 0, owner = 0, node = 0;
    if (native::Read(actor + 0x190,effects) && native::Pointer(effects) && native::Read(effects + 0x10,owner) && owner == actor && native::Read(effects + 8,node)) {
        for (unsigned visited = 0; node && visited < 512; ++visited) {
            U64 row = 0, next = 0, caster = 0; std::uint16_t state = 0;
            if (!native::Pointer(node) || !native::Read(node,row) || !native::Read(node + 0x38,next) || next == node) break;
            if (native::Pointer(row) && native::Read(row + 0x156,state) && state == 601 && native::Read(node + 0x70,caster)) {
                const Binding binding = owned ? HandleOwner(*owners,caster) : Binding{};
                tally.Add(binding.kind == Owner::Local ? restage::Caster::Local : binding.kind == Owner::Foreign ? restage::Caster::Foreign : restage::Caster::Unknown,binding.summon);
            }
            node = next;
        }
    }
    owners.Release();
    const auto caster = tally.Result();
    const U64 now = GetTickCount64();
    { SpinGuard guard(restageLock); restageArms.Note({actor,handle,now,caster,tally.Summon()}); }
    (caster == restage::Caster::Local ? restageArmsLocal : caster == restage::Caster::Foreign ? restageArmsForeign : restageArmsUnknown).fetch_add(1,std::memory_order_relaxed);
    Diag diag; diag.kind = 1; diag.at = now; diag.target = handle; diag.a = static_cast<std::uint32_t>(caster); diag.b = tally.Nodes(); diag.c = tally.local; diag.d = tally.foreign;
    diag.e = owned ? 1U : 0U; diag.rate = rate;
    (void)diags.Push(diag);
}
// 一跳持续伤害里认不出施放者的那份：另发一条「没分到人」（异常的部分交给工作线程按谁触发的认领）
void PushDotRest(const Event& from,const DotShares& shares,std::uint32_t amount) noexcept {
    if (!amount) return;
    Event rest = from;
    rest.kind = EventKind::Unattributed; rest.amount = amount;
    rest.kill = false; rest.poise = 0; rest.broke = false; rest.summon = false; rest.direct = false; rest.secondary = false; rest.skill = SkillNone;
    rest.types = {}; rest.status = {};
    SplitAilments(shares.unknown,amount,rest.ailmentDamage);
    rest.sequence = sequence.fetch_add(1,std::memory_order_relaxed) + 1;
    if (events.Push(rest)) ++captured; else ++dropped;
}
void BeginCapture(Capture& frame,U64 module,U64 attacker,U64 hit,HookKind kind) noexcept {
    const bool dot = kind == HookPeriodic;
    calls[kind].fetch_add(1,std::memory_order_relaxed);
    frame.parent = ValidFrame(current); frame.before = native::ModuleHp(base,module);
    frame.at = GetTickCount64(); frame.attacker = attacker; frame.hit = hit; frame.dot = dot; frame.kind = kind; frame.secondary = kind == HookDirect;
    const auto index = static_cast<std::size_t>(((frame.before.actor >> 4) * 0x9E3779B97F4A7C15ULL) >> 52);   // 高 12 位 = 4096 槽
    if (dot) {
        // 周期结算每个角色每帧都进（2.6.8 实机 10 秒 3–4 万次，约 98% 不扣血）。以前每次都先复制归属表、走完敌人整条效果链表，
        // 重的时候 10 秒在游戏线程上花近 0.5 秒。现在只记下扣血前的读数，原函数跑完真的掉了血才读归属、走链表（Complete）。
        if (collectionDisabled.load(std::memory_order_relaxed) || !frame.before.valid) {
            unusable.fetch_add(1,std::memory_order_relaxed);
            for (auto* p = ValidFrame(frame.parent); p; p = ValidFrame(p->parent)) p->opaque = true;
            return;
        }
        if (!frame.before.enemy || !frame.before.hp) return;
        frame.usable = frame.deferred = true;
        frame.interval = static_cast<int>(index); frame.entries = intervals[index].Entries();
        current = &frame;
        return;
    }
    frame.usable = !collectionDisabled.load(std::memory_order_relaxed) && frame.before.valid && ReadOwnership(frame.owners);
    if (!frame.usable) {
        unusable.fetch_add(1,std::memory_order_relaxed);
        for (auto* p = ValidFrame(frame.parent); p; p = ValidFrame(p->parent)) p->opaque = true;
        return;
    }
    frame.mark = kind == HookDirect && markTrace && frame.parent == markTrace->outer;
    if (frame.mark && markTrace->attribute) {
        // 谁挂上算谁的：本机挂的就是本机的（不管谁打破、网络来的攻击者为空也算）；别人挂的不记给本机（挂标的人自己上报）
        const Ownership& o = *frame.owners;
        frame.source = markTrace->placer == marks::Placer::Local ? Binding{o.player,o.playerHandle,o.player,o.playerHandle,0,o.at,Owner::Local,markTrace->summon,false}
                                                                 : Binding{0,0,0,0,0,o.at,Owner::Foreign,false,false};
    } else frame.source = kind == HookRestage ? RestageSource(*frame.owners,frame.before) : ActorOwner(*frame.owners,attacker);
    if (frame.before.enemy && frame.before.actor != frame.owners->body) frame.resistance = ReadResistance(frame.before);
    // 削韧只在 OwnedApply 里同步结算（Direct 不走削韧；重演的重放段也削韧）；只看本机（含召唤物）的命中
    if ((kind == HookApply || kind == HookRestage) && frame.source.kind == Owner::Local && frame.before.enemy && frame.before.actor != frame.owners->body)
        frame.armorValid = ReadArmor(frame.before.actor,frame.armor,frame.armorBefore,frame.brokenBefore);
    if (!intervals[index].Enter(reinterpret_cast<std::uintptr_t>(frame.stackBase))) {
        collectionDisabled.store(true,std::memory_order_release); frame.usable = false;
        for (auto* p = ValidFrame(frame.parent); p; p = ValidFrame(p->parent)) p->opaque = true;
        ++dropped; return;
    }
    frame.interval = static_cast<int>(index);
    // 嵌在周期结算里的命中（同一线程）也会进这一格：记到那层周期结算上，它结束时不把这当成别的线程插进来
    for (auto* p = ValidFrame(frame.parent); p; p = ValidFrame(p->parent)) if (p->deferred && p->interval == frame.interval) ++p->childEntries;
    current = &frame;
}
void Complete(Capture& frame,U64 module,bool abnormal) noexcept {
    if (frame.kind == HookDirect && markTrace) { ++markTrace->directs; if (!frame.usable) ++markTrace->unusable; }
    if (!frame.usable) return;
    const auto after = abnormal ? native::Victim{} : native::ModuleHp(base,module);
    const bool intervalOkay = frame.before.valid && after.valid && after.actor == frame.before.actor && after.handle == frame.before.handle &&
        after.data == frame.before.data && after.maximum == frame.before.maximum && after.hp <= frame.before.hp;
    const U64 rawLoss = intervalOkay ? frame.before.hp - after.hp : 0;
    if (frame.kind == HookDirect && markTrace) {
        markTrace->loss += rawLoss;
        if (frame.source.kind == Owner::Local) ++markTrace->local; else if (frame.source.kind == Owner::Foreign) ++markTrace->foreign; else ++markTrace->unknown;
    }
    bool uncontended = false;
    if (frame.deferred) {
        // 周期结算没登记这一格：其间别的线程进出过（本线程嵌套的命中不算），或者此刻还占着，就算交叠。
        // 真扣了血才给占着的命中记交叠；不扣血的一跳不影响别人（同以前“没有扣血效果的结算不进交叠检测”）
        auto& guard = intervals[static_cast<std::size_t>(frame.interval)];
        const bool busy = rawLoss && guard.MarkIfBusy(reinterpret_cast<std::uintptr_t>(frame.stackBase));
        uncontended = !busy && guard.Entries() - frame.entries == frame.childEntries;
    } else uncontended = frame.interval >= 0 && intervals[static_cast<std::size_t>(frame.interval)].Leave();
    std::array<U64,7> rawBuild{}, rawProc{};
    Resistance resistance;
    if (!abnormal && intervalOkay && !frame.dot && after.enemy && after.actor != frame.owners->body) {
        resistance = ReadResistance(after);
        // 触发那一下阈值会变（旧做法要求阈值不变，触发全被跳过，结算里出血等只有积累、次数一直是 0），判断见 ResistChange
        if (resistance.module && resistance.module == frame.resistance.module) for (std::size_t i = 0; i < 7; ++i) {
            if (!frame.resistance.valid[i] || !resistance.valid[i]) continue;
            const auto change = ResistChange(frame.resistance.Side(i),resistance.Side(i));
            rawProc[i] = change.procs; rawBuild[i] = change.buildup;
        }
    }
    float poise = 0; bool broke = false;
    if (frame.armorValid && !abnormal && intervalOkay) {
        U64 armorNow = 0; float remaining = 0; std::uint8_t broken = 0;
        if (ReadArmor(after.actor,armorNow,remaining,broken) && armorNow == frame.armor) {
            poise = std::max(0.0f,std::max(0.0f,frame.armorBefore) - std::max(0.0f,remaining));   // 越零那下只算到 0（内部最低 -50）
            broke = !frame.brokenBefore && broken;
        }
    }
    for (auto* parent = ValidFrame(frame.parent); parent; parent = ValidFrame(parent->parent)) {
        if (parent->before.actor != frame.before.actor || parent->before.data != frame.before.data) continue;
        parent->nestedPoise += poise; parent->nestedBreak = parent->nestedBreak || broke;
        parent->opaque = parent->opaque || frame.opaque || !intervalOkay;
        parent->nested = SaturatingAdd(parent->nested,rawLoss);
        parent->nestedKill = parent->nestedKill || (rawLoss && after.hp == 0);
        for (std::size_t i = 0; i < 7; ++i) { parent->nestedBuild[i] = SaturatingAdd(parent->nestedBuild[i],rawBuild[i]); parent->nestedProc[i] = SaturatingAdd(parent->nestedProc[i],rawProc[i]); }
        break;
    }
    current = frame.parent;
    const bool clean = !abnormal && !frame.opaque && intervalOkay && !collectionDisabled.load(std::memory_order_acquire);
    if (frame.deferred) {
        if (!rawLoss) { quiet.fetch_add(1,std::memory_order_relaxed); return; }
        if (!uncontended) { ++overlap; overlapBy[frame.kind].fetch_add(1,std::memory_order_relaxed); return; }   // 持续伤害没有单独数值可救，照旧作废
        if (!clean) { ++invalid; return; }
        if (!ReadOwnership(frame.owners)) { unusable.fetch_add(1,std::memory_order_relaxed); return; }
        if (after.actor == frame.owners->body) return;
        // 效果链表在原函数之后走：这一跳的效果还挂着（出血爆发 1 秒、中毒腐败持续）；链表里一个扣血效果都没有就不记（同以前的 silent）
        bool silent = false;
        periodicWalks.fetch_add(1,std::memory_order_relaxed);
        frame.source = PeriodicOwner(after,*frame.owners,frame.dotShares,silent);
        if (silent) { periodicSilentLoss.fetch_add(1,std::memory_order_relaxed); return; }
    }
    const CritShare crit = frame.kind == HookApply ? TakeCritShare(frame.hit) : CritShare{};
    U64 loss = rawLoss; bool rescued = false;
    if (!uncontended) {
        ++overlap; overlapBy[frame.kind].fetch_add(1,std::memory_order_relaxed);
        // 别的线程同时改了这个敌人的血，实测掉血里混着别人的。单独一层的直接命中改用游戏自己算好的这一下伤害（HitData+0x280），
        // 只在它不超过实测掉血时采用；持续伤害和嵌套命中没有可靠的单独数值，照旧作废。
        const auto split = !clean || frame.dot || frame.nested || ValidFrame(frame.parent) ? Split{} : ReadSplit(frame.hit);
        const U64 whole = split.total + (split.total == crit.raw ? crit.extra : 0);   // Core 已把命中数据还原成没加之前的
        if (split.valid && whole <= rawLoss) { loss = whole; rescued = true; ++recovered; }
        if (!rescued) return;
    } else if (!clean) { ++invalid; return; }
    if (rescued) { rawBuild = {}; rawProc = {}; poise = 0; broke = false; }   // 异常积累、削韧同样分不清是谁的，不记
    // 重演、破标：联机时本机不是这个敌人的主人可能不扣血（主人那台扣），本机放的／本机挂的就按这一段的伤害记
    // （重演 = 0x430F50 的重放量，破标 = 0x487C80 造的命中数据 +0x280）
    const std::uint8_t skill = frame.kind == HookRestage ? SkillRestage : frame.mark ? SkillMark : SkillNone;
    bool estimated = false;
    if (skill && !rawLoss) {
        std::int32_t expected = frame.replayed;
        if (frame.mark && (!native::Read(frame.hit + 0x280,expected) || expected > 100000000)) expected = 0;
        const auto credit = restage::CreditOf(0,expected,frame.before.hp,SessionOnline(),frame.source.kind == Owner::Local);
        if (credit.estimated) { loss = credit.amount; estimated = true; }
    }
    U64 worldAgain = 0;
    if (!native::Read(base + 0x3C0F0A8,worldAgain) || worldAgain != frame.owners->world) { ++invalid; return; }
    Event event; event.at = frame.at; event.world = frame.owners->world; event.target = after.handle; event.targetActor = after.actor;
    event.local = frame.owners->player; event.localHandle = frame.owners->playerHandle;
    event.beforeHp = frame.before.hp; event.afterHp = after.hp;
    event.amount = static_cast<std::uint32_t>(loss > frame.nested ? loss - frame.nested : 0);
    event.direct = !frame.dot && !skill; event.secondary = frame.secondary && !skill; event.dot = frame.dot; event.summon = frame.source.summon;
    event.skill = skill;
    event.kill = !rescued && event.amount && after.hp == 0 && !frame.nestedKill;
    // 持续伤害：本机那份给本机这条，认不出的那份另发一条「没分到人」，队友那份不记
    DotSplit dotSplit;
    if (frame.dot && after.enemy && event.amount) { dotSplit = SplitDot(frame.dotShares,event.amount); NoteDotStats(frame.dotShares,event.amount,dotSplit); }
    if (estimated) event.afterHp = frame.before.hp - std::min(frame.before.hp,event.amount);
    if (after.actor == frame.owners->body || after.actor == frame.owners->player) {
        U64 sourceHandle = 0;
        if (frame.dot || !frame.hit || frame.attacker == after.actor || !native::Actor(base,frame.attacker,sourceHandle) || !event.amount) return;
        event.kind = EventKind::Incoming;
        if (!after.hp && !rescued && !frame.nested && !estimated && frame.kind==HookApply) {
            static fatal::Trace trace;
            trace.Observe(event.beforeHp,event.afterHp,after.maximum,event.amount,unsigned(after.actor==frame.owners->body),
                [&](unsigned& attack) { return native::Read(frame.hit+0x40,attack); },app::Log);
        }
    } else if (after.enemy && frame.source.kind == Owner::Local) {
        event.kind = EventKind::Owned;
        event.critShare = CritShareOf(event.amount,crit.raw,crit.extra);
        if (!frame.dot) {
            const auto split=ReadSplit(frame.hit);
            Classify(split,event.amount - event.critShare,frame.nested,event.types);
            ReadSource(frame.hit,event);
            // Existing clean interval, top-level local application, no additional game reads.
            if (frame.kind==HookApply && !frame.parent && !frame.nested && !rescued && !skill && !event.summon) {
                static std::atomic<unsigned> budget{8};
                static thread_local hitgap::Trace trace;
                trace.Observe(frame.at,event.target,event.attack,event.weapon,split.valid?split.total:0,
                    event.beforeHp,event.afterHp,budget,app::Log);
            }
        }
        else { event.amount = dotSplit.local; event.kill = event.kill && event.amount; SplitAilments(frame.dotShares.local,event.amount,event.ailmentDamage); }
        constexpr unsigned indexMap[]{2,3,0,6,1,4,5};
        bool statusChanged = false;
        for (std::size_t i = 0; i < 7; ++i) {
            auto& status = event.status[indexMap[i]];
            status.buildup = static_cast<std::uint32_t>(rawBuild[i] > frame.nestedBuild[i] ? rawBuild[i] - frame.nestedBuild[i] : 0);
            status.procs = static_cast<std::uint32_t>(rawProc[i] > frame.nestedProc[i] ? rawProc[i] - frame.nestedProc[i] : 0);
            status.valid = resistance.valid[i] && (status.buildup || status.procs);
            if (status.valid) { status.fraction = 1.0f - static_cast<float>(resistance.remaining[i]) / static_cast<float>(resistance.maximum[i]); statusChanged = true; }
        }
        const float ownPoise = poise > frame.nestedPoise ? poise - frame.nestedPoise : 0.0f;
        event.poise = static_cast<std::uint32_t>(std::lround(std::min(ownPoise,100000.0f)));
        event.broke = broke && !frame.nestedBreak;
        if (!event.amount && !statusChanged && !event.poise && !event.broke) { PushDotRest(event,frame.dotShares,dotSplit.unknown); return; }
    } else if (after.enemy && frame.source.kind == Owner::Unknown && event.amount) {
        // 异常结算的施加者常常不是玩家（叠层中毒、腐败由抗性模块施加）：先按异常拆开，交给工作线程按“谁触发的”认领
        event.kind = EventKind::Unattributed;
        if (frame.dot) {
            event.amount = dotSplit.unknown; dotSplit.unknown = 0;   // 队友那份不记
            SplitAilments(frame.dotShares.complete ? frame.dotShares.unknown : frame.dotShares.all,event.amount,event.ailmentDamage);
            if (!event.amount) { foreign.fetch_add(1,std::memory_order_relaxed); return; }
        }
    }
    else { if (event.amount) foreign.fetch_add(1,std::memory_order_relaxed); return; }
    if (frame.mark && event.kind == EventKind::Owned) {
        markTrace->credited += event.amount;
        if (event.amount) {
            markLocal.fetch_add(1,std::memory_order_relaxed); markAmount.fetch_add(event.amount,std::memory_order_relaxed);
            if (estimated) markEstimated.fetch_add(1,std::memory_order_relaxed);
        }
    }
    if (frame.kind == HookRestage && event.kind == EventKind::Owned && event.amount) {
        restageLocal.fetch_add(1,std::memory_order_relaxed); restageAmount.fetch_add(event.amount,std::memory_order_relaxed);
        if (estimated) restageEstimated.fetch_add(1,std::memory_order_relaxed);
    }
    event.sequence = sequence.fetch_add(1,std::memory_order_relaxed) + 1;
    if (events.Push(event)) ++captured; else ++dropped;
    PushDotRest(event,frame.dotShares,dotSplit.unknown);
}
void __fastcall ApplyHook(U64 module,U64 attacker,U64 hit) {
    Capture frame; const U64 begin = Ticks(); BeginCapture(frame,module,attacker,hit,HookApply); const U64 spent = Ticks() - begin;
    __try { applyOriginal(module,attacker,hit); }
    __finally { const U64 end = Ticks(); Complete(frame,module,AbnormalTermination() != FALSE); frame.owners.Release(); AddTicks(HookApply,spent + Ticks() - end); }
}
void __fastcall DirectHook(U64 module,U64 attacker,U64 hit) {
    Capture frame; const U64 begin = Ticks(); BeginCapture(frame,module,attacker,hit,HookDirect); const U64 spent = Ticks() - begin;
    __try { directOriginal(module,attacker,hit); }
    __finally { const U64 end = Ticks(); Complete(frame,module,AbnormalTermination() != FALSE); frame.owners.Release(); AddTicks(HookDirect,spent + Ticks() - end); }
}
void __fastcall PeriodicHook(U64 module) {
    Capture frame; const U64 begin = Ticks(); BeginCapture(frame,module,0,0,HookPeriodic); const U64 spent = Ticks() - begin;
    __try { periodicOriginal(module); }
    __finally { const U64 end = Ticks(); Complete(frame,module,AbnormalTermination() != FALSE); frame.owners.Release(); AddTicks(HookPeriodic,spent + Ticks() - end); }
}
void __fastcall RestageArmHook(U64 module,float rate) {
    restageArmOriginal(module,rate);
    const U64 begin = Ticks(); NoteRestageArm(module,rate); AddTicks(HookRestage,Ticks() - begin);
}
void __fastcall RestageReplayHook(U64 module,U64 step,std::uint8_t skipEffects) {
    U64 owner = 0;
    if (!native::Read(module + 8,owner)) owner = 0;
    const U64 previous = restageOwner; restageOwner = owner;
    __try { restageReplayOriginal(module,step,skipEffects); }
    __finally { restageOwner = previous; }
}
void __fastcall RestageApplyHook(U64 module,std::int32_t damage,float poise) {
    Capture frame; const U64 begin = Ticks(); BeginCapture(frame,module,0,0,HookRestage); frame.replayed = damage; const U64 spent = Ticks() - begin;
    __try { restageApplyOriginal(module,damage,poise); }
    __finally { const U64 end = Ticks(); Complete(frame,module,AbnormalTermination() != FALSE); frame.owners.Release(); AddTicks(HookRestage,spent + Ticks() - end); }
}
// 和 0x487C80 一样找：表头 +0x10，每个标记 +0 部位、+4 标记血量、+0x28 下一个，取第一个部位相同的；血量 0 的不动
bool MarkWillBreak(U64 module,std::uint8_t part,std::int32_t damage,std::int32_t& markHp) noexcept {
    U64 entry = 0;
    if (!native::Pointer(module) || !native::Read(module + 0x10,entry)) return false;
    for (unsigned visited = 0; entry && visited < 64; ++visited) {
        std::uint8_t entryPart = 0; std::int32_t hp = 0; U64 next = 0;
        if (!native::Pointer(entry) || !native::Read(entry,entryPart) || !native::Read(entry + 4,hp) || !native::Read(entry + 0x28,next)) return false;
        if (entryPart == part) { markHp = hp; return hp != 0 && static_cast<std::int64_t>(hp) - damage <= 0; }
        entry = next;
    }
    return false;
}
void PushMarkDiag(const MarkTrace& trace) noexcept {
    markBreaks.fetch_add(1,std::memory_order_relaxed);
    Diag diag; diag.kind = 2; diag.at = GetTickCount64(); diag.target = trace.target;
    diag.a = static_cast<std::uint32_t>(trace.markHp); diag.b = static_cast<std::uint32_t>(trace.hit); diag.c = trace.directs;
    diag.d = static_cast<std::uint32_t>(std::min<U64>(trace.loss,UINT32_MAX)); diag.e = static_cast<std::uint32_t>(std::min<U64>(trace.credited,UINT32_MAX));
    diag.f = trace.local; diag.g = trace.foreign + trace.unknown * 100 + trace.unusable * 10000;
    diag.rate = static_cast<float>(trace.attribute ? static_cast<unsigned>(trace.placer) : 3U);
    (void)diags.Push(diag);
}
// 破标时查这个部位是谁挂的，查完就删（标记破了，之后再挂是新的一次）。钩子函数里有 __try，锁放在这里
void FindMarkPlacer(MarkTrace& trace) noexcept {
    if (!trace.actor) return;
    SpinGuard guard(markLock);
    const auto mark = markPlaces.Find(trace.actor,trace.target,trace.part,GetTickCount64());
    trace.placer = mark.placer == marks::Placer::Local ? marks::Placer::Local : marks::Placer::Foreign;
    trace.summon = mark.summon;
}
void ForgetMark(const MarkTrace& trace) noexcept {
    if (!trace.actor) return;
    SpinGuard guard(markLock);
    markPlaces.Erase(trace.actor,trace.target,trace.part);
}
// 挂标请求（0x488840 进来时）：攻击者句柄认本机／别人；这个部位这时已经有没破的标记就只是延长
void NoteMarkPlace(U64 module,std::uint8_t part,U64 attackerHandle,std::uint16_t seconds) noexcept {
    U64 actor = 0, handle = 0, attacker = 0, entry = 0;
    if (!native::Pointer(module) || !native::Read(module + 8,actor) || !native::Actor(base,actor,handle)) return;
    if (!native::Pointer(attackerHandle) || !native::Read(attackerHandle,attacker)) attacker = 0;
    bool live = false;
    if (native::Read(module + 0x10,entry)) for (unsigned visited = 0; entry && visited < 64; ++visited) {
        std::uint8_t entryPart = 0; std::int32_t hp = 0; U64 next = 0;
        if (!native::Pointer(entry) || !native::Read(entry,entryPart) || !native::Read(entry + 4,hp) || !native::Read(entry + 0x28,next)) break;
        if (entryPart == part) { live = hp != 0; break; }
        entry = next;
    }
    OwnershipPin owners;
    const Binding binding = ReadOwnership(owners) ? HandleOwner(*owners,attacker) : Binding{};
    owners.Release();
    const auto placer = binding.kind == Owner::Local ? marks::Placer::Local : marks::Placer::Foreign;
    const U64 now = GetTickCount64();
    marks::Mark kept;
    {
        SpinGuard guard(markLock);
        markPlaces.Note(actor,handle,part,placer,binding.summon,live,static_cast<std::int16_t>(seconds),now);
        kept = markPlaces.Find(actor,handle,part,now);
    }
    (placer == marks::Placer::Local ? markPlacesLocal : markPlacesOther).fetch_add(1,std::memory_order_relaxed);
    Diag diag; diag.kind = 3; diag.at = now; diag.target = handle; diag.a = part; diag.b = static_cast<std::uint32_t>(placer);
    diag.c = static_cast<std::uint32_t>(kept.placer); diag.d = live ? 1U : 0U; diag.e = static_cast<std::uint32_t>(static_cast<std::int16_t>(seconds));
    (void)diags.Push(diag);
}
void __fastcall MarkBreakHook(U64 module,std::uint8_t part,std::int32_t damage,U64 attackerHandle) {
    std::int32_t markHp = 0;
    if (!MarkWillBreak(module,part,damage,markHp)) { markBreakOriginal(module,part,damage,attackerHandle); return; }
    MarkTrace trace; trace.markHp = markHp; trace.hit = damage; trace.part = part; trace.outer = ValidFrame(current);
    if (!native::Read(module + 8,trace.actor) || !native::Actor(base,trace.actor,trace.target)) trace.actor = trace.target = 0;
    trace.attribute = markPlaceReady.load(std::memory_order_relaxed) && trace.actor;
    if (trace.attribute) FindMarkPlacer(trace);
    MarkTrace* const previous = markTrace; markTrace = &trace;
    __try { markBreakOriginal(module,part,damage,attackerHandle); }
    __finally { markTrace = previous; ForgetMark(trace); PushMarkDiag(trace); }
}
void __fastcall MarkPlaceHook(U64 module,std::uint8_t part,U64 attackerHandle,std::uint16_t seconds) {
    const U64 begin = Ticks(); NoteMarkPlace(module,part,attackerHandle,seconds); AddTicks(HookDirect,Ticks() - begin);
    markPlaceOriginal(module,part,attackerHandle,seconds);
}
// 收到的同步只记一条 Synced 事件交给工作线程，不改游戏、不调游戏函数；读不到、不是敌人就只放行原函数
void NoteResistSync(U64 module,std::uint8_t kind,std::uint8_t index,std::int32_t before) noexcept {
    U64 vt = 0, actor = 0, actorVt = 0, handle = 0; std::int32_t after = 0;
    if (!ready.load(std::memory_order_acquire) || kind > 1 || index >= 7 || !native::Pointer(module) || !native::Read(module,vt) || vt != base + 0x02C113C8 ||
        !native::Read(module + 8,actor) || !native::Actor(base,actor,handle) || !native::Read(actor,actorVt) || !native::MeterEnemy(base,actor,actorVt) ||
        !native::Read(module + 0x10 + 4 * U64(index),after)) return;
    constexpr unsigned indexMap[]{2,3,0,6,1,4,5};
    Event event; event.kind = EventKind::Synced; event.at = GetTickCount64(); event.target = handle; event.targetActor = actor;
    auto& status = event.status[indexMap[index]];
    // 触发包前面总跟着积累包（剩余值已扣到 1）：轮询把触发算成「之前剩的 + 触发」，这里触发也带上收包前剩的那点
    if (kind == 1) { status.procs = 1; status.buildup = before > 0 ? static_cast<std::uint32_t>(before) : 0; }
    else if (after < before) status.buildup = static_cast<std::uint32_t>(before - after);
    status.valid = status.procs || status.buildup;
    if (!status.valid) return;
    event.sequence = sequence.fetch_add(1,std::memory_order_relaxed) + 1;
    if (events.Push(event)) resistSynced.fetch_add(1,std::memory_order_relaxed); else ++dropped;
}
void __fastcall ResistSyncHook(U64 module,U64 packet) {
    const U64 begin = Ticks();
    std::uint8_t kind = 0xFF, index = 0xFF; std::int32_t before = 0;
    const bool read = native::Read(packet + 8,kind) && native::Read(packet + 9,index) && index < 7 && native::Read(module + 0x10 + 4 * U64(index),before);
    AddTicks(HookDirect,Ticks() - begin);
    resistSyncOriginal(module,packet);
    if (!read) return;
    const U64 again = Ticks(); NoteResistSync(module,kind,index,before); AddTicks(HookDirect,Ticks() - again);
}
void __fastcall HudHook(U64 root,float dt) {
    hudOriginal(root,dt);
    hudRoot.store(root,std::memory_order_relaxed); hudAt.store(GetTickCount64(),std::memory_order_release);
}
// Boss 名字（1.3.3.0 静态分析）：
// - 0x7C8070 填 Boss 血条时，第 g 条用 CSFeMan 组 g 的 [manager+0xCDE0+g*0x68]（NpcName 编号）调 MenuString::NpcName；
//   同一组 +0x10/+0x18 是身体句柄表（就是上面 0xCDF0 那张），第一个句柄 = 血条句柄。
// - 文字：MsgRepositoryImp（[base+0x3C246A8]）先查补丁表 0x1A2 再查 NpcName 0x12（0xE5B350），
//   这里按 LookupEntry 0x27F4D20 / FMG 查找 0x27F5710 的同样步骤只读已加载的 FMG，不调用游戏函数。
constexpr U64 kMsgRepositoryRva = 0x3C246A8;
constexpr U64 kMsgLookupRva = 0x27F4D20;
constexpr unsigned char kMsgLookupBytes[]{0x3B,0x51,0x10,0x73,0x29,0x44,0x3B,0x41,0x14,0x73,0x23,0x48,0x8B,0x41,0x08,0x8B,0xD2,0x48,0x8B,0x0C,0xD0};
constexpr U64 kFmgSearchRva = 0x27F5710;
constexpr unsigned char kFmgSearchBytes[]{0x45,0x33,0xC9,0x4C,0x8B,0xD9,0x3B,0x51,0x2C,0x72,0x42,0x44,0x8B,0x41,0x0C,0x41,0xFF,0xC8,0x41,0x8B,0xC0,0x48,0x83,0xC0,0x03,0x48,0x03,0xC0,0x3B,0x14,0xC1};
constexpr U64 kNpcNameRva = 0xE5B35A;   // NpcName 取文字函数 0xE5B350 +0x0A：先查 0x1A2
constexpr unsigned char kNpcNameBytes[]{0x8B,0xFA,0x44,0x8B,0xCA,0x33,0xD2,0x41,0xB8,0xA2,0x01,0x00,0x00};
constexpr U64 kMsgRepositoryUseRva = 0xAED976;
constexpr unsigned char kMsgRepositoryUseBytes[]{0x48,0x8B,0x0D,0x2B,0x6D,0x13,0x03};   // mov rcx,[base+0x3C246A8]
constexpr U64 kBossGroupRva = 0x7C80B9;
constexpr unsigned char kBossGroupBytes[]{0x4C,0x8D,0xA1,0xF8,0xCD,0x00,0x00};          // lea r12,[manager+0xCDF8]
constexpr U64 kBossNameIdRva = 0x7C81FD;
constexpr unsigned char kBossNameIdBytes[]{0x41,0x8B,0x54,0x24,0xE8};                   // mov edx,[r12-0x18]
bool bossNameReady = false;
bool FmgText(U64 fmg,std::uint32_t id,U64& text) noexcept {
    std::uint32_t groups = 0, lowest = 0, highest = 0;
    if (!native::Pointer(fmg) || !native::Read(fmg + 0x0C,groups) || !groups || groups > 0x10000 || !native::Read(fmg + 0x2C,lowest) || id < lowest ||
        !native::Read(fmg + 0x30 + U64(groups - 1)*16,highest) || id > highest) return false;
    std::int64_t lo = 0, hi = std::int64_t(groups) - 1;
    while (lo <= hi) {
        const auto mid = (lo + hi)/2; const U64 group = fmg + 0x28 + U64(mid)*16;
        std::uint32_t index = 0, first = 0, last = 0;
        if (!native::Read(group,index) || !native::Read(group + 4,first) || !native::Read(group + 8,last)) return false;
        if (id > last) { lo = mid + 1; continue; }
        if (id < first) { hi = mid - 1; continue; }
        U64 offsets = 0, offset = 0;
        if (!native::Read(fmg + 0x18,offsets) || !native::Pointer(offsets) ||
            !native::Read(offsets + U64(std::uint32_t(id - first + index))*8,offset) || !offset || offset > 0x10000000) return false;
        text = fmg + offset; return true;
    }
    return false;
}
bool MessageText(std::uint32_t category,std::uint32_t id,U64& text) noexcept {
    U64 repo = 0, versions = 0, categories = 0, fmg = 0; std::uint32_t versionCount = 0, categoryCount = 0;
    return native::Read(base + kMsgRepositoryRva,repo) && native::Pointer(repo) && native::Read(repo + 0x10,versionCount) && versionCount &&
        native::Read(repo + 0x14,categoryCount) && category < categoryCount && native::Read(repo + 8,versions) && native::Pointer(versions) &&
        native::Read(versions,categories) && native::Pointer(categories) && native::Read(categories + U64(category)*8,fmg) && FmgText(fmg,id,text);
}
bool NpcName(std::uint32_t id,std::array<char,wire::NameBytes>& out) noexcept {
    out = {};
    U64 text = 0;
    if (!MessageText(0x1A2,id,text) && !MessageText(0x12,id,text)) return false;
    std::array<wchar_t,40> wide{}; std::size_t n = 0;
    for (; n + 1 < wide.size(); ++n) { if (!native::Read(text + n*2,wide[n])) return false; if (!wide[n]) break; if (wide[n] < 0x20) return false; }   // 控制字符 = 读到的不是名字
    char utf8[160]{};
    const int bytes = n ? WideCharToMultiByte(CP_UTF8,0,wide.data(),static_cast<int>(n),utf8,static_cast<int>(sizeof(utf8)) - 1,nullptr,nullptr) : 0;
    if (bytes <= 0) return false;
    CopyName(out.data(),out.size(),utf8,static_cast<std::size_t>(bytes));
    return out[0] != 0;
}
struct BossNameCache { U64 handle = 0; std::int32_t id = 0; std::array<char,wire::NameBytes> name{}; };
std::array<BossNameCache,3> bossNameCache{};   // worker only
void BossName(U64 manager,unsigned slot,U64 handle,std::array<char,wire::NameBytes>& out,std::uint32_t& lane) noexcept {
    out = {}; lane = 0;
    const U64 group = manager + 0xCDE0 + slot*0x68;
    U64 begin = 0, end = 0, first = 0; std::int32_t id = 0;
    if (!bossNameReady || !native::Pointer(manager) || !native::Read(group + 0x10,begin) || !native::Read(group + 0x18,end) || !native::Pointer(begin) ||
        end <= begin || !native::Read(begin,first) || !native::SameHandle(first,handle) || !native::Read(group,id) || id <= 0) return;
    lane = static_cast<std::uint32_t>(id);
    auto& cache = bossNameCache[slot];
    if (cache.handle != handle || cache.id != id) {
        cache = {}; cache.handle = handle; cache.id = id;
        const bool found = NpcName(static_cast<std::uint32_t>(id),cache.name);
        app::Log("BOSS_NAME slot=%u id=%d found=%u name=%s",slot,id,found?1U:0U,found?cache.name.data():"-");
    }
    out = cache.name;
}
bool BossNameById(std::uint32_t lane,std::array<char,wire::NameBytes>& out) noexcept {
    out = {};
    struct Cached { std::uint32_t lane = 0; bool found = false; std::array<char,wire::NameBytes> name{}; };
    static std::array<Cached,8> cache{}; static unsigned next = 0;   // worker only
    if (!bossNameReady || lane <= 1 || lane > 0x7FFFFFFF) return false;
    for (const auto& c : cache) if (c.lane == lane) { out = c.name; return c.found; }
    auto& c = cache[next++ % cache.size()];
    c = {}; c.lane = lane; c.found = NpcName(lane,c.name);
    app::Log("BOSS_NAME lane=%u found=%u name=%s",lane,c.found?1U:0U,c.found?c.name.data():"-");
    out = c.name; return c.found;
}
// Boss 血条血量记录（DmBossHpTrace.h）：本机算的当前／最大血量和身上 maxHpRate ≠ 1 的效果。工作线程，每条血条 4 次/秒。
// 效果链表同 PeriodicOwner：ChrIns+0x190 → +0x10 回指本体、+8 第一个节点；节点 +0 参数行、+8 效果 ID、+0x38 下一个；
// SpEffectParam +0x10 = maxHpRate（nrsc 按人数复制的加血行写的也是这里）。游戏线程会同时改链表，读完再核对表头，对不上就下一拍重读。
bosshp::Tracker bossHpTrace;
std::array<U64,bosshp::Tracker::kSlots> bossHpReadAt{};
void TraceBossHp(unsigned slot,U64 now,U64 handle,std::uint32_t lane,std::int32_t bar,U64 body) noexcept {
    if (slot >= bossHpReadAt.size() || (bossHpTrace.Knows(slot,handle) && now - bossHpReadAt[slot] < 250)) return;
    bossHpReadAt[slot] = now;
    const auto victim = native::ActorHp(base,body);
    if (!victim.valid) return;
    bosshp::Sample s;
    s.now = now; s.handle = handle; s.lane = lane; s.bar = bar; s.hp = victim.hp; s.maximum = victim.maximum;
    U64 effects = 0, owner = 0, head = 0, headAgain = 0;
    if (native::Read(body + 0x190,effects) && native::Pointer(effects) && native::Read(effects + 0x10,owner) && owner == body && native::Read(effects + 8,head)) {
        bool ok = true; U64 node = head;
        for (unsigned visited = 0; node; ++visited) {
            U64 next = 0, row = 0; std::int32_t id = 0; float rate = 1.0f;
            if (visited >= 512 || !native::Pointer(node) || !native::Read(node + 0x38,next) || next == node ||
                !native::Read(node,row) || !native::Pointer(row) || !native::Read(node + 8,id) || !native::Read(row + 0x10,rate)) { ok = false; break; }
            if (std::isfinite(rate)) s.SeeRate(id,rate);
            if (std::isfinite(rate) && std::fabs(rate - 1.0f) > 1e-5f) {
                if (s.count < bosshp::kEffects) s.effects[s.count++] = bosshp::Effect{id,rate};
                ++s.total; s.product *= rate;
            }
            node = next;
        }
        s.effectsValid = ok && native::Read(effects + 8,headAgain) && headAgain == head;
    }
    if (!s.effectsValid && bossHpTrace.Knows(slot,handle)) return;
    if (!s.effectsValid) { s.count = s.total = 0; s.product = 1.0f; }
    // Same session table as PeerNetworkIdentity. Never traverse records or load player IDs.
    U64 mgr=0,first=0,last=0,a=0,b=0,again=0;
    if (native::Read(base+kSessionRva,mgr) && native::Pointer(mgr) &&
        native::Read(mgr+0x78,first) && native::Pointer(first) && native::Read(mgr+0x80,last) &&
        native::Read(mgr+0x78,a) && a==first && native::Read(mgr+0x80,b) && b==last &&
        native::Read(base+kSessionRva,again) && again==mgr)
        s.members=bosshp::SessionSize(first,last);
    bossHpTrace.Observe(slot,s,[](const char* text) { app::Log("%s",text); });
}
// Boss 本体状态记录（DmBossBodyTrace.h／DmBossBodyRead.h）。工作线程，每条血条每秒读一次本体，只读。
// 控制 = 游戏 0x3d42a0(ChrIns)：不在联机会话里返回 0；本机玩家 1；+0x553 bit3 → 0；+0x1F9 bit0 → 1；否则拿同步键 +0x78/+0x7C
//   查 [WorldChrMan+0x17530]（0x51a030 → 0x4ea780）。函数里用到的单例（会话 0x3C21EC8、WorldChrMan 0x3C0F0A8、会话状态 6 时
//   0x3C13258）为空会走游戏的报错路径，所以都非空、入口字节对得上才调；+0x1B8 → +0xE8 模块类型为 2（挂在别的角色上）时它会
//   递归到那个角色，这里不跟，记 -2。
// 开销：每拍 QPC 计时（含格式化和写队列），有 Boss 时每 10 秒一行 BOSS_BODY_COST。
bossbody::Tracker bossBodyTrace;
std::array<U64,bossbody::Tracker::kSlots> bossBodyReadAt{};
struct BossBodyCost { U64 windowAt = 0, lastAt = 0, probes = 0, ticks = 0, maxTicks = 0, controls = 0; } bossBodyCost;
constexpr unsigned char kControlEntry[] = {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x30,0x48,0x8b,0xf9,0x33,0xdb,0x89,0x5c,0x24,0x20,0x48,0x8b,0x0d,0x0e,0xdc,0x84,0x03};
constexpr unsigned char kAttachKindEntry[] = {0x8b,0x41,0x50,0x48,0x8d,0x0d,0x9e,0xfa,0x78,0x02,0x8b,0x04,0x81,0xc3};   // 0x484500：[x+0x50] 查 0x2C13FA8 表
using ControlFn = bool(__fastcall*)(U64);
int CallControl(U64 body) noexcept {
    __try { return reinterpret_cast<ControlFn>(base + 0x3D42A0)(body) ? 1 : 0; }
    __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int BossControlledHere(U64 body,U64& controlInvocations) noexcept {
    static int entry = -1;   // 工作线程独占
    if (entry < 0) entry = imageAccepted.load() && native::Bytes(base + 0x3D42A0,kControlEntry) && native::Bytes(base + 0x484500,kAttachKindEntry) ? 1 : 0;
    U64 session = 0, world = 0, online = 0, registry = 0, module = 0, inner = 0; std::int32_t state = 0, type = 0; std::uint32_t kind = 0;
    if (!entry || !native::Read(base + 0x3C21EC8,session) || !native::Pointer(session) || !native::Read(base + 0x3C0F0A8,world) || !native::Pointer(world) ||
        !native::Read(session + 0xC,state)) return -1;
    if (state == 6 && (!native::Read(base + 0x3C13258,online) || !native::Pointer(online))) return -1;
    if (!native::Read(body + 0x1B8,registry) || !native::Pointer(registry) || !native::Read(registry + 0xE8,module) || !native::Pointer(module) ||
        !native::Read(module + 0x10,inner) || !native::Pointer(inner) || !native::Read(inner + 0x50,kind) || kind > 9 ||
        !native::Read(base + 0x2C13FA8 + kind*4ULL,type)) return -1;
    if (type == 2) return -2;
    ++controlInvocations; // 只计实际进入游戏函数的次数，安全检查提前返回不算。
    return CallControl(body);
}
void LogBossBodyCost() noexcept {
    auto& c = bossBodyCost;
    if (!c.probes) return;
    static const U64 frequency = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return static_cast<U64>(f.QuadPart); }();
    const auto us = [](U64 t) { return frequency ? t * 1000000ULL / frequency : 0ULL; };
    app::Log("BOSS_BODY_COST window_ms=%llu probes=%llu controls=%llu cpu_us=%llu max_us=%llu lines=%u",
        c.lastAt - c.windowAt,c.probes,c.controls,us(c.ticks),us(c.maxTicks),bossBodyTrace.Lines());
    c = {};
}
void TraceBossBody(unsigned slot,U64 now,U64 handle,std::uint32_t lane,U64 body,U64 me) noexcept {
    if (slot >= bossBodyReadAt.size() || (bossBodyTrace.Knows(slot,handle) && now - bossBodyReadAt[slot] < bossbody::Tracker::kSampleMs)) return;
    bossBodyReadAt[slot] = now;
    auto& c = bossBodyCost;
    if (c.probes && (now - c.lastAt > 3000 || now - c.windowAt >= 10000)) LogBossBodyCost();   // 停了 3 秒（Boss 没了）或满 10 秒
    const U64 began = Ticks();
    const auto victim = native::ActorHp(base,body);
    if (victim.valid) {
        U64 session = 0, world = 0;
        (void)native::Read(base + 0x3C21EC8,session); (void)native::Read(base + 0x3C0F0A8,world);
        auto s = bossbody::Read(bossbody::Globals{base,world,session},body,me,[](U64 chr) noexcept { return BossControlledHere(chr,bossBodyCost.controls); });
        s.now = now; s.handle = handle; s.lane = lane; s.hp = victim.hp; s.maximum = victim.maximum;
        bossBodyTrace.Observe(slot,s,[](const char* text) { app::Log("%s",text); });
    }
    const U64 spent = Ticks() - began;
    if (!c.probes) c.windowAt = now;
    ++c.probes; c.lastAt = now; c.ticks += spent; c.maxTicks = std::max(c.maxTicks,spent);
}
// 破韧破免窗口（native::BreakWindow）：0..2 Boss 血条显示韧性的那个部位，3 锁定的敌人。工作线程，20 次/秒；
// 没读成就重读，还不行就先沿用 0.3 秒内的上一次，免得颜色跳。
struct BreakSeen { bool open = false; float left = 0, total = 0; U64 handle = 0, readAt = 0; };
std::array<BreakSeen,4> breakLast{};
unsigned breakLines = 0;
void SeeBreak(std::size_t at,U64 actor,U64 now,ui::LockedPoise& bar) noexcept {
    float left = 0, total = 0; int read = -1;
    for (int i = 0; i < 3 && read < 0; ++i) read = native::BreakWindow(actor,left,total);
    auto& last = breakLast[at];
    const bool same = native::SameHandle(last.handle,bar.handle);
    if (read < 0) {
        if (same && last.open && now - last.readAt < 300) { bar.breakLeft = std::max(0.0f,last.left - float(now - last.readAt)/1000.0f); bar.breakTotal = last.total; }
        return;
    }
    if (read > 0 && (!same || !last.open || left > last.left + 0.5f) && breakLines < 200) {
        ++breakLines;
        app::Log("BREAK_BAR at=%u handle=0x%llX left=%.2f total=%.1f",static_cast<unsigned>(at),bar.handle,left,total);
    }
    last = {read > 0,left,total,bar.handle,now};
    if (read > 0) { bar.breakLeft = left; bar.breakTotal = total; }
}
void PollBoss(State& state,U64 now,bool poise) noexcept {
    const auto stamp = hudAt.load(std::memory_order_acquire);
    const auto root = hudRoot.load(std::memory_order_relaxed);
    U64 data = 0, manager = 0;
    if (!stamp || now < stamp || now - stamp > 200 || !native::Pointer(root) || !native::Read(root + 0x60,data) || !native::Pointer(data)) return;
    state.bossKnown = true;
    (void)native::Read(base + 0x3C14A70,manager);
    for (unsigned slot = 0; slot < 3; ++slot) {
        const U64 display = data + 0x19A8 + slot*0xA8;
        unsigned char active = 0; U64 handle = 0, again = 0; std::int32_t maximum = 0;
        if (!native::Read(display,active) || !active || !native::Read(display + 8,handle) || !native::ValidHandle(handle) ||
            !native::Read(display + 0x24,maximum) || maximum <= 0 || maximum > 100000000) continue;
        const auto victim = native::ActorHp(base,native::Resolve(base,state.world,handle));
        bool alive = victim.valid && victim.enemy && native::SameHandle(victim.handle,handle) && victim.hp;
        U64 body = alive ? victim.actor : 0;   // 这条血条显示谁的韧性：血条本体，死了就取同组第一个活着的部位
        const auto noteBody = [&](U64 h) { if (native::ValidHandle(h) && state.bossHandleCount < state.bossHandles.size()) state.bossHandles[state.bossHandleCount++] = h; };
        noteBody(handle);
        const U64 lock = state.lockedPoise.Valid() ? state.lockedPoise.handle : 0;
        bool locked = native::SameHandle(handle,lock);
        // A registered multi-body bar can outlive its first body, and the locked part
        // may be another body of the same bar. Only inspect the validated native vector;
        // no arbitrary enemy scan or HP-size heuristic.
        if (native::Pointer(manager)) for (unsigned group = 0; group < 3; ++group) {   // 每拍都走一遍：伤害明细要认同组的其他身体
            const U64 at = manager + 0xCDF0 + group*0x68; U64 begin = 0, end = 0, first = 0;
            if (!native::Read(at,begin) || !native::Read(at + 8,end) || !native::Pointer(begin) || end <= begin || (end - begin)%8 || end - begin > 16*8 ||
                !native::Read(begin,first) || !native::SameHandle(first,handle)) continue;
            std::array<U64,16> handles{};
            if (!native::Copy(begin,handles.data(),static_cast<std::size_t>(end - begin))) continue;
            U64 beginAgain = 0, endAgain = 0;
            if (!native::Read(at,beginAgain) || beginAgain != begin || !native::Read(at + 8,endAgain) || endAgain != end) continue;
            for (std::size_t i = 0; i < (end - begin)/8; ++i) {
                if (i) noteBody(handles[i]);
                if (native::SameHandle(handles[i],lock)) locked = true;
                if (alive) continue;
                const auto part = native::ActorHp(base,native::Resolve(base,state.world,handles[i]));
                if (part.valid && part.enemy && native::SameHandle(part.handle,handles[i]) && part.hp) { alive = true; body = part.actor; }
            }
        }
        if (alive && native::Read(display + 8,again) && again == handle) {
            state.boss = true; state.bossMaximum = std::max(state.bossMaximum,static_cast<std::uint32_t>(maximum));
            std::uint32_t lane = 0;
            BossName(manager,slot,handle,state.bossNames[slot],lane);
            if (!lane) lane = 1;   // 读不到名字 ID：各台电脑都记成同一场“某个 Boss”
            state.bossIds[slot] = lane;
            if (!state.bossLane || lane < state.bossLane) state.bossLane = lane;
            // 第 slot 格就是 01_000_fe.gfx 里 BossList 的 Item_slot_0（0 在最下面）
            if (locked && state.lockedPoise.bossSlot < 0) state.lockedPoise.bossSlot = static_cast<int>(slot);
            state.bossBodies[slot] = body;
            TraceBossHp(slot,now,handle,lane,maximum,body);
            TraceBossBody(slot,now,handle,lane,body,state.local);
            ui::LockedPoise bar; U64 bodyHandle = 0, bodyAgain = 0;
            if (poise && native::Read(body + 8,bodyHandle) && native::ActorPoise(base,body,bar.remaining,bar.maximum) &&
                native::Read(body + 8,bodyAgain) && bodyAgain == bodyHandle) {
                bar.valid = true; bar.handle = bodyHandle; bar.bossSlot = static_cast<int>(slot); SeeBreak(slot,body,now,bar);
                if (bar.Valid()) state.bossPoise[slot] = bar;
            }
        }
    }
    U64 dataAgain = 0, worldAgain = 0;
    if (!native::Read(root + 0x60,dataAgain) || dataAgain != data || !native::Read(base + 0x3C0F0A8,worldAgain) || worldAgain != state.world) { state.boss = false; state.bossMaximum = 0; state.lockedPoise.bossSlot = -1; state.bossPoise = {};  state.bossNames = {}; state.bossLane = 0; state.bossIds = {}; state.bossKnown = false; }
}
U64 flagManager = 0;   // 工作线程独占：PollFlags 写，TraceFlags 读
std::array<std::uint8_t,abyss_flag_abi::BankBytes> dayBank{};
bool dayValid = false;
void PollFlags(State& state) noexcept {
    const HMODULE core = GetModuleHandleW(L"NightreignRoguelikeCore.dll");
    const auto query = core ? reinterpret_cast<abyss_flag_abi::Call>(GetProcAddress(core,abyss_flag_abi::ExportName)) : nullptr;
    if (!query) return;
    abyss_flag_abi::Snapshot snapshot;
    __try {
        if (query(static_cast<std::uint32_t>(abyss_flag_abi::Action::Read),&snapshot,sizeof(snapshot)) != 1 ||
            snapshot.version != abyss_flag_abi::Version || snapshot.size != sizeof(snapshot)) return;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return; }
    if (!snapshot.manager || !snapshot.data) return;
    state.flagsValid = true;
    state.nightlordPhase = abyss_flag_abi::Bit(snapshot,7510) == 1 || abyss_flag_abi::Bit(snapshot,7511) == 1;
    state.victory = abyss_flag_abi::Bit(snapshot,7512) == 1;
    state.shot = abyss_flag_abi::Bit(snapshot,7513) == 1;
    state.defeat = abyss_flag_abi::Bit(snapshot,7516) == 1;
    if (!state.nightlordPhase && !state.victory && !state.defeat && abyss_flag_abi::Bit(snapshot,7515) == 0 &&
        abyss_flag_abi::Bit(snapshot,7508) == 0) {
        if (abyss_flag_abi::Bit(snapshot,7505) == 1) state.ringDay = 2;
        else if (abyss_flag_abi::Bit(snapshot,7500) == 1) state.ringDay = 1;
    }
    flagManager = snapshot.manager; dayBank = snapshot.bytes; dayValid = true;
}
// 只读旗标记录（大空洞首领开局就出来、打死不出火）：出发后每秒一次，只读不写，变化才写日志。
// 记三类：夜战阶段 1028400xxx／1056400xxx、挂在地块上的首领小地图 m46–m49（4XYY0xxx，有旗标开着才跟）、白天／夜晚 7500–7599。
using Bank = std::array<std::uint8_t,abyss_flag_abi::BankBytes>;
struct TracedGroup { std::uint32_t group = 0; bool present = false; Bank bits{}; };
std::array<TracedGroup,32> traced{};
unsigned tracedCount = 0, discoverNext = 0;
Bank dayTraced{};
bool dayTracedValid = false;
// abyss_flag_abi::FindBank 只找第 7 组；这里同样的有界树查找（最多 64 个节点），组号 = 旗标 / 1000
U64 FindGroupBank(U64 manager,std::uint32_t group) noexcept {
    std::uint32_t divisor = 0, stride = 0; U64 sentinel = 0, node = 0, candidate = 0;
    if (!native::Pointer(manager) || !native::Read(manager + 0x1c,divisor) || divisor != 1000 ||
        !native::Read(manager + 0x20,stride) || stride < abyss_flag_abi::BankBytes || stride > 65536 ||
        !native::Read(manager + 0x38,sentinel) || !sentinel || !native::Read(sentinel + 8,node)) return 0;
    candidate = sentinel; bool ended = false;
    for (int depth = 0; depth < 64; ++depth) {
        std::uint8_t nil = 1; std::uint32_t key = 0; U64 next = 0;
        if (!node || !native::Read(node + 0x19,nil)) return 0;
        if (nil) { ended = true; break; }
        if (!native::Read(node + 0x20,key)) return 0;
        if (key >= group) { candidate = node; if (!native::Read(node,next)) return 0; }
        else if (!native::Read(node + 0x10,next)) return 0;
        if (next == node) return 0;
        node = next;
    }
    std::uint32_t key = 0, kind = 0; U64 bank = 0;
    if (!ended || candidate == sentinel || !native::Read(candidate + 0x20,key) || key != group || !native::Read(candidate + 0x28,kind)) return 0;
    if (kind == 2) { if (!native::Read(candidate + 0x30,bank)) return 0; }
    else if (kind == 1) {
        std::uint32_t index = 0; U64 arena = 0;
        if (!native::Read(candidate + 0x30,index) || !native::Read(manager + 0x28,arena) || !arena) return 0;
        const U64 offset = U64(index) * stride;
        if (offset > 0x7fffffffULL || arena + offset < arena) return 0;
        bank = arena + offset;
    } else return 0;
    return native::Pointer(bank & ~U64(7)) ? bank : 0;
}
bool ReadGroup(U64 manager,std::uint32_t group,Bank& out) noexcept {
    const U64 bank = FindGroupBank(manager,group);
    return bank && native::Copy(bank,out.data(),out.size());
}
int BankBit(const Bank& b,unsigned n) noexcept { return (b[n / 8] >> (7 - (n % 8))) & 1; }
// 永夜存活信标 7552–7591 每秒整段取反（abyss_tuning kBeaconFirst/kBeaconCount），记下来会冲掉别的旗标；只在第 7 组跳过。
constexpr unsigned kAbyssBeaconFirst = 552, kAbyssBeaconLast = 591;
bool Skipped(std::uint32_t group,unsigned n) noexcept { return group == 7 && n >= kAbyssBeaconFirst && n <= kAbyssBeaconLast; }
bool AnySet(const Bank& b) noexcept { for (auto v : b) if (v) return true; return false; }
void LogSetList(std::uint32_t group,const Bank& b,unsigned first,unsigned last) noexcept {
    char list[480]{}; std::size_t used = 0; unsigned count = 0;
    for (unsigned n = first; n <= last; ++n) {
        if (!BankBit(b,n) || Skipped(group,n)) continue;
        ++count;
        if (used + 8 < sizeof(list)) used += std::size_t(std::snprintf(list + used,sizeof(list) - used,"%s%u",used ? "," : "",n));
    }
    app::Log("FLAG_GROUP group=%u present=1 set_count=%u set=%s",group,count,used ? list : "-");
}
void LogDiff(std::uint32_t group,const Bank& before,const Bank& after,unsigned first,unsigned last,unsigned& budget) noexcept {
    for (unsigned n = first; n <= last; ++n) {
        const int was = BankBit(before,n), now = BankBit(after,n);
        if (was == now || Skipped(group,n)) continue;
        if (budget) app::Log("FLAG_CHANGE flag=%u value=%d",group * 1000 + n,now);
        else { app::Log("FLAG_CHANGE_TRUNCATED group=%u",group); return; }
        --budget;
    }
}
void TraceGroup(TracedGroup& g,U64 manager,unsigned& budget) noexcept {
    Bank now{};
    if (!ReadGroup(manager,g.group,now)) {
        if (g.present) { g.present = false; app::Log("FLAG_GROUP group=%u present=0",g.group); }
        return;
    }
    if (!g.present) { g.present = true; g.bits = now; LogSetList(g.group,now,0,999); return; }
    LogDiff(g.group,g.bits,now,0,999,budget);
    g.bits = now;
}
}
void TraceFlags(bool reset) noexcept {
    if (reset || tracedCount == 0) {
        tracedCount = 2; discoverNext = 0; dayTracedValid = false;
        traced[0] = {}; traced[0].group = 1028400;
        traced[1] = {}; traced[1].group = 1056400;
        app::Log("FLAG_TRACE_BEGIN manager=%u read_only=1 groups=1028400,1056400,7500-7599,m46-m49 skip=7552-7591",flagManager ? 1U : 0U);
    }
    const U64 manager = flagManager;
    if (!manager || !native::Pointer(manager)) return;
    unsigned budget = 64;
    if (dayValid) {
        if (!dayTracedValid) { dayTraced = dayBank; dayTracedValid = true; LogSetList(7,dayTraced,500,599); }
        else { LogDiff(7,dayTraced,dayBank,500,599,budget); dayTraced = dayBank; }
    }
    for (unsigned i = 0; i < tracedCount; ++i) TraceGroup(traced[i],manager,budget);
    // 首领小地图组 46000–49990（m46_00–m49_99），每秒查 25 个，16 秒扫完一轮；有旗标开着的才开始跟
    for (unsigned step = 0; step < 25 && tracedCount < traced.size(); ++step, ++discoverNext) {
        const std::uint32_t group = 46000 + (discoverNext % 400) * 10;
        bool known = false;
        for (unsigned i = 0; i < tracedCount && !known; ++i) known = traced[i].group == group;
        Bank bits{};
        if (known || !ReadGroup(manager,group,bits) || !AnySet(bits)) continue;
        auto& g = traced[tracedCount++];
        g = {}; g.group = group; g.present = true; g.bits = bits;
        LogSetList(group,bits,0,999);
    }
}
// 组的存储地址缓存 5 秒（换局时可能重新分配；读失败也马上重找），每 50ms 只拷 125 字节，不走树
void ReadEntryFlags(EntryFlags& out) noexcept {
    static U64 bank7 = 0, bank9 = 0, lookedUp = 0, lookedManager = 0;
    out = {};
    const U64 now = GetTickCount64(), stamp = hudAt.load(std::memory_order_acquire);
    if (stamp && now >= stamp) out.hudAge = now - stamp;
    const U64 manager = flagManager;
    if (!manager || !native::Pointer(manager)) return;
    if (manager != lookedManager || now >= lookedUp + 5000 || !bank7) {
        bank7 = FindGroupBank(manager,7); bank9 = FindGroupBank(manager,9); lookedUp = now; lookedManager = manager;
    }
    Bank b{};
    if (!bank7 || !native::Copy(bank7,b.data(),b.size())) { bank7 = 0; return; }
    for (unsigned i = 0; i < 32; ++i) if (BankBit(b,500 + i)) out.day |= 1u << i;
    if (BankBit(b,550)) out.extra |= nlentry::kExtra7550;
    if (BankBit(b,551)) out.extra |= nlentry::kExtra7551;
    if (BankBit(b,594)) out.extra |= nlentry::kExtra7594;
    out.valid = true;
    std::uint8_t byte = 0;
    if (bank9 && native::Copy(bank9 + 52 / 8,&byte,1)) { out.has9 = true; if ((byte >> (7 - 52 % 8)) & 1) out.extra |= nlentry::kExtra9052; }
    else bank9 = 0;
}

void ReadEntryLords(nllord::Frame& out,U64 me) noexcept {
    U64 world = 0, again = 0;
    if (!ImageAccepted() || !native::Read(base+0x3C0F0A8,world) || !native::Pointer(world)) {
        out.partial = true; return;
    }
    nllord::Reader(out,base).Run(world,me);
    if (!native::Read(base+0x3C0F0A8,again) || world != again) { out.Clear(); out.partial = true; }
}

int EntryLordControl(const nllord::Body& b,U64& controlInvocations) noexcept {
    U64 again = 0, vt = 0;
    if (!native::Read(b.slot,again) || again != b.chr || !native::Read(b.chr,vt) || vt != base + 0x2C18120) return -1;
    return BossControlledHere(b.chr,controlInvocations);
}

bool WouldInstall(U64 imageBase) noexcept {
    return native::ValidateGame(imageBase) && native::Bytes(imageBase + meter_game::OwnedApplyRva,meter_game::OwnedApplyBytes) &&
        native::Bytes(imageBase + acq_contract::DirectRva,acq_contract::DirectBytes) && native::Bytes(imageBase + acq_contract::PeriodicRva,acq_contract::PeriodicBytes);
}
bool Install(U64 imageBase) noexcept {
    if (ready.load()) return true;
    base = imageBase;
    imageAccepted.store(native::ValidateGame(base));
    if (!WouldInstall(base)) { app::Log("ACQUISITION_SKIPPED reason=game_or_function_contract_mismatch expected=1.3.3.0 hooks=0"); return false; }
    typesReady = native::Bytes(base + expansion_contract::DamageResultWriterRva,expansion_contract::DamageResultWriterBytes);
    buddyReady = native::Bytes(base + buddy_contract::GetBuddyRva,buddy_contract::GetBuddyBytes) &&
        native::Bytes(base + buddy_contract::RecordRva,buddy_contract::RecordBytes) && native::Bytes(base + buddy_contract::ResolveRva,buddy_contract::ResolveBytes);
    // Boss 名字只读已加载的文字表，不调用、不挂这些函数。exe 已按时间戳和大小认准是 1.3.3.0，数据地址就是对的；
    // 朋友机器上这六处代码字节有时对不上（别的 MOD 或保护在运行时改了代码），名字就整局读不到。
    // 所以代码字节只记日志，不再挡读名字；读出来的东西照样逐项检查（FMG 结构、句柄对得上）
    {
        struct Check { const char* name; U64 rva; const unsigned char* bytes; std::size_t size; };
        const Check checks[]{
            {"lookup",kMsgLookupRva,kMsgLookupBytes,sizeof kMsgLookupBytes},{"fmg",kFmgSearchRva,kFmgSearchBytes,sizeof kFmgSearchBytes},
            {"npc",kNpcNameRva,kNpcNameBytes,sizeof kNpcNameBytes},{"repo",kMsgRepositoryUseRva,kMsgRepositoryUseBytes,sizeof kMsgRepositoryUseBytes},
            {"group",kBossGroupRva,kBossGroupBytes,sizeof kBossGroupBytes},{"id",kBossNameIdRva,kBossNameIdBytes,sizeof kBossNameIdBytes}};
        for (const auto& c : checks) {
            unsigned char actual[32]{};
            const bool read = native::Copy(base + c.rva,actual,c.size);
            if (read && std::memcmp(actual,c.bytes,c.size) == 0) continue;
            char hex[2*sizeof actual + 1]{};
            for (std::size_t i = 0; read && i < c.size; ++i) std::snprintf(hex + 2*i,3,"%02x",actual[i]);
            app::Log("BOSS_NAME_CODE_MISMATCH which=%s rva=0x%llx actual=%s",c.name,c.rva,read ? hex : "unreadable");
        }
        bossNameReady = imageAccepted.load();
    }
    periodicProofReady = native::Bytes(base + acq_contract::RateAccessorRva,acq_contract::RateAccessorBytes) &&
        native::Bytes(base + acq_contract::FixedAccessorRva,acq_contract::FixedAccessorBytes) && native::Bytes(base + acq_contract::EligibleFlagsRva,acq_contract::EligibleFlagsBytes) &&
        native::Bytes(base + acq_contract::CasterFieldRva,acq_contract::CasterFieldBytes);
    const auto init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) { app::Log("ACQUISITION_SKIPPED reason=minhook_init status=%d",int(init)); return false; }
    RefreshOwnership(GetTickCount64());
    struct Hook { U64 rva; void* detour; void** original; const char* name; };
    const Hook hooks[]{
        {meter_game::OwnedApplyRva,reinterpret_cast<void*>(&ApplyHook),reinterpret_cast<void**>(&applyOriginal),"damage"},
        {acq_contract::DirectRva,reinterpret_cast<void*>(&DirectHook),reinterpret_cast<void**>(&directOriginal),"direct"},
        {acq_contract::PeriodicRva,reinterpret_cast<void*>(&PeriodicHook),reinterpret_cast<void**>(&periodicOriginal),"periodic"}
    };
    std::array<void*,3> installed{}; std::size_t count = 0;
    for (const auto& hook : hooks) {
        auto* address = reinterpret_cast<void*>(base + hook.rva);
        const auto created = MH_CreateHook(address,hook.detour,hook.original);
        const auto enabled = created == MH_OK ? MH_EnableHook(address) : created;
        if (enabled != MH_OK) {
            if (created == MH_OK) (void)MH_RemoveHook(address);
            for (std::size_t i = 0; i < count; ++i) { (void)MH_DisableHook(installed[i]); (void)MH_RemoveHook(installed[i]); }
            app::Log("ACQUISITION_SKIPPED reason=hook_install function=%s status=%d hooks=0",hook.name,int(enabled)); return false;
        }
        installed[count++] = address;
    }
    hookCount.store(count);
    bool hudReady = false;
    if (native::Bytes(base + expansion_contract::HudUpdateRva,expansion_contract::HudUpdateBytes)) {
        auto* address = reinterpret_cast<void*>(base + expansion_contract::HudUpdateRva);
        if (MH_CreateHook(address,reinterpret_cast<void*>(&HudHook),reinterpret_cast<void**>(&hudOriginal)) == MH_OK) {
            if (MH_EnableHook(address) == MH_OK) { ++hookCount; hudReady = true; } else (void)MH_RemoveHook(address);
        }
    }
    // 女爵重演（三个一起装，缺一个就都不装）、铁之眼破标（先装破标，再装挂标请求）：字节对得上才装；装不上只少这两样，别的统计照旧
    const auto installOptional = [&](U64 rva,void* detour,void** original) -> void* {
        auto* address = reinterpret_cast<void*>(base + rva);
        if (MH_CreateHook(address,detour,original) != MH_OK) return nullptr;
        if (MH_EnableHook(address) != MH_OK) { (void)MH_RemoveHook(address); return nullptr; }
        ++hookCount; return address;
    };
    const bool restageBytes = native::Bytes(base + kRestageArmRva,kRestageArmBytes) && native::Bytes(base + kRestageReplayRva,kRestageReplayBytes) &&
        native::Bytes(base + kRestageApplyRva,kRestageApplyBytes) && native::Bytes(base + kSessionUseRva,kSessionUseBytes) && native::Bytes(base + kSessionTestRva,kSessionTestBytes);
    if (restageBytes) {
        // 先装重放和扣血，最后装挂效果：挂上了就一定有人接着记
        void* const replay = installOptional(kRestageReplayRva,reinterpret_cast<void*>(&RestageReplayHook),reinterpret_cast<void**>(&restageReplayOriginal));
        void* const apply = replay ? installOptional(kRestageApplyRva,reinterpret_cast<void*>(&RestageApplyHook),reinterpret_cast<void**>(&restageApplyOriginal)) : nullptr;
        void* const arm = apply ? installOptional(kRestageArmRva,reinterpret_cast<void*>(&RestageArmHook),reinterpret_cast<void**>(&restageArmOriginal)) : nullptr;
        restageReady = arm != nullptr;
        if (!restageReady) for (void* address : {apply,replay}) if (address) { (void)MH_DisableHook(address); (void)MH_RemoveHook(address); --hookCount; }
    }
    if (native::Bytes(base + kMarkBreakRva,kMarkBreakBytes))
        markReady = installOptional(kMarkBreakRva,reinterpret_cast<void*>(&MarkBreakHook),reinterpret_cast<void**>(&markBreakOriginal)) != nullptr;
    if (markReady && native::Bytes(base + kMarkPlaceRva,kMarkPlaceBytes) &&
        installOptional(kMarkPlaceRva,reinterpret_cast<void*>(&MarkPlaceHook),reinterpret_cast<void**>(&markPlaceOriginal)))
        markPlaceReady.store(true,std::memory_order_relaxed);
    if (native::Bytes(base + kResistSyncRva,kResistSyncBytes))
        resistSyncReady = installOptional(kResistSyncRva,reinterpret_cast<void*>(&ResistSyncHook),reinterpret_cast<void**>(&resistSyncOriginal)) != nullptr;
    ready.store(true,std::memory_order_release);
    app::Log("ACQUISITION_READY hooks=%llu types=%u buddies=%u periodic_proof=%u boss_hud=%u boss_names=%u restage=%u mark_trace=%u mark_place=%u resist_sync=%u queue=2048 memory_reads=SEH no_game_writes=1",
        hookCount.load(),typesReady?1U:0U,buddyReady?1U:0U,periodicProofReady?1U:0U,hudReady?1U:0U,bossNameReady?1U:0U,restageReady?1U:0U,markReady?1U:0U,
        markPlaceReady.load()?1U:0U,resistSyncReady?1U:0U);
    return true;
}
bool ImageAccepted() noexcept { return imageAccepted.load(std::memory_order_acquire); }
bool Ready() noexcept { return ready.load(std::memory_order_acquire); }
bool BossNameOf(std::uint32_t lane,std::array<char,wire::NameBytes>& out) noexcept { return BossNameById(lane,out); }
int Hero(U64 actor) noexcept {
    if (!ImageAccepted()) return -1;
    U64 handle = 0;
    if (!native::Actor(base,actor,handle,true)) {
        if (!workerOwnership.valid || actor != workerOwnership.body) return -1;
        actor = workerOwnership.player;
        if (!native::Actor(base,actor,handle,true)) return -1;
    }
    U64 data = 0, dataAgain = 0, handleAgain = 0; std::uint8_t raw = 0, hero = 0;
    if (!native::Read(actor + 0x5A0,data) || !native::Pointer(data) || !native::Read(data + 0xC7,raw) || raw < 1 || raw > 10) return -1;
    using Getter = std::uint8_t(__fastcall*)(U64);
    // The Wardrobe detour preserves this getter for non-sound callsites, including ours.
    __try { hero = reinterpret_cast<Getter>(base + 0x66C320)(actor); }
    __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
    if (hero != raw || !native::Read(actor + 0x5A0,dataAgain) || dataAgain != data || !native::Read(actor + 8,handleAgain) || handleAgain != handle) return -1;
    return static_cast<int>(hero) - 1; // native 1..10 -> atlas Hero0..Hero9
}
// 左侧队友面板：HUD 数据对象 [root+0x60]（就是上面 Boss 血条那个）
// +0x1BA0 起 7 格、每格 0x178，紧接在 3 格 Boss 血条后面：+0 在用、+8 角色句柄（ChrIns+8 的值）、+0x1C 最大血量（>0 才画）。
// 渲染时按槽位顺序，在用的槽依次占第 0、1、2… 个位置（最大血量为 0 的也占位）。只读，不调用游戏函数。
void PollPanels(State& state,U64 now) noexcept {
    constexpr U64 kPanels = 0x1BA0, kStride = 0x178;
    const auto stamp = hudAt.load(std::memory_order_acquire);
    const auto root = hudRoot.load(std::memory_order_relaxed);
    U64 data = 0, dataAgain = 0;
    if (!stamp || now < stamp || now - stamp > 200 || !native::Pointer(root) || !native::Read(root + 0x60,data) || !native::Pointer(data)) return;
    std::array<unsigned char,kStride * 7> rows{};
    if (!native::Copy(data + kPanels,rows.data(),rows.size()) || !native::Read(root + 0x60,dataAgain) || dataAgain != data) return;
    int rank = 0;
    for (std::size_t s = 0; s < state.panels.size(); ++s) {
        const unsigned char* row = rows.data() + s * kStride;
        if (!row[0]) continue;
        U64 handle = 0; std::int32_t maximum = 0;
        std::memcpy(&handle,row + 8,8); std::memcpy(&maximum,row + 0x1C,4);
        auto& panel = state.panels[s];
        panel.rank = rank++; panel.handle = handle; panel.shown = maximum > 0 && native::ValidHandle(handle);
    }
    state.panelsValid = true;
}
// Boss 仇恨：EnemyIns+0x5A0 ComManipulator（核虚表）→ +0xC0 Think → +0xC950 TargetingSystem →
// +0xB8 排好序的敌对表第 0 项 N；N+0x34 == 1 是角色，N+0xA8 是角色句柄（和 PlayerIns+8 比）。
// 覆盖目标 M+0xE8 有效且解析得到角色时以它为准；+0x38 有“位置类”目标（kind 3）时不算盯着谁。只读，不调 AI 函数。
// 这是“首要敌对目标”，不保证等于 Boss 每一刀砍的人；200ms 采样，是时间近似。非房主那边的 AI 表是否在更新未证实，TEAM 日志按结果分类记。
constexpr U64 kComManipulatorVt = 0x2C09558;
enum class AggroRead { NoChain, Positional, None, Character };
AggroRead BossTarget(U64 world,U64 actor,U64& handle) noexcept {
    handle = 0;
    U64 m = 0, vt = 0, think = 0, s = 0, positional = 0, list = 0, node = 0, overrideHandle = 0;
    std::uint32_t kind = 0;
    if (!native::Read(actor + 0x5A0,m) || !native::Pointer(m) || !native::Read(m,vt) || vt != base + kComManipulatorVt ||
        !native::Read(m + 0xC0,think) || !native::Pointer(think) || !native::Read(think + 0xC950,s) || !native::Pointer(s)) return AggroRead::NoChain;
    if (native::Read(m + 0xE8,overrideHandle) && native::ValidHandle(overrideHandle)) {
        U64 resolved = 0, check = 0;
        const U64 target = native::Resolve(base,world,overrideHandle);
        if (native::Actor(base,target,resolved) && native::SameHandle(resolved,overrideHandle) && native::Read(m + 0xE8,check) && check == overrideHandle) { handle = overrideHandle; return AggroRead::Character; }
    }
    if (native::Read(s + 0x38,positional) && native::Pointer(positional) && native::Read(positional + 0x34,kind) && kind == 3) return AggroRead::Positional;
    if (!native::Read(s + 0xB8,list) || !native::Pointer(list) || !native::Read(list,node)) return AggroRead::NoChain;
    if (!node) return AggroRead::None;
    U64 h = 0, sAgain = 0, nodeAgain = 0, hAgain = 0;
    if (!native::Pointer(node) || !native::Read(node + 0x34,kind)) return AggroRead::NoChain;
    if (kind != 1) return AggroRead::None;
    if (!native::Read(node + 0xA8,h) || !native::ValidHandle(h)) return AggroRead::None;
    if (!native::Read(think + 0xC950,sAgain) || sAgain != s || !native::Read(list,nodeAgain) || nodeAgain != node || !native::Read(node + 0xA8,hAgain) || hAgain != h) return AggroRead::NoChain;
    handle = h; return AggroRead::Character;
}
U64 lastAggro = 0;   // 工作线程独占
AggroStats aggro;
void PollAggro(State& state,const Ownership& owners,U64 now) noexcept {
    if (!state.boss) { lastAggro = 0; return; }
    if (lastAggro && now >= lastAggro && now - lastAggro < 200) return;
    const U64 elapsed = lastAggro && now > lastAggro ? std::min<U64>(now - lastAggro,400) : 200;
    lastAggro = now;
    bool mine = false, any = false;
    for (const U64 body : state.bossBodies) {
        if (!body) continue;
        U64 handle = 0; ++aggro.samples; any = true;
        switch (BossTarget(state.world,body,handle)) {
        case AggroRead::NoChain: ++aggro.noChain; break;
        case AggroRead::Positional: ++aggro.positional; break;
        case AggroRead::None: ++aggro.none; break;
        case AggroRead::Character:
            if (native::SameHandle(handle,owners.playerHandle) || native::SameHandle(handle,owners.bodyHandle)) { ++aggro.mine; mine = true; }
            else if (HandleOwner(owners,handle).kind == Owner::Foreign) ++aggro.teammate;
            else ++aggro.other;
            break;
        }
    }
    if (mine && any) state.aggroMs = static_cast<std::uint32_t>(elapsed);
}
// 钩子里排队的诊断行（工作线程写）。每个进程各最多 300 行，到了写一行 *_LIMIT
//   RESTAGE_ARM：重演挂上；caster = 认出的施放者（local 本机／foreign 队友／unknown 认不出），nodes = 链表里 601 节点数
//   MARK_BREAK：铁之眼标记被打破；placer = 挂标人（local 本机／other 别人或本机没看到请求／off 挂标钩子没装），
//     directs = 破标里扣血调用次数，loss = 本机实际掉血，credited = 记给本机的，
//     local／other = 这些扣血认成本机的次数／其余（队友 + 100×认不出 + 10000×读不到）
void DrainDiagnostics() noexcept {
    static unsigned armLines = 0, markLines = 0, placeLines = 0;
    Diag d;
    while (diags.Pop(d)) {
        if (d.kind == 1) {
            if (armLines > 300) continue;
            if (armLines++ == 300) { app::Log("RESTAGE_ARM_LIMIT lines=300"); continue; }
            static const char* const names[]{"unknown","local","foreign"};
            app::Log("RESTAGE_ARM target=0x%llX caster=%s nodes=%u local=%u foreign=%u rate=%.2f owners=%u",
                d.target,names[d.a < 3 ? d.a : 0],d.b,d.c,d.d,static_cast<double>(d.rate),d.e);
        } else if (d.kind == 2) {
            if (markLines > 300) continue;
            if (markLines++ == 300) { app::Log("MARK_BREAK_LIMIT lines=300"); continue; }
            static const char* const placers[]{"none","local","other","off"};
            const unsigned placer = static_cast<unsigned>(d.rate);
            app::Log("MARK_BREAK target=0x%llX placer=%s mark_hp=%d hit=%d directs=%u loss=%u credited=%u local=%u other=%u",
                d.target,placers[placer < 4 ? placer : 0],static_cast<int>(d.a),static_cast<int>(d.b),d.c,d.d,d.e,d.f,d.g);
        } else if (d.kind == 3) {
            //   MARK_PLACE：挂标请求；by = 这次请求的攻击者（local／other），kept = 记下的挂标人（已有标记时仍是原来的），live = 请求时已经有标记
            if (placeLines > 300) continue;
            if (placeLines++ == 300) { app::Log("MARK_PLACE_LIMIT lines=300"); continue; }
            static const char* const placers[]{"none","local","other"};
            app::Log("MARK_PLACE target=0x%llX part=%u by=%s kept=%s live=%u seconds=%d",
                d.target,d.a,placers[d.b < 3 ? d.b : 0],placers[d.c < 3 ? d.c : 0],d.d,static_cast<int>(d.e));
        }
    }
}
void Poll(State& state,int poiseBars) noexcept {
    state = {};
    if (!ImageAccepted()) return;
    DrainDiagnostics();
    const U64 now = GetTickCount64();
    if (now >= nextRoster) { nextRoster = now + 200; RefreshOwnership(now); }
    OwnershipPin owners;
    if (!ReadOwnership(owners)) return;
    state.valid = true; state.world = owners->world; state.local = owners->player; state.localHandle = owners->playerHandle; state.bodyHandle = owners->bodyHandle;
    state.hero = Hero(owners->player);
    unsigned char down = 0;
    if (native::Read(state.local + 0x710,down) && down <= 3) state.downState = down;
    U64 data = 0, mapObject = 0;
    if (native::Read(base + 0x3C078D0,data) && native::Pointer(data)) (void)native::Read(data + 0x164,state.mapFamily);
    if (native::Read(base + 0x3C123F8,mapObject) && native::Pointer(mapObject)) (void)native::Read(mapObject + 0x2C,state.mapRaw);
    state.place = ClassifyMap(state.mapFamily,state.mapRaw);
    if (poiseBars) state.lockedPoise = native::LockedPoise(base);
    if (auto& lock = state.lockedPoise; lock.Valid()) SeeBreak(3,native::Resolve(base,state.world,lock.handle),now,lock);
    PollBoss(state,now,poiseBars == 2); PollAggro(state,*owners,now); owners.Release();
    PollPanels(state,now); PollFlags(state); ++polls;
}
bool ClockReady() noexcept {
    static int matched = -1;
    if (!ImageAccepted()) return false;
    if (matched < 0) matched = native::Bytes(base + speed::kLoadRva,speed::kLoadBytes) && native::Bytes(base + speed::kAdvanceRva,speed::kAdvanceBytes) &&
        native::Bytes(base + speed::kResyncRva,speed::kResyncBytes) ? 1 : 0;
    return matched == 1;
}
U64 ClockObject() noexcept {
    U64 clock = 0;
    return ClockReady() && native::Read(base + speed::kClockRva,clock) && native::Pointer(clock) ? clock : 0;
}
// stop：位 0–1 = 游戏的两个停钟开关（0x3C12C00／01），位 2–4 = 时钟的 +0x130（这一帧走不走）、+0x131、+0x132
ClockProbe ProbeClock() noexcept {
    ClockProbe out;
    const U64 clock = ClockObject();
    U64 packed = 0; unsigned char freeze[2]{}, step[3]{};
    if (!clock || !native::Read(clock + speed::kRate,out.rate) || !native::Read(clock + speed::kBaseRate,out.base) || !native::Read(clock + 0x100,packed) ||
        !native::Copy(base + 0x3C12C00,freeze,2) || !native::Copy(clock + 0x130,step,3)) return out;
    out.stop = (freeze[0] ? 1U : 0U) | (freeze[1] ? 2U : 0U) | (step[0] ? 4U : 0U) | (step[1] ? 8U : 0U) | (step[2] ? 16U : 0U);
    out.seconds = std::uint32_t((((packed >> 34) & 31) * 60 + ((packed >> 39) & 63)) * 60 + ((packed >> 45) & 63));
    const unsigned subsec = unsigned((packed >> 12) & 1023);
    if (subsec > 999 || ((packed >> 45) & 63) > 59 || ((packed >> 39) & 63) > 59 ||
        out.seconds >= 86400 || ClockObject() != clock) return out;
    out.ms = out.seconds * 1000 + subsec;
    out.object = clock;
    out.valid = true;
    return out;
}
AggroStats TakeAggroStats() noexcept { const AggroStats out = aggro; aggro = {}; return out; }
bool Pop(Event& event) noexcept { return events.Pop(event); }
// 轮询表只在工作线程里用。最近 90 秒内本机打过的敌人，每拍读抗性模块和上一拍比
struct Watched { U64 actor = 0, handle = 0, lastHit = 0; Resistance resistance; };
std::array<Watched,16> watched{};
void WatchTarget(U64 actor,U64 handle,U64 now) noexcept {
    if (!actor || !native::ValidHandle(handle)) return;
    Watched* slot = nullptr;
    for (auto& w : watched) if (w.actor == actor && native::SameHandle(w.handle,handle)) { w.lastHit = now; return; }
    for (auto& w : watched) if (!w.actor) { slot = &w; break; }
    if (!slot) slot = &*std::min_element(watched.begin(),watched.end(),[](const Watched& a,const Watched& b) { return a.lastHit < b.lastHit; });
    *slot = {}; slot->actor = actor; slot->handle = handle; slot->lastHit = now;
}
void PollResist(U64 now,std::vector<ResistObservation>& out) noexcept {
    out.clear();
    if (!ready.load(std::memory_order_acquire)) return;
    constexpr unsigned indexMap[]{2,3,0,6,1,4,5};
    for (auto& w : watched) {
        if (!w.actor) continue;
        const auto victim = native::MeterHp(base,w.actor);
        if (now < w.lastHit || now - w.lastHit > 90000 || !victim.valid || !victim.enemy || !native::SameHandle(victim.handle,w.handle)) { w = {}; continue; }
        const auto next = ReadResistance(victim);
        if (!next.module) { w.resistance = {}; continue; }
        if (w.resistance.module == next.module) for (std::size_t i = 0; i < 7; ++i) {
            if (!w.resistance.valid[i] || !next.valid[i]) continue;
            const auto change = PolledResistChange(w.resistance.Side(i),next.Side(i));
            if (!change.buildup && !change.procs) continue;
            ResistObservation o; o.at = now; o.target = victim.handle; o.targetActor = w.actor; o.ailment = int(indexMap[i]);
            o.buildup = change.buildup; o.procs = change.procs;
            o.fraction = 1.0f - static_cast<float>(next.remaining[i]) / static_cast<float>(next.maximum[i]);
            out.push_back(o);
        }
        w.resistance = next;
    }
}
namespace {
// 地址全部来自 1.3.3.0，对象都先核对虚表
constexpr U64 kGameDataMan = 0x3C078D0, kItemInstances = 0x3C131C8, kMapManager = 0x3C149D8;
constexpr U64 kResultGameVt = 0x2BE6ED8, kSummaryDataVt = 0x2C81AA8, kTrackDataVt = 0x2C81AD0;
constexpr std::uint16_t kTrackLimits[3] = {5399, 1079, 1079};
bool ResultObjects(U64& rg,U64& summary,U64& track) noexcept {
    U64 g = 0, vt = 0, owner = 0;
    if (!native::Read(base + kGameDataMan,g) || !native::Pointer(g) || !native::Read(g + 0x40,rg) || !native::Pointer(rg) ||
        !native::Read(rg,vt) || vt != base + kResultGameVt || !native::Read(rg + 8,vt) || vt != base + kSummaryDataVt) return false;
    summary = rg + 0x10;   // 结算汇总正文（SummaryData+8）
    return native::Read(rg + 0x8A0,track) && native::Pointer(track) && native::Read(track,vt) && vt == base + kTrackDataVt &&
        native::Read(track + 8,owner) && owner == rg;
}
// 实例表：句柄低 24 位带 0x800000 的是实例，低 16 位是下标；否则低 24 位就是参数 ID（如徒手）
bool ReadWeapon(std::uint32_t handle,WeaponSnap& out) noexcept {
    out = {};
    const std::uint32_t low = handle & 0x00FFFFFFU;
    if (!handle || low == 0x00FFFFFFU) return false;
    if (!(low & 0x00800000U)) { if (low >= 0x7FFFFFU) return false; out.id = low; return true; }
    const std::uint32_t index = low & 0xFFFFU;
    U64 table = 0, item = 0; std::uint32_t check = 0, id = 0;
    std::array<std::int32_t,5> effects{}; std::array<std::uint8_t,2> extra{};
    if (index == 0xFFFFU || !native::Read(base + kItemInstances,table) || !native::Pointer(table) || !native::Read(table + 8 + 8 * U64(index),item) ||
        !native::Pointer(item) || !native::Read(item + 8,check) || check != handle || !native::Read(item + 0xC,id) || (id >> 28) != 0 ||
        !native::Read(item + 0x20,effects) || !native::Read(item + 0x34,extra)) return false;
    out.id = id; out.effects = effects; out.extra = extra;
    return true;
}
// 遗物实例：+0xC 是带类别位 0x8 的 EquipParamAntique ID，+0x18 三条效果，+0x40 三条按格配对的不利效果
constexpr U64 kRelicEffects = 0x18, kRelicCurses = 0x40;
bool ReadRelic(std::uint32_t handle,RelicSnap& out) noexcept {
    out = {};
    const std::uint32_t low = handle & 0x00FFFFFFU, index = handle & 0xFFFFU;
    if (!handle || ((handle >> 28) & 7) != 4 || !(low & 0x00800000U) || low == 0x00FFFFFFU || index >= 0x1400) return false;
    U64 table = 0, item = 0; std::uint32_t check = 0, id = 0;
    std::array<std::int32_t,3> effects{}, curses{};
    if (!native::Read(base + kItemInstances,table) || !native::Pointer(table) || !native::Read(table + 8 + 8 * U64(index),item) ||
        !native::Pointer(item) || !native::Read(item + 8,check) || check != handle || !native::Read(item + 0xC,id) || (id >> 28) != 8 ||
        (id & 0x0FFFFFFFU) == 0x0FFFFFFFU || !native::Read(item + kRelicEffects,effects) || !native::Read(item + kRelicCurses,curses)) return false;
    out.id = id & 0x0FFFFFFFU; out.effects = effects; out.curses = curses;
    return out.id != 0;
}
// MSVC std::map 按键找节点：头节点 +8 是根，左 +0、右 +0x10，+0x19 非 0 = 空节点；最多走 64 步
template<class Key> U64 FindNode(U64 head,U64 keyOffset,Key key) noexcept {
    U64 node = 0; std::uint8_t nil = 0;
    if (!native::Pointer(head) || !native::Read(head + 8,node)) return 0;
    for (int step = 0; step < 64 && native::Pointer(node) && node != head; ++step) {
        Key at{};
        if (!native::Read(node + 0x19,nil) || nil || !native::Read(node + keyOffset,at)) return 0;
        if (at == key) return node;
        if (!native::Read(node + (key < at ? 0 : 0x10),node)) return 0;
    }
    return 0;
}
// 配置里正在用的献器和它的六个句柄：PlayerGameData+0xC7 英雄号 → 献器管理 +0x6F8 的英雄树（+0x20）里这名英雄的节点，+0x2C 是献器 ID；
// 通用献器（heroType 11）的格子存在英雄节点自己的树（+0x38），英雄专用的存在共用树（+0x08）。插件不读参数表，所以两棵都找。
bool ConfiguredVessel(U64 pg,std::int32_t& vessel,std::array<std::uint32_t,6>& handles) noexcept {
    std::uint8_t hero = 0; U64 owner = 0, heads[2]{};
    if (!native::Read(pg + 0xC7,hero) || !native::Read(pg + 0x6F8,owner) || !native::Pointer(owner) || !native::Read(owner + 0x20,heads[0])) return false;
    const U64 heroNode = FindNode<std::uint8_t>(heads[0],0x20,hero);
    if (!heroNode || !native::Read(heroNode + 0x2C,vessel) || vessel <= 0 || !native::Read(heroNode + 0x38,heads[0]) || !native::Read(owner + 8,heads[1])) return false;
    for (U64 head : heads) {
        const U64 node = FindNode<std::int32_t>(head,0x1C,vessel);
        std::int32_t check = 0;
        if (node && native::Read(node + 0x20,check) && check == vessel && native::Read(node + 0x24,handles)) return true;
    }
    return false;
}
// 本机这局的遗物：内容读实际装上的六个句柄（PlayerGameData+0x2F4，游戏结算也从这里抄）；
// 献器 ID 只有配置里那个献器的六格和装上的一致时才记（不一致说明配置后来改过，这局用的是哪个献器证明不了）
bool ReadRelics(U64 pg,RelicLoadout& out) noexcept {
    out = {};
    std::array<std::uint32_t,6> equipped{}, configured{};
    std::int32_t vessel = -1;
    if (!native::Read(pg + 0x2F4,equipped)) return false;
    bool any = false;
    for (std::size_t i = 0; i < equipped.size(); ++i) any = ReadRelic(equipped[i],out.slots[i]) || any;
    if (ConfiguredVessel(pg,vessel,configured) && configured == equipped) out.vessel = vessel;
    return any || out.vessel > 0;
}
// 遗物大改后：原生六格空着，遗物在 Core 自己的存档里。Abyss 的 EldenNR_RelicRecordV1(序号, &steam, 缓冲, 大小)
// 给本机（序号 0，steam 0）和 Core「查看」名单上的队友（1..，steam = 队友）各一段 JSON（词条文字、数值按当时版本），
// 返回要的字节数（含 0 结尾，0 = 没有这人）。没有 Abyss 或旧 Abyss 就没有，战绩照旧写原生六格
using RelicRecordFn = std::uint32_t(__cdecl*)(std::uint32_t,std::uint64_t*,char*,std::uint32_t);
void ReadRelicsV2(ResultCapture& capture) noexcept {
    const HMODULE abyss = GetModuleHandleW(L"EldenNR-Abyss.dll");
    const auto fn = abyss ? reinterpret_cast<RelicRecordFn>(GetProcAddress(abyss,"EldenNR_RelicRecordV1")) : nullptr;
    if (!fn) return;
    try {
        std::string buf(32768,'\0');
        for (std::uint32_t i = 0; i < 6; ++i) {
            std::uint64_t steam = 0;
            const std::uint32_t need = fn(i,&steam,buf.data(),static_cast<std::uint32_t>(buf.size()));
            if (!need) { if (i) break; continue; }
            if (need > buf.size() || (i && !steam)) continue;
            KeepRelicsV2(capture.relicsV2,i ? steam : 0,std::string(buf.data(),need - 1));
        }
    } catch (...) {}
}
// 天赋树：Abyss 的 EldenNR_TreeRecordV1(缓冲, 大小) 给本机英雄的天赋树 JSON，返回要的字节数（含 0 结尾，0 = 还没有）
using TreeRecordFn = std::uint32_t(__cdecl*)(char*,std::uint32_t);
void ReadTree(ResultCapture& capture) noexcept {
    const HMODULE abyss = GetModuleHandleW(L"EldenNR-Abyss.dll");
    const auto fn = abyss ? reinterpret_cast<TreeRecordFn>(GetProcAddress(abyss,"EldenNR_TreeRecordV1")) : nullptr;
    if (!fn) return;
    try {
        std::string buf(kTreeBytes + 1,'\0');
        const std::uint32_t need = fn(buf.data(),static_cast<std::uint32_t>(buf.size()));
        if (!need || need > buf.size()) return;
        std::string json(buf.data(),need - 1);
        if (TreeOk(json)) capture.tree = std::move(json);
    } catch (...) {}
}
// 游戏结算记录里每人的六格遗物（[轨迹+0xAF38+8×槽位] +0x1BC 起 6 × 0x20：带类别位的 ID、三条效果、三条不利效果）
bool ParseRelicRecords(const std::uint8_t* r,RelicLoadout& out) noexcept {
    out = {};
    bool any = false;
    for (std::size_t i = 0; i < out.slots.size(); ++i) {
        const std::uint8_t* q = r + 0x20 * i; std::uint32_t id = 0;
        std::memcpy(&id,q,4);
        const std::uint32_t row = id & 0x0FFFFFFFU;
        if ((id >> 28) != 8 || row == 0x0FFFFFFFU || !row) continue;
        auto& x = out.slots[i];
        x.id = row; std::memcpy(x.effects.data(),q + 4,12); std::memcpy(x.curses.data(),q + 0x10,12);
        any = true;
    }
    return any;
}
void ParseEquipment(const std::uint8_t* e,WeaponSnap& out) noexcept {
    std::memcpy(&out.id,e,4);
    std::memcpy(&out.effects[0],e + 8,12); std::memcpy(&out.effects[3],e + 0x14,8);
    out.extra = {e[0x1C],e[0x1D]};
    std::memcpy(&out.value,e + 0x48,4);
    if ((out.id >> 28) != 0) out = {};
}
// 一个 0x250 的结算玩家记录
bool ParseSlot(const std::uint8_t* p,NativeSlot& out) {
    out = {};
    std::memcpy(&out.playerId,p,4);
    if (out.playerId < 0) return false;
    wchar_t name[18]{}; std::memcpy(name,p + 4,34);
    out.nameUnits = wcsnlen(name,17);
    if (out.nameUnits) WideCharToMultiByte(CP_UTF8,0,name,static_cast<int>(out.nameUnits),out.name,static_cast<int>(sizeof(out.name) - 1),nullptr,nullptr);
    auto& l = out.loadout;
    l.source = LoadoutSource::Native;
    std::memcpy(&l.level,p + 0x28,4);
    if (l.level < 0 || l.level > 999) l.level = -1;
    l.stats[0] = p[0x2C]; for (int i = 0; i < 6; ++i) std::memcpy(&l.stats[1 + i],p + 0x30 + 4 * i,4);
    l.statsValid = true;
    for (int i = 0; i < 3; ++i) { ParseEquipment(p + 0x48 + 0x50 * i,l.weapons[2 * i + 1]); ParseEquipment(p + 0x138 + 0x50 * i,l.weapons[2 * i]); }
    std::memcpy(l.accessories.data(),p + 0x228,16);
    return true;
}
// 轨迹 slot 的 [from, count) 段
bool ReadTrack(U64 track,int slot,std::size_t from,std::vector<RoutePoint>& out,std::size_t& count) {
    std::uint16_t n = 0; U64 buffer = 0;
    if (!native::Read(track + 0x1F10 + 0x10 * U64(slot),n) || !native::Read(track + 0x1F18 + 0x10 * U64(slot),buffer)) return false;
    count = n;
    if (n > kTrackLimits[slot]) return false;
    if (n <= from) return true;
    if (!native::Pointer(buffer)) return false;
    std::vector<std::uint8_t> raw((n - from) * 16);
    if (!native::Copy(buffer + 16 * from,raw.data(),raw.size())) return false;
    for (std::size_t i = 0; i < n - from; ++i) {
        RoutePoint r; std::memcpy(&r.ms,&raw[i * 16],4); std::memcpy(&r.x,&raw[i * 16 + 8],4); std::memcpy(&r.y,&raw[i * 16 + 12],4);
        if (!std::isfinite(r.x) || !std::isfinite(r.y) || std::fabs(r.x) > 1e7f || std::fabs(r.y) > 1e7f) return false;
        if (!out.empty() && r.ms < out.back().ms) return false;
        out.push_back(r);
    }
    return true;
}
}
// 这局的模式和难度：永夜模块 EldenNR_RunModeV1，出征地图里每秒读一次
using RunModeFn = std::uint32_t(__cdecl*)();
std::uint32_t ReadRunMode() noexcept {
    const HMODULE abyss = GetModuleHandleW(L"EldenNR-Abyss.dll");
    const auto fn = abyss ? reinterpret_cast<RunModeFn>(GetProcAddress(abyss,"EldenNR_RunModeV1")) : nullptr;
    return fn ? fn() : 0;
}
// 深渊的本局诅咒：永夜模块 EldenNR_RunCursesV1(缓冲, 大小)，返回要的字节数（含 0 结尾，0 = 不在深渊局里）
using RunCursesFn = std::uint32_t(__cdecl*)(char*,std::uint32_t);
std::string ReadRunCurses() {
    const HMODULE abyss = GetModuleHandleW(L"EldenNR-Abyss.dll");
    const auto fn = abyss ? reinterpret_cast<RunCursesFn>(GetProcAddress(abyss,"EldenNR_RunCursesV1")) : nullptr;
    if (!fn) return {};
    try {
        std::string buf(kCursesBytes + 1,'\0');
        const std::uint32_t need = fn(buf.data(),static_cast<std::uint32_t>(buf.size()));
        if (!need || need > buf.size()) return {};
        buf.resize(need - 1);
        return buf;
    } catch (...) { return {}; }
}
// 不依赖原生结算对象：一局中途退出或队友没有原生槽位时，Core 的记录仍能读。
bool ReadPowers(ResultCapture& capture) noexcept {
    const HMODULE abyss = GetModuleHandleW(L"EldenNR-Abyss.dll");
    const auto fn = abyss ? reinterpret_cast<PowerRecordFn>(GetProcAddress(abyss,"EldenNR_PowerRecordV1")) : nullptr;
    try { return capture.powers.Read(fn); } catch (...) { return false; }
}
void CaptureResult(ResultCapture& capture,bool full) {
    if (!ImageAccepted()) return;
    U64 rg = 0, summary = 0, track = 0;
    if (!ResultObjects(rg,summary,track)) return;
    std::uint32_t header[2]{};
    if (!native::Read(summary,header)) return;
    const U64 key = track ^ (U64(header[0]) << 32 | header[1]);
    if (key != capture.key) { capture.route.clear(); capture.key = key; }
    // 本机路线：只读新增的点；点数变少 = 游戏清了轨迹（回圆桌），保留已读的
    std::size_t count = 0; std::vector<RoutePoint> fresh;
    if (ReadTrack(track,0,capture.route.size(),fresh,count) && count >= capture.route.size()) {
        if (!fresh.empty() && !capture.route.empty() && fresh.front().ms < capture.route.back().ms) capture.route.clear();
        else capture.route.insert(capture.route.end(),fresh.begin(),fresh.end());
    }
    // 结算槽位（汇总正文 +0x58 起，3 × 0x250）
    std::array<std::uint8_t,0x250 * 3> slots{};
    U64 g = 0, pg = 0; std::int32_t localId = -1;
    const bool haveSlots = native::Copy(summary + 0x58,slots.data(),slots.size());
    if (native::Read(base + kGameDataMan,g) && native::Pointer(g) && native::Read(g + 8,pg) && native::Pointer(pg)) (void)native::Read(pg + 8,localId);
    std::array<NativeSlot,3> parsed{};
    int localSlot = -1;
    if (haveSlots) for (int s = 0; s < 3; ++s) if (ParseSlot(&slots[0x250 * s],parsed[s]) && localId >= 0 && parsed[s].playerId == localId) localSlot = s;
    // 本机装备：实时读装配槽 0..5（PlayerGameData+0x1D8 → +0xB4 起的句柄）
    if (native::Pointer(pg)) {
        Loadout self; std::array<std::uint32_t,6> handles{}; std::int32_t level = -1, fallback = -1;
        bool any = false;
        if (native::Read(pg + 0x1D8 + 0xB4,handles)) for (int i = 0; i < 6; ++i) any = ReadWeapon(handles[i],self.weapons[i]) || any;
        if (native::Read(pg + 0x10C,level) && level <= 0) (void)native::Read(pg + 0x68,fallback);
        // 遗物出发后就不能换，读不到时沿用这局上次读到的
        const bool relics = ReadRelics(pg,self.relics);
        if (!relics) self.relics = capture.self.relics;
        self.level = level > 0 && level <= 999 ? level : fallback > 0 && fallback <= 999 ? fallback : -1;
        if (localSlot >= 0) {
            const auto& slot = parsed[localSlot].loadout;
            // 词条后两格实例里可能是空的（游戏回退到武器参数行），同一把武器就用结算槽位里游戏算好的
            for (int i = 0; i < 6; ++i) {
                auto& w = self.weapons[i];
                const auto& shown = slot.weapons[i];
                if (!any) { w = shown; continue; }
                if (!w.Valid() || w.id != shown.id) continue;
                w.value = shown.value;   // 结算画面的数值只有槽位里有
                for (int k = 0; k < 5; ++k) if (w.effects[k] <= 0 && shown.effects[k] > 0) w.effects[k] = shown.effects[k];
            }
            self.accessories = slot.accessories; self.stats = slot.stats; self.statsValid = true;
            if (self.level < 0) self.level = slot.level;
            any = true;
        }
        if (any || relics) { self.source = LoadoutSource::Self; capture.self = self; capture.selfValid = true; }
    }
    if (!full) return;
    ReadRelicsV2(capture);
    ReadTree(capture);
    if (haveSlots) {
        capture.localSlot = localSlot;
        for (int s = 0; s < 3; ++s) {
            auto& next = parsed[s];
            if (next.playerId < 0) continue;
            // 轨迹 1、2 对应结算槽位 1、2（游戏按槽位里的玩家 ID 找人）；本机不在槽位 0 时对不上，不取
            if (s > 0 && localSlot == 0) { std::size_t n = 0; std::vector<RoutePoint> route; if (ReadTrack(track,s,0,route,n)) next.loadout.route = std::move(route); }
            // 遗物同理：本机在槽位 0 时，结算记录 1、2 对应结算槽位 1、2；没有献器 ID
            U64 record = 0; std::array<std::uint8_t,6 * 0x20> relicRaw{};
            if (s > 0 && localSlot == 0 && native::Read(track + 0xAF38 + 8 * U64(s),record) && native::Pointer(record) && native::Copy(record + 0x1BC,relicRaw.data(),relicRaw.size()))
                (void)ParseRelicRecords(relicRaw.data(),next.loadout.relics);
            auto& old = capture.slots[s];
            if (old.playerId == next.playerId && next.loadout.route.size() < old.loadout.route.size()) next.loadout.route = std::move(old.loadout.route);
            old = std::move(next);
        }
    }
    std::uint8_t phaseCount = 0; std::array<std::uint8_t,8 * 0x18> phaseRaw{};
    if (native::Read(track + 0x20,phaseCount) && phaseCount <= 8 && native::Copy(track + 0x24,phaseRaw.data(),phaseRaw.size())) {
        std::vector<PhaseSpan> phases;
        for (std::size_t i = 0; i < phaseCount; ++i) {
            const auto* q = &phaseRaw[i * 0x18]; PhaseSpan p;
            p.a = q[0]; p.b = q[1]; std::memcpy(&p.value,q + 4,4); std::memcpy(&p.x,q + 8,4); std::memcpy(&p.y,q + 12,4);
            std::memcpy(&p.startMs,q + 16,4); std::memcpy(&p.endMs,q + 20,4);
            if (std::isfinite(p.value) && std::isfinite(p.x) && std::isfinite(p.y)) phases.push_back(p);
        }
        if (phases.size() >= capture.phases.size()) capture.phases = std::move(phases);
    }
    std::uint16_t eventCount = 0;
    if (native::Read(track + 0x1F40,eventCount) && eventCount <= 999 && !eventCount && capture.events.empty()) capture.eventsRead = true;
    if (native::Read(track + 0x1F40,eventCount) && eventCount && eventCount <= 999 && eventCount >= capture.events.size()) {
        std::vector<std::uint8_t> raw(std::size_t(eventCount) * 0x1C);
        if (native::Copy(track + 0x1F44,raw.data(),raw.size())) {
            std::vector<LogEvent> logEvents;
            for (std::size_t i = 0; i < eventCount; ++i) {
                const auto* q = &raw[i * 0x1C]; LogEvent e;
                std::memcpy(&e.ms,q,4); std::memcpy(&e.logId,q + 4,4); e.arg = q[8]; std::memcpy(&e.aux,q + 12,4); std::memcpy(&e.x,q + 16,4); std::memcpy(&e.y,q + 20,4);
                if (std::isfinite(e.x) && std::isfinite(e.y)) logEvents.push_back(e);
            }
            capture.events = std::move(logEvents); capture.eventsRead = true;
        }
    }
    // 结算地图换算参数：[[[base+0x3C149D8]+0xA0]+0x240]+0x1F8
    U64 manager = 0, owner = 0, map = 0; std::array<std::uint8_t,0x28> c{};
    if (native::Read(base + kMapManager,manager) && native::Pointer(manager) && native::Read(manager + 0xA0,owner) && native::Pointer(owner) &&
        native::Read(owner + 0x240,map) && native::Pointer(map) && native::Copy(map + 0x1F8,c.data(),c.size())) {
        MapContext m; m.tileZ = c[9]; m.tileX = c[0xA];
        std::memcpy(&m.originX,&c[0xC],4); std::memcpy(&m.originZ,&c[0x14],4); std::memcpy(&m.offsetX,&c[0x18],4); std::memcpy(&m.offsetY,&c[0x1C],4); std::memcpy(&m.scale,&c[0x20],4);
        m.valid = std::isfinite(m.originX) && std::isfinite(m.originZ) && std::isfinite(m.offsetX) && std::isfinite(m.offsetY) && std::isfinite(m.scale) && m.scale > 0;
        if (m.valid) { m.raw = capture.map.raw; capture.map = m; }
    }
}
void TakeDotUnowned(std::vector<DotUnowned>& out) noexcept {
    out.clear();
    SpinGuard guard(dotUnownedLock);
    for (auto& e : dotUnowned) if (e.ticks) { out.push_back(e); e = {}; }
}
Statistics Stats() noexcept {
    Statistics s;
    s.captured = captured.load(); s.dropped = dropped.load(); s.invalid = invalid.load(); s.overlap = overlap.load(); s.polls = polls.load(); s.hooks = hookCount.load();
    s.recovered = recovered.load(); s.quiet = quiet.load(); s.unusable = unusable.load(); s.foreign = foreign.load(); s.hookTicks = hookTicks.load(); s.hookMaxTicks = hookMaxTicks.exchange(0);
    for (unsigned i = 0; i < HookKinds; ++i) { s.calls[i] = calls[i].load(); s.overlapBy[i] = overlapBy[i].load(); s.ticksBy[i] = ticksBy[i].load(); }
    s.periodicWalks = periodicWalks.load(); s.periodicSilentLoss = periodicSilentLoss.load();
    s.dotLocalTicks = dotLocalTicks.load(); s.dotLocalAmount = dotLocalAmount.load(); s.dotForeignTicks = dotForeignTicks.load(); s.dotForeignAmount = dotForeignAmount.load();
    s.dotUnknownTicks = dotUnknownTicks.load(); s.dotUnknownAmount = dotUnknownAmount.load(); s.dotMixedTicks = dotMixedTicks.load(); s.dotMixedLocal = dotMixedLocal.load();
    s.dotMixedForeign = dotMixedForeign.load(); s.dotMixedUnknown = dotMixedUnknown.load(); s.dotIncompleteTicks = dotIncompleteTicks.load(); s.dotIncompleteAmount = dotIncompleteAmount.load();
    s.restageArmsLocal = restageArmsLocal.load(); s.restageArmsForeign = restageArmsForeign.load(); s.restageArmsUnknown = restageArmsUnknown.load();
    s.restageLocal = restageLocal.load(); s.restageEstimated = restageEstimated.load(); s.restageAmount = restageAmount.load(); s.markBreaks = markBreaks.load();
    s.markPlacesLocal = markPlacesLocal.load(); s.markPlacesOther = markPlacesOther.load(); s.markLocal = markLocal.load(); s.markEstimated = markEstimated.load(); s.markAmount = markAmount.load();
    s.restageHooks = restageReady; s.markHook = markReady; s.markPlaceHook = markPlaceReady.load();
    s.resistSynced = resistSynced.load(); s.resistSyncHook = resistSyncReady;
    s.collectionDisabled = collectionDisabled.load();
    return s;
}
}
