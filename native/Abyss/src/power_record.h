#pragma once
// 战绩：从 Core 的记录取潜在能力。只有 Abyss 的渲染线程轮询，和「记录」页是否打开无关。
// 序号与遗物查看一致，0 是本机。没有记录的队友也占一格，消费者须读完 1..5。
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include "abyss_record_api.h"
#include "relic_api.h"
#include "training_ui.h"
#include "training_catalog.generated.h"
#include "curse_record.h"  // Str: the same JSON escaping as the run's curses
#include "favor_text.h"

namespace power_record {
namespace R = abyss_record_abi;
inline std::string Build(const R::View& view) {
    if (view.rows > R::kRows || view.names > R::kNames) return {};
    std::string out;
    for (std::uint32_t i = 0; i < view.rows; ++i) {  // oldest first, including separate grants of the same goods
        const auto& r = view.row[i];
        const auto category = r.item >> 28;
        const bool favor = category == R::kFavorCategory;
        if (r.kind != R::KindPower || r.lost || (!favor && category != 4) || !r.count) continue;
        const auto id = r.item & 0x0fffffffU;
        const char* name = nullptr;
        const char* info = nullptr;
        if (favor) {
            if (const auto* f = favor_text::Find(id)) { name = f->name; info = f->info; }
        } else {
            for (const auto& a : training_cat::kAbilities) if (a.goods == id) {
                name = a.name;
                info = training::AbilityInfo(id, name);
                break;
            }
        }
        if (!name) {
            if (r.name >= view.names) continue;
            name = view.name[r.name];
            if (!*name || !std::memchr(name, 0, R::kNameBytes)) continue;
        }
        out += out.empty() ? "{\"v\":1,\"list\":[" : ",";
        out += favor ? "{\"k\":1,\"id\":" : "{\"id\":";
        out += std::to_string(id) + ",\"n\":";
        curse_record::Str(out, name);
        if (info && *info) { out += ",\"e\":"; curse_record::Str(out, info); }
        out += ",\"r\":" + std::to_string(r.tier <= 3 ? r.tier : 0) +
               ",\"d\":" + std::to_string(r.day <= 2 ? r.day : 0) +
               ",\"t\":" + std::to_string(r.sec) + ",\"c\":" + std::to_string(r.count);
        if (r.from >= R::FromPick && r.from <= R::FromOther) out += ",\"s\":" + std::to_string(r.from);  // none = an older Core
        out += '}';
    }
    if (!out.empty()) out += "]}";
    return out;
}

inline constexpr std::uint32_t kSlots = 6;
struct Slot { std::uint64_t steam = 0; std::uint32_t token = 0; std::string json; };
struct Cache { SRWLOCK lock = SRWLOCK_INIT; Slot slots[kSlots]; };
inline Cache& Kept() { static Cache c; return c; }

inline void Refresh(bool hub, R::Poll poll, relic_api::Peers peers, R::PeerPoll peerPoll) {
    auto& c = Kept();
    relic_api::Peer list[kSlots - 1]{};
    const auto n = peers && peerPoll ? std::min(peers(list, kSlots - 1), kSlots - 1) : 0;
    static R::View view;  // only this thread writes; Core fills it on a token change
    Slot next[kSlots];
    bool update[kSlots]{};
    for (std::uint32_t i = 0; i < kSlots; ++i) {
        auto& s = next[i];
        const auto& old = c.slots[i];  // sole writer, readers only copy
        if (i && i <= n) s.steam = list[i - 1].steam;
        const auto known = old.steam == s.steam ? old.token : 0;
        if (!i && poll) s.token = poll(&view, known);
        if (i && s.steam) {
            s.token = peerPoll(s.steam, &view, known);
            if (s.token == 1) s.token = 0;
        }
        // Core retains the last run in the hub. Remember its token, but do not publish it again on departure.
        if (old.steam == s.steam && old.token == s.token && (!hub || old.json.empty())) continue;
        update[i] = true;
        if (!hub && s.token && s.token != known) s.json = Build(view);
    }
    AcquireSRWLockExclusive(&c.lock);
    for (std::uint32_t i = 0; i < kSlots; ++i) if (update[i]) std::swap(c.slots[i], next[i]);
    ReleaseSRWLockExclusive(&c.lock);
}
inline void Tick(bool hub) noexcept {
    static ULONGLONG next = 0;
    static bool lastHub = false;
    const ULONGLONG now = GetTickCount64();
    if (hub == lastHub && now < next) return;
    lastHub = hub;
    next = now + 500;
    const auto core = GetModuleHandleW(L"NightreignRoguelikeCore.dll");
    try {
        Refresh(hub, core ? reinterpret_cast<R::Poll>(GetProcAddress(core, R::PollName)) : nullptr,
                core ? reinterpret_cast<relic_api::Peers>(GetProcAddress(core, relic_api::PeersName)) : nullptr,
                core ? reinterpret_cast<R::PeerPoll>(GetProcAddress(core, R::PeerPollName)) : nullptr);
    } catch (...) {}
}
}  // namespace power_record

// Size includes NUL. Zero for no list; a short buffer stays untouched. steam and JSON come from one snapshot.
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_PowerRecordV1(
    std::uint32_t index, std::uint64_t* steam, char* out, std::uint32_t cap) noexcept {
    if (steam) *steam = 0;
    if (index >= power_record::kSlots) return 0;
    auto& c = power_record::Kept();
    AcquireSRWLockShared(&c.lock);
    const auto& s = c.slots[index];
    const auto need = s.json.empty() ? 0u : std::uint32_t(s.json.size() + 1);
    if (need && steam) *steam = s.steam;
    if (need && out && cap >= need) std::memcpy(out, s.json.c_str(), need);
    ReleaseSRWLockShared(&c.lock);
    return need;
}
