#pragma once
// 命运轮盘: the ticket the last-day merchant hands out for 0 runes is taken at once and opens Abyss's
// wheel panel. Each 转动 there asks Core for a spin: Core takes the price off the rune balance, rolls the
// prize on its update thread and publishes it for the wheel. When the
// wheel stops (on its own, stopped or skipped) Abyss reports the reveal and the prize arrives as a
// personal three-choice orb through the same factory as the Abyss orbs; if no orb can be made the
// runes go back. The n-th spin of an expedition costs (n + 1) x 33333; the Roundtable Hold resets it (Hub).
// 轮盘券 (遗物商店): using one (RelicShop.inc sees its marker, Coupon) opens the panel with one free spin
// that does not raise the price; a panel opened by a coupon allows that spin only. An orb that cannot be made gives the
// free spin back. View V3 adds `free` (spins without runes left) and `coupon` (this panel came from a coupon).
// 一掷千金 (核心遗物): every merchant lists the ticket (RelicShop.inc), the paid spins rise slowly (GamblePrice,
// less the engine's shop 调律), and with the day's first spin is free. relic_sys::eng sets
// gamble / day while the run's engine is 一掷千金; runSpins (every spin this expedition, free ones too) feeds its 攻击力 line.
//was one flat 33,333 for every spin; the same day,
// after the estimate for a 2,000,000-rune run, the 66,666 cap is gone.
//it also sets `direct`, and the prize
// comes as one thing instead of the three-choice orb (RelicEngine.inc WheelPrize). gear and items only, a 潜在能力 is the orb.
#include <bcrypt.h>
#include "LotteryPolicy.generated.h"
namespace lottery {
// kRevealMs: the latest a full wheel reveals, the fallback when Abyss never reports.
inline constexpr std::uint64_t kRevealMs = 6600, kRetryMs = 2000, kPollMs = 250, kDebitQuietMs = 2000;
inline constexpr U32 kTries = 5, kHubMap = 0x0a000000u;
// Abyss's Roundtable flag (abyss_protocol.h kHubFlag), set by the mod's events while at the hub.
inline constexpr int kHubFlag = 7599;
// A stay at the Roundtable lasts far longer than this; nothing is read while the price is already base.
inline constexpr std::uint64_t kHubPollMs = 5000;
// PlayerGameData+0x6C holds the rune balance. The game's AddRunes (0x2098C0) does nothing more than
// clamp and write it for a negative delta, so the price is written straight back like the refund.
inline constexpr UP kRuneOffset = 0x6C;
enum Status : U32 {Idle = 0, Spinning = 1, NoRunes = 2, Failed = 3, Refunded = 4, Granted = 5, Spent = 6};
// Shared with Abyss (abyss_lottery_api.h); the layout is the ABI.
struct View {U32 size, open, spin, prize, seed, paid, price, runes, spins, answered, status;};
static_assert(sizeof(View) == 44);
struct ViewV3 {U32 size, open, spin, prize, seed, paid, price, runes, spins, answered, status, free, coupon;};
static_assert(sizeof(ViewV3) == 52);
struct State {
    bool rolled{}; U32 open{}, spin{}, prize{}, seed{}, paid{}, spins{}, answered{}, status{}, tries{}, free{}, coupon{}; int runes{-1};
    U32 runSpins{}; int freeDay{-1}; bool daily{};   // spins this expedition; the day whose free spin was used; this roll was it
    UP data{}, player{}; std::uint64_t grantAt{}, lastPoll{}, quietUntil{};
};
inline State state{};
inline SRWLOCK lock = SRWLOCK_INIT;
inline std::atomic<U32> request{0}, revealed{0}, coupons{0};
inline std::atomic<int> gamble{-1};    // 一掷千金: the shop 调律's percent off its own price (-1: not worn, the native rise)
inline std::atomic<int> day{-1};       // 一掷千金's free spin: the day now (-1: none)
inline std::atomic<U32> runSpins{0};   // State::runSpins for relic_sys (update thread writes, game thread reads)
// 一掷千金 : give the prize itself (player, slot, prize) -> 1 given, 0 not now (retried like the orb), -1 the orb (潜在能力, no route)
using DirectFn = int (*)(UP, U32, U32) noexcept;
inline std::atomic<DirectFn> direct{nullptr};
// RelicShop.inc: a 轮盘券 was used (game thread); Tick opens the panel once no spin is under way
inline void Coupon() noexcept {coupons.fetch_add(1);}
inline bool DailyFree(const State& s) noexcept {const int d = day.load(std::memory_order_relaxed); return d >= 0 && s.freeDay != d;}
// 一掷千金's n-th paid spin (n from 0; free and coupon spins do not count): 33,333 + 3,333 n, no cap of its own (RuneCap only
// keeps the number in range), less the cut
inline constexpr U32 kGambleBase = 33333u, kGambleStep = 3333u;
inline U32 GamblePrice(U32 spins, int cut) noexcept {
    const double raw = std::min(static_cast<double>(kGambleBase) + static_cast<double>(kGambleStep) * spins, static_cast<double>(lottery_policy::RuneCap));
    const double v = raw * (1.0 - std::clamp(cut, 0, 100) / 100.0);   // >= 0: + .5 rounds (no <cmath> here)
    return std::max(1u, static_cast<U32>(v + 0.5));
}
inline U32 PaidPrice(const State& s) noexcept {const int g = gamble.load(std::memory_order_relaxed); return g >= 0 ? GamblePrice(s.spins, g) : lottery_policy::Price(s.spins);}
inline U32 PriceNow(const State& s) noexcept {return s.free || DailyFree(s) ? 0u : PaidPrice(s);}

inline U32 Random() noexcept {
    U32 value = 0;
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&value), sizeof value, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        value = static_cast<U32>(GetTickCount64() * 2654435761ull) ^ GetCurrentThreadId();
    return value;
}
// Weighted pick for a draw in [0, total).
constexpr U32 Pick(U32 draw) noexcept {
    U32 total = 0; for (auto w : lottery_policy::Weights) total += w;
    draw %= total;
    for (U32 i = 0; i < lottery_policy::PrizeCount; ++i) {if (draw < lottery_policy::Weights[i]) return i; draw -= lottery_policy::Weights[i];}
    return lottery_policy::PrizeCount - 1;
}
inline int Runes(UP data) noexcept {return Read<int>(data + kRuneOffset, -1);}
// The balance must read back exactly lowered by the price.
inline bool Spend(UP data, U32 price, int& before, int& after) noexcept {
    before = Runes(data); after = before;
    if (before < 0 || static_cast<U32>(before) < price) return false;
    __try {*reinterpret_cast<volatile int*>(data + kRuneOffset) = before - static_cast<int>(price);}
    __except (EXCEPTION_EXECUTE_HANDLER) {Log("LOTTERY_RUNE_EXCEPTION|price=%u", price); return false;}
    after = Runes(data);
    return after == before - static_cast<int>(price);
}
// Also written directly so the refund is not counted as runes earned on the result screen.
inline bool Refund(UP data, U32 price) noexcept {
    __try {
        auto* balance = reinterpret_cast<volatile int*>(data + kRuneOffset);
        const long long next = static_cast<long long>(*balance) + price;
        *balance = static_cast<int>(std::min<long long>(next, lottery_policy::RuneCap));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
}
inline void Publish(const State& s) noexcept {AcquireSRWLockExclusive(&lock); state = s; ReleaseSRWLockExclusive(&lock); runSpins.store(s.runSpins, std::memory_order_relaxed);}

// The Roundtable Hold resets the price. Called each update before the reward gate, which can stay closed at the hub,
// and judged by the hub flag Abyss reads. The fixed-map read alone missed the hub: the price carried into
// the next expedition.
inline void Hub(std::uint64_t now) noexcept {
    static std::uint64_t last{};
    if (now - last < kHubPollMs) return;
    last = now;
    AcquireSRWLockShared(&lock);
    const U32 spins = state.rolled ? 0u : state.spins + state.free + state.coupon + state.runSpins + (state.freeDay >= 0 ? 1u : 0u);
    ReleaseSRWLockShared(&lock);
    if (!spins) return;
    const int flag = HubFlag();
    if (flag != 1 && ReadRewardMap() != kHubMap) return;
    AcquireSRWLockExclusive(&lock);
    if (!state.rolled) {state.spins = state.free = state.coupon = state.runSpins = 0; state.freeDay = -1; runSpins.store(0);}
    ReleaseSRWLockExclusive(&lock);
    Log("LOTTERY_PRICE_RESET|spins=%u|roundtable|flag7599=%d", spins, flag);
}

inline void Tick(UP data, UP player, U32 role, std::uint64_t now) noexcept {
    // The native stone/menu transaction stays authoritative, as for the Abyss orbs.
    if (stone.stage != StoneStage::Idle || stoneRequests.load()) return;
    AcquireSRWLockShared(&lock); State s = state; ReleaseSRWLockShared(&lock);
    if (!s.rolled && data != s.data) {s.data = data; s.spins = s.free = s.coupon = s.runSpins = 0; s.freeDay = -1; runSpins.store(0);}   // another character or session
    if (now - s.lastPoll >= kPollMs) {
        s.lastPoll = now;
        if (now >= s.quietUntil && Count(data, lottery_policy::TicketGoods) >= 1) {
            if (ChangeOne(data, lottery_policy::TicketGoods)) {
                if (!++s.open) s.open = 1;
                s.coupon = 0;   // a ticket's panel sells spins; a coupon's free spin not yet used stays the next one
                Log("LOTTERY_OPEN|open=%u|spins=%u|price=%u|runes=%d|slot=%u", s.open, s.spins, PriceNow(s), Runes(data), role);
            } else {s.quietUntil = now + kDebitQuietMs; Log("LOTTERY_TICKET_DEBIT_FAILED|retry_ms=%llu", static_cast<unsigned long long>(kDebitQuietMs));}
        }
    }
    if (!s.rolled && coupons.load()) {
        coupons.fetch_sub(1);
        if (!++s.open) s.open = 1;
        s.free = 1; s.coupon = 1; s.status = Idle;
        Log("LOTTERY_COUPON_OPEN|open=%u|spins=%u|slot=%u", s.open, s.spins, role);
    }
    if (!s.rolled) {
        const U32 ask = request.load();
        if (ask && ask != s.answered && (s.free || (DailyFree(s) && !s.coupon))) {   // 轮盘券 / 一掷千金's daily spin: no runes, the price stays
            s.answered = ask; s.daily = !s.free;
            if (s.daily) s.freeDay = day.load(); else s.free = 0;
            if (!++s.spin) s.spin = 1;
            s.prize = Pick(Random()); s.seed = Random(); s.paid = 0; ++s.runSpins;
            s.rolled = true; s.tries = 0; s.player = player; s.data = data; s.grantAt = now + kRevealMs; s.status = Spinning;
            Log("LOTTERY_ROLLED|spin=%u|prize=%u|lot=%u|seed=%08x|paid=0|free=1|daily=%u|spins=%u|slot=%u", s.spin, s.prize, lottery_policy::Lot(s.prize), s.seed, s.daily ? 1u : 0u, s.spins, role);
        } else if (ask && ask != s.answered && s.coupon) {   // a coupon's panel: that one spin only
            s.answered = ask; s.status = Spent;
            Log("LOTTERY_COUPON_SPENT|ask=%u", ask);
        } else if (ask && ask != s.answered) {
            s.answered = ask;
            const U32 price = PaidPrice(s);
            const int have = Runes(data);
            int before = -1, after = -1;
            if (have < 0 || static_cast<U32>(have) < price) {s.status = NoRunes; Log("LOTTERY_NO_RUNES|ask=%u|price=%u|runes=%d", ask, price, have);}
            else if (!Spend(data, price, before, after)) {s.status = Failed; Log("LOTTERY_RUNES_UNVERIFIED|ask=%u|price=%u|before=%d|after=%d|no_spin", ask, price, before, after);}
            else {
                if (!++s.spin) s.spin = 1;
                s.prize = Pick(Random()); s.seed = Random(); s.paid = price; ++s.spins; ++s.runSpins; s.daily = false;
                s.rolled = true; s.tries = 0; s.player = player; s.data = data; s.grantAt = now + kRevealMs; s.status = Spinning;
                Log("LOTTERY_ROLLED|spin=%u|prize=%u|lot=%u|seed=%08x|paid=%u|runes=%d->%d|spins=%u|slot=%u",
                    s.spin, s.prize, lottery_policy::Lot(s.prize), s.seed, price, before, after, s.spins, role);
            }
        }
        s.runes = Runes(data);
        Publish(s); return;
    }
    if (s.data != data || s.player != player) {
        const bool back = s.data == data && Refund(data, s.paid);
        if (back && !s.paid) {if (s.daily) s.freeDay = -1; else s.free = 1;}
        if (back && s.runSpins) --s.runSpins;
        s.rolled = false; s.status = back ? Refunded : Failed;
        Log("LOTTERY_WORLD_CHANGED|spin=%u|no_orb|runes_returned=%u", s.spin, back ? 1u : 0u);
        s.runes = Runes(data); Publish(s); return;
    }
    // Abyss reports the reveal; a retry waits for its own deadline.
    if (now < s.grantAt && (s.tries || revealed.load() != s.spin)) {s.runes = Runes(data); Publish(s); return;}
    U32 created = 0;
    const DirectFn give = direct.load(std::memory_order_acquire);
    const int given = give ? give(player, role, s.prize) : -1;   // 一掷千金: the prize itself, no orb
    const bool complete = given > 0 || (given < 0 && NativeChoiceReward(player, lottery_policy::Lot(s.prize), role, created));
    if (!complete && !created) {
        if (++s.tries < kTries) {s.grantAt = now + kRetryMs; Log("LOTTERY_ORB_RETRY|spin=%u|try=%u|direct=%d", s.spin, s.tries, given);}
        else {
            const bool back = Refund(data, s.paid);
            if (back && !s.paid) {if (s.daily) s.freeDay = -1; else s.free = 1;}
            if (back && s.runSpins) --s.runSpins;
            s.rolled = false; s.status = back ? Refunded : Failed;
            Log("LOTTERY_ORB_FAILED|spin=%u|runes_returned=%u|paid=%u", s.spin, back ? 1u : 0u, s.paid);
        }
    } else {
        s.rolled = false; s.status = Granted;
        Log("LOTTERY_ORB|spin=%u|prize=%u|lot=%u|created=%u|complete=%u|by_reveal=%u|direct=%d", s.spin, s.prize, lottery_policy::Lot(s.prize),
            created, complete ? 1u : 0u, revealed.load() == s.spin ? 1u : 0u, given);
    }
    s.runes = Runes(data); Publish(s);
}
} // namespace lottery

// Abyss polls every frame: a new `open` opens the panel, a new `spin` starts the wheel.
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_LotteryPollV2(lottery::View* out) noexcept {
    if (!out || out->size != sizeof(lottery::View) || !PollShared(lottery::lock)) return 0;
    const lottery::State s = lottery::state; ReleaseSRWLockShared(&lottery::lock);
    *out = {sizeof(lottery::View), s.open, s.spin, s.prize, s.seed, s.paid, lottery::PriceNow(s),
            s.runes < 0 ? 0u : static_cast<U32>(s.runes), s.spins, s.answered, s.status};
    return 2;
}
// V3: V2 plus the coupon's free spin.
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_LotteryPollV3(lottery::ViewV3* out) noexcept {
    if (!out || out->size != sizeof(lottery::ViewV3) || !PollShared(lottery::lock)) return 0;
    const lottery::State s = lottery::state; ReleaseSRWLockShared(&lottery::lock);
    *out = {sizeof(lottery::ViewV3), s.open, s.spin, s.prize, s.seed, s.paid, lottery::PriceNow(s),
            s.runes < 0 ? 0u : static_cast<U32>(s.runes), s.spins, s.answered, s.status, s.free || (lottery::DailyFree(s) && !s.coupon) ? 1u : 0u, s.coupon};
    return 3;
}
// 转动: a fresh id per press; Core answers it once (spin, or NoRunes / Failed).
extern "C" __declspec(dllexport) void __cdecl EldenNR_LotteryRequestV2(U32 id) noexcept {if (id) lottery::request.store(id);}
// The wheel showed spin `spin`'s prize: hand the orb out now.
extern "C" __declspec(dllexport) void __cdecl EldenNR_LotteryRevealV2(U32 spin) noexcept {lottery::revealed.store(spin);}
// 一掷千金 is worn: gear and items come without the orb, a 潜在能力 with it (Abyss's panel words each prize).
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_LotteryDirectV1() noexcept {return lottery::direct.load(std::memory_order_acquire) ? 1u : 0u;}

#ifdef NATIVE_SELFTEST
namespace lottery {
inline int Fixtures() noexcept {
    unsigned checks = 0; U32 total = 0; for (auto w : lottery_policy::Weights) total += w;
    if (total != 100) return 1; ++checks;
    std::array<U32, lottery_policy::PrizeCount> hits{};
    for (U32 d = 0; d < 100000; ++d) ++hits[Pick(d * 2654435761u)];
    for (U32 i = 0; i < lottery_policy::PrizeCount; ++i) {
        const double share = hits[i] / 100000.0, want = lottery_policy::Weights[i] / 100.0;
        if (share < want - 0.01 || share > want + 0.01) return 2; ++checks;
        if (!lottery_policy::Allowed(lottery_policy::Lot(i)) || lottery_policy::Allowed(lottery_policy::Lot(i) + 1)) return 3; checks += 2;
    }
    if (lottery_policy::Allowed(lottery_policy::LotBase - lottery_policy::LotStep) || lottery_policy::Allowed(lottery_policy::Lot(lottery_policy::PrizeCount))) return 4;
    if (Pick(0) != 0 || Pick(19) != 0 || Pick(20) != 1 || Pick(99) != 7 || Pick(100) != 0) return 5; checks += 6;
    using lottery_policy::Price;
    if (Price(0) != 33333u || Price(1) != 66666u || Price(2) != 99999u || Price(29999) != 999990000u || Price(30000) != 999999999u || Price(0xffffffffu) != 999999999u) return 6;
    checks += 6;
    View v{}; if (EldenNR_LotteryPollV2(&v) != 0) return 7;   // wrong size is refused
    v.size = sizeof(View); if (EldenNR_LotteryPollV2(&v) != 2 || v.open || v.spin || v.price != 33333u || v.status != Idle) return 8; checks += 2;
    EldenNR_LotteryRequestV2(0); if (request.load() != 0) return 9; ++checks;
    ViewV3 v3{}; if (EldenNR_LotteryPollV3(&v3) != 0) return 10;
    v3.size = sizeof(ViewV3); if (EldenNR_LotteryPollV3(&v3) != 3 || v3.free || v3.coupon || v3.price != 33333u) return 11; checks += 2;
    {State c{}; c.free = 1; c.spins = 2; if (PriceNow(c) != 0u) return 12; c.free = 0; if (PriceNow(c) != 99999u) return 13; checks += 2;}
    {State c{}; c.spins = 5; gamble = 20; day = 2; if (PriceNow(c) != 0u) return 14; c.freeDay = 2; if (PriceNow(c) != 39998u) return 15;
     day = -1; c.freeDay = -1; if (PriceNow(c) != 39998u) return 16; gamble = -1; if (PriceNow(c) != 199998u) return 17; checks += 4;}
    // 一掷千金: +3,333 a paid spin from 33,333, no cap, then the shop 调律
    if (GamblePrice(0, 0) != 33333u || GamblePrice(1, 0) != 36666u || GamblePrice(10, 0) != 66663u || GamblePrice(11, 0) != 69996u ||
        GamblePrice(500, 0) != 1699833u || GamblePrice(0, 25) != 25000u || GamblePrice(10, 25) != 49997u || GamblePrice(99, 25) != 272475u ||
        GamblePrice(3, 100) != 1u || GamblePrice(0, -5) != 33333u || GamblePrice(0xffffffffu, 0) != lottery_policy::RuneCap) return 18;
    checks += 11;
    printf("LOTTERY_POLICY_PASS|v2|checks=%u|weights=100|prizes=8|lots=%u..%u|price=33333*(n+1)|draws=100000|NOT_GAMEPLAY\n", checks,
           lottery_policy::Lot(0), lottery_policy::Lot(lottery_policy::PrizeCount - 1));
    return 0;
}
} // namespace lottery
#endif
