#pragma once
// 兽背庇护：每名乘客 +10 秒；乘客受到伤害不再掉落；分摊乘客 95% 的伤害；黑夜雨伤害 -90%。这里只有规则，和 BeastRide.h 一样。
// The rider's machine puts the guard row on its own player (every hit at 5%, the night rain at 10%, nothing staggers it) and adds up
// what the hits still took; nineteen times that is the beast's part, less what the beast's own effects keep off it (Through). It sends the running total of the ride, never a single hit, so a
// lost packet costs nothing. The beast's owner takes the difference off its own health.
#include "BeastRide.h"
#include <bit>
namespace beast_ride::shelter {
inline constexpr U32 Part = 19;                        // the guard row (1264119) leaves the rider 1/20: change both together
inline constexpr int PerRiderS = 10, ToughS = 10;
inline constexpr Ms GuardMs = 1500, SendMs = 100, LateMs = 1500;      // the guard row lasts 3 s
#pragma pack(push, 1)
// From a rider: beast + serial of its ride + everything the beast has taken for it so far. From a beast's owner (offers = 1): whether its back
// shelters, how many sat on it at one time so far in this change, and in total what is left of its gauge, in hundredths of a percent.
struct Burden { Id beast; U32 serial, total; U8 offers, back, most, pad; };
#pragma pack(pop)
static_assert(sizeof(Burden) == 20);
inline bool Valid(const Burden& b) noexcept { return b.beast && b.offers < 2 && (b.offers ? !b.serial && b.total <= 10000 && b.back < 2 && b.most <= Seats : b.serial && !b.back && !b.most); }

struct Tally {                                         // the rider's side
    Id beast{}; U32 serial{}, total{}, sent{}; Ms at{}, over{};
    void Ride(bool on, U32 ride, Ms now) noexcept { if (on && ride == serial) over = 0; else if (!over) over = now; }   // told on for LateMs after getting off: the last hit may be a moment old
    void Add(U32 lost, Id on, U32 ride) noexcept { if (ride != serial) { serial = ride; total = sent = 0; over = 0; } if (on) beast = on; total += (lost > 1000000u ? 1000000u : lost) * Part; }
    bool Due(Ms now) const noexcept { return serial && beast && total && !(over && now - over > LateMs) && now - at >= (total != sent ? SendMs : BeatMs); }
    Burden Message(Ms now) noexcept { sent = total; at = now; return {beast, serial, total, 0, 0, 0, 0}; }
};
struct Ledger {                                        // the beast owner's side
    struct Line { Id who{}; U32 serial{}, seen{}; } line[6]{};   // by rider and ride, not by seat: a share that comes in after the rider got off counts, a seat asked for twice does not count it again
    void Seat(const Owner& own) noexcept {                // whoever has a seat now
        for (int i = 0; i < Seats; ++i) {
            if (!own.rider[i]) continue; Line* at{}; for (auto& l : line) if (l.who == own.rider[i]) { at = &l; break; } else if (!l.who && !at) at = &l;
            if (at && (at->who != own.rider[i] || Newer(own.serial[i], at->serial))) *at = {own.rider[i], own.serial[i], 0};
        }
    }
    U32 Take(Id from, const Burden& b) noexcept {         // what this message adds
        if (b.offers) return 0;
        for (auto& l : line) if (l.who == from && l.serial == b.serial) { if (!Newer(b.total, l.seen)) return 0; const U32 more = b.total - l.seen; l.seen = b.total; return more; }
        return 0;
    }
};
inline U32 Through(U32 taken, float passes) noexcept { if (!(passes >= 0 && passes < 1)) return taken; const U32 v = U32(double(taken) * passes + .5); return taken && !v ? 1u : v; }   // never more than came
inline U32 After(U32 hp, U32 taken) noexcept { return hp <= 1 ? hp : taken >= hp ? 1u : hp - taken; }   // the beast falls the native way: 1 HP ends the change

// The change lasts as long as the ult gauge: a907_670010 takes .3% every sixth of a second. The extra time is given by handing back a
// part of every step, so the gauge runs down evenly and is empty when the longer time is up.
struct Extra {
    static constexpr float PerS = 1.8f, Step = .3f, StepMost = 1.3f;
    int most{}; float left{}, was{-1}; bool tough{};
    bool Tough() noexcept { if (tough) return false; tough = true; left += float(ToughS); return true; }   // 坚韧兽躯, once a change
    bool Riders(int n) noexcept { if (n <= most) return false; left += float((n - most) * PerRiderS); most = n; return true; }   // the most at one time; getting off and on again adds nothing
    float Tick(float gauge) noexcept {                 // percent now -> percent it should be
        float d = was - gauge; if (gauge <= 0 && was > 0 && was < Step) d = Step;   // cut off at empty: it was a whole step all the same
        if (left > 0 && was > 0 && d > 0 && d <= StepMost) {
            const float f = left / (left + was / PerS), back = d * f; left -= back / PerS; if (left < 0) left = 0;
            gauge = was - d + back; if (gauge < .01f) gauge = left = 0;
        }
        return was = gauge;
    }
};
}   // namespace beast_ride::shelter
