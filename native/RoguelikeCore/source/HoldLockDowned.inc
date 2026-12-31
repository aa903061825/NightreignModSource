// Included after BeastRide. One decision per continuous press. No stored actor or
// node pointers: lock nodes are rebuilt, and a slot can be reused between frames.
#include "HoldLockDowned.h"
namespace hold_downed {
namespace SN = ::sinner_native;
namespace BR = ::beast_ride;
constexpr UP kManager = 0x3c13c48, kMenu = 0x3c149d8;
constexpr UP kButton = 0xf6fff0, kRaw = 0x27eb9e0, kForbidden = 0x3d32b0;
constexpr UP kOwner = 0x7551a0, kFindPart = 0x27f2470, kRay = 0xdae1a0, kAltRay = 0xdae320, kHigh = 0x7560f0;
constexpr UP kKeyCall = 0xc3b8bf, kPlayerCall = 0x757df0, kScoring = 0x75910e;
constexpr unsigned kNodes = 64; // 0x2800 / 0xa0
using Toggle = int(__cdecl*)();
struct Settings {
    Toggle get{};
    Id retry{};
    Mode Value(Id now) noexcept {
        if (!get && now >= retry) {
            retry = now + 1000;
            if (const auto m = GetModuleHandleW(L"NightreignDamageMeter.dll"))
                get = reinterpret_cast<Toggle>(GetProcAddress(m, "EldenNR_HoldLockDownedV1"));
        }
        if (get) {
            __try { return get() ? Mode::On : Mode::Off; }
            __except (EXCEPTION_EXECUTE_HANDLER) { get = nullptr; retry = now + 1000; }
        }
        return Mode::Off;   // the F7 switch is off by default; without it the key stays the game's
    }
};
inline Settings settings{};

// EmoteWheel also accepts chat while the game can still see R3. No chat export.
// Verify the two opposite stores in OpenChat / CloseChat before reading g_chatOpen.
// Never write to the wheel. A rebuilt wheel only loses this one check, not the feature.
enum class Wheel : U8 { Closed, Open };
struct Chat {
    UP flag{};
    Id retry{};
    Wheel Unknown() noexcept {
        retry = ~Id{};
        Log("HOLD_LOCK_CHAT|checked=0|reason=layout");
        return Wheel::Closed;
    }
    Wheel State(Id now) noexcept {
        if (!flag && now >= retry) {
            retry = now + 1000;
            const UP m = reinterpret_cast<UP>(GetModuleHandleW(L"NightreignEmoteWheel.dll"));
            if (!m) return Wheel::Closed;
            constexpr U8 open[] = {0xc6,0x05,0xe4,0x41,0x2b,0x00,0x01};
            constexpr U8 shut[] = {0xc6,0x05,0xfa,0x4c,0x2c,0x00,0x00};
            __try {
                const UP nt = m + Read<U32>(m+0x3c);
                if (Read<U32>(nt) != IMAGE_NT_SIGNATURE || Read<U32>(nt+0x50) <= 0x2f287d ||
                    memcmp(reinterpret_cast<void*>(m+0x3e692),open,sizeof open) ||
                    memcmp(reinterpret_cast<void*>(m+0x2db7c),shut,sizeof shut)) return Unknown();
                flag = m+0x2f287d;
            } __except (EXCEPTION_EXECUTE_HANDLER) { return Unknown(); }
        }
        if (!flag) return Wheel::Closed;
        return Read<U8>(flag) == 1 ? Wheel::Open : Wheel::Closed;
    }
};
inline Chat chat{};
inline bool Menu() noexcept {
    const auto ui = Read<UP>(imageBase+kMenu);
    // The two branches of F70011/F7001B in the game's input mask.
    const auto mask = ui ? Read<U32>(ui+0x48,~0u) : 0u;
    return (mask & 0xfffffefdu) || (mask & 0x100100u);
}
inline Result Block(UP input, UP mgr, UP me, Id now) noexcept {
    if (!mgr || !me || !Read<UP>(mgr+0x2838) || !Read<U8>(mgr+0x29ab) || Read<U8>(mgr+0x2832) || Menu())
        return Result::Disabled;
    if (chat.State(now) == Wheel::Open) return Result::Chat;
    // Same device and physical key reader used at 27EC966 by the action map.
    // fnr_controls and XInput both feed it. A remapped lock still comes from 1B.
    const UP device = Read<UP>(input+0x10);
    const auto raw = Fn<bool(__fastcall*)(UP,int)>(kRaw);
    if (device && raw(device,2010) && raw(device,2011)) return Result::Chord;
    return Fn<bool(__fastcall*)(UP)>(kForbidden)(me) ? Result::Disabled : Result::Waiting;
}
inline Result Eligible(UP point, UP me, Id id) noexcept {
    if (!point || (id & 0xf0000000ull) != 0x10000000ull) return Result::NoAlly;
    // The game resolves the current WorldChrMan entry via the point's handle.
    // Compare the full generation before reading the down state, even on F6.
    const UP chr = Fn<UP(__fastcall*)(UP)>(kOwner)(point);
    if (!chr || Read<Id>(chr+8) != id) return Result::Left;
    if (chr == me || !BR::carry::Downed(chr)) return Result::NoAlly;
    if (sinner_blight::IsSinner(SN::NpcRow(chr))) return Result::Sinner;
    if ((Read<U8>(point+0x75) & 9) != 1) return Result::NotLockable;
    // 4B13D0 sets bit 0 on component 13. Also honour our own mouth while the
    // one-frame veto is being renewed. Another player's beast is not ours.
    const auto part = Fn<UP(__fastcall*)(UP,int,int)>(kFindPart)(chr+BR::body::kLockPoints,13,0);
    if (part && (Read<std::uint16_t>(part+0x28) & 1)) return Result::NotLockable;
    if (const auto bite = BR::body::Bitten(chr); bite && BR::Changed(me) && BR::BeastOf(me) == bite->beast.load())
        return Result::NotLockable;
    return Result::Waiting;
}
inline bool Within(UP mgr, UP frame, UP node, UP point) noexcept {
    // 758924, 758C6B: when looking straight at the point any angular
    // allowance fades to zero if the native fade is enabled.
    const float margin = (!Read<U8>(mgr+0x29b2) && !(Read<U8>(mgr+0x29b1) && Read<U8>(frame+0x28)))
        ? Read<float>(mgr+0x2928) + Read<U8>(point+0x74) : 0.f;
    const Volume v{Read<float>(node+0x60), Read<float>(node+0x68), margin,
        Read<float>(mgr+0x2934), Read<float>(mgr+((Read<U8>(point+0x75)&0x10) ? 0x2944 : 0x2940)),
        Read<float>(mgr+0x294c), Read<float>(mgr+0x295c), Read<float>(mgr+0x2964), Read<float>(frame+0x60)};
    return v.Within();
}
inline bool Clear(UP mgr, UP frame, UP node, U8 flags) noexcept {
    // 0x80 was cleared by 75893B, and set by 758EEB only for THIS update's ray.
    if (flags & 0x80) return !(flags & 0x40);
    const UP physics = Read<UP>(frame+0xf0); // [rbp-10h], rbp = original rsp+100h
    if (!physics) return false;
    using V = SN::Position;
    alignas(16) V origin = Read<V>(frame+0x140); // [rbp+40h] camera, not player
    const V p = Read<V>(node);
    alignas(16) V delta{p.x-origin.x,p.y-origin.y,p.z-origin.z,p.w-origin.w};
    if (!SN::Finite(origin) || !SN::Finite(delta)) return false;
    const auto ray = Fn<bool(__fastcall*)(UP,int,const V*,const V*)>(Read<U8>(mgr+0x29b4) ? kAltRay : kRay);
    if (!ray(physics,0x68,&origin,&delta)) return true;
    if (!Fn<bool(__fastcall*)(UP)>(kHigh)(node)) return false;
    delta.y = p.y + .5f - origin.y;
    return !ray(physics,0x68,&origin,&delta);
}

inline Press press{};
inline SRWLOCK mutex = SRWLOCK_INIT;
inline std::atomic<bool> active{}, pending{};
inline void Say(const Press& p, const char* action, Id who=0) noexcept {
    Log("HOLD_LOCK_DOWNED|enabled=%u|source=%s|start=%u|changed=%u|ms=%u|action=%s|result=%s|handle=%llx",
        unsigned(p.setting != Mode::Off), settings.get ? "DamageMeter" : "none",
        unsigned(p.first != Mode::Off), unsigned(p.changes),
        unsigned((std::min)(p.seconds,3600.f)*1000.f+.5f), action, Name(p.why), static_cast<unsigned long long>(who));
}
inline void Finish() noexcept {
    if (press.longEnough && !press.done) Say(press,"skip");
    press = {};
    pending.store(false,std::memory_order_release);
    active.store(false,std::memory_order_release);
}
inline bool Sample(UP input, float before, bool down, bool tap, float dt) noexcept {
    const Id now = GetTickCount64();
    const Mode mode = settings.Value(now);
    if (!down) {
        if (!press.active) return tap;
        press.Option(mode);
        if (mode == Mode::Off) press.why = Result::Off;
        const bool action = press.Tap(tap);
        Finish();
        return action;
    }
    if (before == 0 && press.active && press.seconds > 0) Finish();
    const UP me = LocalPlayer();
    const Result blocked = mode == Mode::Off || press.done ? Result::Waiting :
        Block(input,Read<UP>(imageBase+kManager),me,now);
    press.Down(before,dt,mode,blocked);
    const Id meId = me ? Read<Id>(me+8) : 0;
    if (!press.me) press.me = meId;
    if (press.me != meId) press.veto = press.why = Result::Left;
    press.posted = now;
    active.store(true,std::memory_order_release);
    pending.store(press.Wants(),std::memory_order_release);
    return tap;
}
inline bool __fastcall Button(UP input, float before, U8* down, float dt) noexcept {
    // Always call the unmodified function, once, with the original out argument.
    const bool tap = Fn<bool(__fastcall*)(UP,float,U8*)>(kButton)(input,before,down);
    if (!*down && !active.load(std::memory_order_acquire)) return tap;
    AcquireSRWLockExclusive(&mutex);
    bool result = tap;
    __try { result = Sample(input,before,*down != 0,tap,dt); }
    __except (EXCEPTION_EXECUTE_HANDLER) { press.why = Result::Fault; Finish(); }
    ReleaseSRWLockExclusive(&mutex);
    return result;
}
// 757DF0 and 75910E are in the same lock update on the same thread. Publish
// exactly one decision to the scorer, never a pointer into a previous list.
struct Decision { Press key{}; bool armed{}, locked{}; };
inline thread_local Decision decision{};
inline void Begin(UP mgr, UP actor) noexcept {
    const Id now = GetTickCount64();
    press.Option(settings.Value(now));
    if (!press.Wants()) { press.why = Result::Off; return; }
    const UP me = LocalPlayer();
    if (now - press.posted > 200) press.veto = Result::Expired;
    else if (chat.State(now) == Wheel::Open) press.veto = Result::Chat;
    else if (!me || !actor || Read<Id>(me+8) != press.me ||
             (actor != me && (!BR::Changed(me) || actor != BR::BeastOf(me)))) press.veto = Result::Left;
    else if (!mgr || mgr != Read<UP>(imageBase+kManager) || !Read<U8>(mgr+0x29ab) ||
             !Read<UP>(mgr+0x2838) || Read<U8>(mgr+0x2832) || Menu() ||
             Fn<bool(__fastcall*)(UP)>(kForbidden)(actor)) press.veto = Result::Disabled;
    if (press.veto != Result::Waiting) { press.why = press.veto; return; }
    const bool locked = Read<U8>(mgr+0x2830) != 0;
    if (locked && !Read<U8>(mgr+0x2831)) { press.why = press.veto = Result::Disabled; return; }
    // Native C3B910 requests a lock by setting next=1. Doing this BEFORE the
    // game's 757F57 gate preserves its empty-list camera reset, preview, timing
    // and auto-target rules. Never toggle off an existing lock.
    if (!locked) *reinterpret_cast<U8*>(mgr+0x2831) = 1;
    decision = {press,true,locked};
    press.done = true;
}
inline UP __fastcall Player(UP world, UP mgr) noexcept {
    const UP actor = Fn<UP(__fastcall*)(UP)>(0x519430)(world);
    decision.armed = false;
    if (!pending.load(std::memory_order_acquire)) return actor;
    AcquireSRWLockExclusive(&mutex);
    __try { if (pending.exchange(false)) Begin(mgr,actor); }
    __except (EXCEPTION_EXECUTE_HANDLER) { press.why = press.veto = Result::Fault; }
    ReleaseSRWLockExclusive(&mutex);
    return actor;
}
inline Result Choose(UP mgr, UP frame, Id& chosen) noexcept {
    if (!mgr || !Read<U8>(mgr+0x2830) || Read<U8>(mgr+0x2832)) return Result::Disabled;
    const UP me = LocalPlayer();
    if (!me || !SN::World() || Read<Id>(me+8) != decision.key.me) return Result::Left;

    // Gather on the game's lock thread after native pruning. From here to the
    // scorer no callbacks rewrite this list. Never save it for the next frame.
    const bool locked = decision.locked;
    Choices choices{};
    UP old{}, node = Read<UP>(mgr+0x10);
    if (!node) return Result::NoPoints;
    unsigned count = 0;
    for (UP n = node; n; n = Read<UP>(n+0x88)) {
        if (++count > kNodes) return Result::Invalid;
        if (!(Read<U8>(n+0x98) & 0x20)) continue;
        if (old) return Result::Invalid;
        old = n;
        if (!locked) continue; // the native preview also has 0x20
        const UP pt = Read<UP>(n+0x90);
        const Id id = pt ? Read<Id>(pt+0x80) : 0;
        if (Eligible(pt,me,id) == Result::Waiting) choices.current = id;
    }
    Result miss = Result::NoAlly;
    for (unsigned i=0; i<count && node; ++i,node=Read<UP>(node+0x88)) {
        const UP pt = Read<UP>(node+0x90);
        const Id id = pt ? Read<Id>(pt+0x80) : 0;
        const Result reason = Eligible(pt,me,id);
        if (reason != Result::Waiting) { if (miss == Result::NoAlly) miss = reason; continue; }
        const U8 flags = Read<U8>(node+0x98);
        const float dot = Read<float>(node+0x6c);
        // A fresh 0x10 is authoritative for a non-current point; otherwise
        // keep the distance checks and relax just the two facing tests.
        if (!std::isfinite(dot) || ((!(flags & 0x10) || (node == old && locked)) && !Within(mgr,frame,node,pt))) {
            if (miss != Result::Wall) miss = Result::Range;
            continue;
        }
        if (!Clear(mgr,frame,node,flags)) { miss = Result::Wall; continue; }
        choices.Add({node,id,dot,Read<float>(node+0x60)});
    }
    const Pick pick = choices.Best();
    if (!pick.node) return miss;
    const UP point = Read<UP>(pick.node+0x90);
    if (!point || Read<Id>(point+0x80) != pick.id || Eligible(point,me,pick.id) != Result::Waiting)
        return Result::Left;
    chosen = pick.id;
    if (locked && pick.id == choices.current) return Result::OnlyCurrent;
    // 75914B rejects even a marked node without 0x10. Clear 0x40 only after
    // Clear() confirmed this point. The old target's auto-switch has higher
    // priority than the current flag (7591CA); discard it only on success.
    if (old && old != pick.node) *reinterpret_cast<U8*>(old+0x98) &= 0xdf;
    *reinterpret_cast<U8*>(pick.node+0x98) = U8((Read<U8>(pick.node+0x98) & 0xbf) | 0x30);
    *reinterpret_cast<U8*>(frame+0x28) = 0;
    *reinterpret_cast<UP*>(frame+0x30) = 0;
    *reinterpret_cast<float*>(mgr+0x297c) = 0;
    // Native scoring, player/handle publication, camera, and all later
    // unlocks stay native. No direct player, team or camera writes.
    return Result::Switched;
}
inline void __fastcall Score(UP mgr, UP frame) noexcept {
    if (!decision.armed) return;
    decision.armed = false;
    Id who{};
    __try { decision.key.why = Choose(mgr,frame,who); }
    __except (EXCEPTION_EXECUTE_HANDLER) { decision.key.why = Result::Fault; }
    const char* action = decision.key.why == Result::Switched ? "ally" :
        decision.key.why == Result::Disabled ? "skip" : decision.locked ? "keep" : "tap";
    Say(decision.key,action,who);
}

// NR 9545e873. Validate the sites, the original targets, and the stack and
// scoring instructions relied on by the two adapters and the frame snapshot.
inline constexpr BR::NativeGuard guards[] = {
    {kKeyCall,5,{0xe8,0x2c,0x47,0x33,0x00}},
    {kPlayerCall,5,{0xe8,0x3b,0x16,0xdc,0xff}},
    {kScoring,9,{0xf3,0x44,0x0f,0x10,0x15,0x49,0xe3,0x4a,0x02}},
    {0xc3b6bd,3,{0x0f,0x28,0xf2}},
    {0xc3b906,16,{0x80,0xb9,0x30,0x28,0,0,0,0x0f,0x94,0xc0,0x88,0x81,0x31,0x28,0,0}},
    {0x757f6c,8,{0x41,0x0f,0xb6,0x87,0x31,0x28,0,0}},
    {0x757f89,7,{0x41,0x88,0x87,0x30,0x28,0,0}},
    {0xc3b8ad,18,{0x4c,0x8d,0x44,0x24,0x68,0xf3,0x0f,0x10,0x8b,0x68,0x02,0x00,0x00,0x48,0x8d,0x4c,0x24,0x20}},
    {kButton,13,{0x40,0x53,0x48,0x83,0xec,0x30,0x41,0xc6,0x00,0x00,0x49,0x8b,0xd8}},
    {0xf70038,10,{0xba,0x1b,0,0,0,0xe8,0xde,0xc7,0x87,0x01}},
    {0x27ec963,8,{0x48,0x8b,0xcd,0xe8,0x75,0xf0,0xff,0xff}},
    {kRaw,10,{0x48,0x89,0x5c,0x24,8,0x57,0x48,0x83,0xec,0x20}},
    {kForbidden,20,{0x48,0x8b,0x41,0x60,0x48,0x8b,0x88,0xc8,0,0,0,0x8b,0x41,0x18,0xc1,0xe8,3,0x24,1,0xc3}},
    {0x519430,16,{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x8b,0x0d,0xf8,0x5e,0x6f,0x03}},
    {0x757d38,14,{0x48,0x8d,0xa8,0x68,0xfe,0xff,0xff,0x48,0x81,0xec,0x70,2,0,0}},
    {0x757df5,7,{0x4c,0x8b,0xe0,0x48,0x89,0x45,0xf8}},
    {0x757ff2,11,{0x48,0x8b,0x88,0x98,0,0,0,0x48,0x89,0x4d,0xf0}},
    {0x757f57,17,{0x41,0x38,0x9f,0x32,0x28,0,0,0x74,0x0c,0x66,0x41,0x89,0x9f,0x31,0x28,0,0}},
    {0x757f90,9,{0x41,0x38,0x9f,0xab,0x29,0,0,0x75,0x1f}},
    {kOwner,13,{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8d,0x99,0x80,0,0,0}},
    {kFindPart,14,{0x48,0x8b,0x41,0x10,0x48,0x85,0xc0,0x74,0x17,0x80,0x78,0x18,0,0x74}},
    BR::kGuards[0],
    {0x758e98,22,{0xf3,0x44,0x0f,0x11,0x53,0x60,0xf3,0x0f,0x11,0x7b,0x64,0xf3,0x44,0x0f,0x11,0x6b,0x68,0xf3,0x0f,0x11,0x73,0x6c}},
    {0x758f0c,5,{0xe8,0x0f,0x54,0x65,0}},
    {0x758f3e,5,{0xe8,0x5d,0x52,0x65,0}},
    {kRay,10,{0x48,0x89,0x5c,0x24,0x10,0x55,0x56,0x57,0x48,0x8d}},
    {kAltRay,10,{0x48,0x89,0x5c,0x24,0x10,0x55,0x56,0x57,0x48,0x8d}},
    {kHigh,11,{0x48,0x83,0xec,0x28,0x48,0x8b,0x89,0x90,0,0,0}},
    {0x7591db,35,{0x0f,0xb6,0x8b,0x98,0,0,0,0x0f,0xb6,0xc1,0xf6,0xc1,0x20,0x74,0x14,0x45,0x38,0xaf,0x30,0x28,0,0,0x74,0x0b,0xf3,0x0f,0x10,0x0d,0x21,8,0x25,3,0x4c,0x8b,0xf3}},
    {0x759249,7,{0x4c,0x39,0x6c,0x24,0x30,0x74,0x3b}},
    {0x7592a7,7,{0x80,0x8f,0x98,0,0,0,0x20}},
    {0x7596d6,15,{0x41,0x0f,0xb6,0x87,0x30,0x28,0,0,0x41,0x88,0x87,0x31,0x28,0,0}}
};
// A separate, optional all-or-none transaction while the Core has the game
// threads paused. A competing patch, even one made after Prepare, cannot make
// the Core roll back its other sites. No allocation or logging while paused.
struct InstallPlan {
    std::vector<Patch> sites;
    std::vector<DWORD> protection;
    void* page{};
    UP bad{};
    const char* reason{"main-not-installed"};
    bool installedHere{};
    void Prepare(const std::vector<Patch>& other) {
        if ((bad = BR::FirstBad(guards)) != 0) { reason = "byte-guard"; return; }
        for (const auto& p : other) for (unsigned i = 0; i < 3; ++i) {
            const UP a = imageBase + guards[i].rva;
            if (p.address < a+guards[i].n && a < p.address+p.before.size()) {
                bad = guards[i].rva; reason = "overlap"; return;
            }
        }
        Code code;
        code.bytes({0x0f,0x28,0xde}); // movaps xmm3,xmm6 (dt), rcx/xmm1/r8 unchanged
        code.absolute(reinterpret_cast<UP>(&Button));
        const auto player = code.b.size();
        code.bytes({0x4c,0x89,0xfa}); // rdx=r15 (manager), rcx=world
        code.absolute(reinterpret_cast<UP>(&Player));
        const auto score = code.b.size();
        // At this instruction no volatile register or condition code is live.
        // rsp is aligned and already has the native 32-byte call area.
        code.bytes({0x4c,0x89,0xf9,0x48,0x89,0xe2,0x48,0xb8}); // rcx=r15, rdx=rsp
        code.u64(reinterpret_cast<UP>(&Score));
        code.bytes({0xff,0xd0,0x48,0xb8}); code.u64(imageBase+0x2c07460);
        code.bytes({0xf3,0x44,0x0f,0x10,0x10}); // replay movss xmm10,[-FLT_MAX]
        code.absolute(imageBase+kScoring+9);
        page = NearMemory(imageBase,0x07c5d600);
        if (!page) { reason = "no-page"; return; }
        memcpy(page,code.b.data(),code.b.size());
        DWORD old{};
        if (!VirtualProtect(page,0x10000,PAGE_EXECUTE_READ,&old) ||
            !FlushInstructionCache(GetCurrentProcess(),page,code.b.size())) { reason = "page-rx"; return; }
        const UP entry[] = {0,player,score};
        for (unsigned i = 0; i < 3; ++i) {
            const auto& g = guards[i];
            auto p = JumpPatch(imageBase+g.rva,g.b,g.n,reinterpret_cast<UP>(page)+entry[i]);
            if (!p.address) { bad = g.rva; reason = "rel32"; return; }
            if (i < 2) p.after[0] = 0xe8;
            sites.push_back(std::move(p));
        }
        protection.resize(sites.size());
    }
    void ObserveIp(UP ip) noexcept {
        for (const auto& p : sites) if (ip >= p.address && ip < p.address+p.before.size()) {
            bad = p.address-imageBase; reason = "busy";
        }
    }
    void Commit() noexcept {
        if (bad || sites.size()!=3) return;
        if ((bad = BR::FirstBad(guards)) != 0) { reason = "byte-guard"; return; }
        abyss_core_install::Failure failure{};
        const auto r = abyss_core_install::Commit(sites,0,0,0,protection,failure);
        installedHere = r.committed;
        bad = failure.address >= imageBase ? failure.address-imageBase : 0;
        reason = !r.protectionRestored ? "restore" : r.committed ? "ready" : "commit";
    }
    void Report() noexcept {
        if (!installedHere && page) { VirtualFree(page,0,MEM_RELEASE); page = nullptr; }
        Log("HOLD_LOCK_INSTALL|active=%u|reason=%s|rva=%llx",unsigned(installedHere),reason,static_cast<unsigned long long>(bad));
    }
};
} // namespace hold_downed
