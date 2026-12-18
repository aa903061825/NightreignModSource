// AbyssPreview only: scripted teammates (and a scripted host) for the 永夜 party room. No Steam, no network.
#pragma once
#include <algorithm>
#include <random>
#include <vector>
#include "overlay_core.h"
#include "party_name_raster.h"

struct PreviewPartySim {
    abyss_party::View view;
    bool guest = false, scriptSelf = false;
    bool hostOpen = true;   // the scripted host has its 永夜 screen up (the invitation follows it)
    bool chosen = false;    // --party-chosen: the host already confirmed 永夜 (screen closed, no answers)
    float t = 0;

    void Init(OverlayCore& core, ID3D12Device* dev, ID3D12CommandQueue* queue, bool guestMode, int members, bool scriptOwn) {
        guest = guestMode; scriptSelf = scriptOwn; core_ = &core;
        struct Seat { const char* name; const char* avatar; };
        static const Seat hostSeats[] = {{"夜行者", "AVATAR_1"}, {"阿猫", "AVATAR_2"}, {"Kirito", "AVATAR_3"},
                                         {"今天不想加班", nullptr}, {"铁锅炖大鹅", "AVATAR_5"}, {"R.", "AVATAR_6"}};
        static const Seat guestSeats[] = {{"铁锅炖大鹅", "AVATAR_5"}, {"夜行者", "AVATAR_1"}, {"阿猫", "AVATAR_2"},
                                          {"Kirito", "AVATAR_3"}, {"今天不想加班", nullptr}, {"R.", "AVATAR_6"}};
        const Seat* seats = guest ? guestSeats : hostSeats;
        view = {}; view.active = true; view.count = std::clamp(members, 2, abyss_party::kMaxMembers);
        for (int i = 0; i < view.count; ++i) {
            auto& m = view.members[i];
            m.id = 76561198000000000ull + 1000 * (i + 1);
            m.name = seats[i].name;
            m.avatar = seats[i].avatar ? core.sprites.Get(seats[i].avatar).tex : ImTextureID{};
            m.host = i == 0; m.self = guest ? i == 1 : i == 0;
            m.focus = guest && i == 0 ? 0 : -1;
            party_raster::Image strip;   // the same path the game uses for Steam names
            char key[32]; sprintf_s(key, "PARTY_NAME_%d", i);
            if (party_raster::Render(m.name, 44, true, strip) &&
                (core.sprites.Get(key) || core.sprites.AddRgba(key, UINT(strip.w), UINT(strip.h), strip.rgba.data(), dev, queue, core.heap))) {
                m.nameTex = core.sprites.Get(key).tex; m.nameW = float(strip.w); m.nameH = float(strip.h); m.nameEm = float(strip.em);
            }
        }
        abyss::Layers preset{};
        preset[0] = 12; preset[1] = 6; preset[2] = 8; preset[3] = 4; preset[4] = 2; preset[6] = 1;
        preset[8] = -2; preset[10] = 1; preset[12] = -1;
        core.ui.layers = preset; hostLayers_ = preset;
        core.ui.client = guest; core.ui.partyChosen = guest && chosen;
        core.ui.memberReady = guest && chosen; core.ui.onMemberReady = [this] { core_->ui.memberReady = false; };   // the game takes the ready
        core.ui.party = &view;
        core.ui.onSuggest = [this](int option, int target, uint64_t seconded) { Suggest(Self(), option, target, seconded); };
        core.ui.onPoke = [this] { ++view.members[Self()].pokes; };
        core.ui.onVerdict = [this](uint64_t id, uint32_t serial, bool accept) {
            for (int i = 0; i < view.count; ++i) {
                auto& m = view.members[i];
                if (m.id == id && m.serial == serial) {
                    m.verdict = accept ? abyss_party::Verdict::Accepted : abyss_party::Verdict::Rejected;
                    if (!accept && rng_() % 2 == 0) Later(1.2f + Frac() * 1.5f, [this, i, o = m.option, tg = m.target] { Suggest(i, o, tg, 0); });  // 不服
                }
            }
        };
        if (guest) GuestScript(); else HostScript();
    }
    // --party-invite: the host opens its screen a moment in; closes it at 30 s and opens it again at 36 s
    // (within 45 s of the card: the badge nudges back); closes at 74 s and opens at 80 s (a new card).
    void InviteScript() {
        hostOpen = false;
        if (chosen) { At(1.2f, [this](UiInput&) { hostOpen = true; }); return; }   // confirmed: the badge stays
        for (float at : {1.2f, 36.f, 80.f}) At(at, [this](UiInput&) { hostOpen = true; });
        At(30.f, [this](UiInput&) { hostOpen = false; });
        At(74.f, [this](UiInput&) { hostOpen = false; });
    }

    // Before BuildFrame. `in` is the frame's input; scripted host presses are injected into it.
    void Tick(float dt, UiInput& in) {
        t += dt;
        if (!guest) view.members[0].focus = core_->ui.FocusIndex();   // the host is you: your own row
        for (size_t k = 0; k < events_.size();) {
            if (events_[k].at <= t) { auto fn = std::move(events_[k].fn); events_.erase(events_.begin() + k); fn(in); }
            else ++k;
        }
        if (t >= nextRandom_) { Random(); nextRandom_ = t + 2.4f + Frac() * 3.f; }
        if (guest) {
            core_->ui.layers = hostLayers_;
            if (!hostOpen || chosen) view.members[0].focus = -1;   // as the game reads a closed host screen
            else if (t >= nextHostMove_) { HostWander(); nextHostMove_ = t + 1.1f + Frac() * 1.4f; }
            for (int i = 0; i < view.count; ++i) {   // the scripted host answers every new suggestion once
                auto& m = view.members[i];
                if (!chosen && m.Pending() && m.serial != answered_[i]) {
                    answered_[i] = m.serial;
                    const uint32_t serial = m.serial; const int option = m.option;
                    const float wait = 2.4f + Frac() * 2.f; const bool yes = Frac() < .6f;
                    Later(wait - .9f, [this, option](UiInput&) { view.members[0].focus = option; });
                    Later(wait, [this, i, serial, yes](UiInput&) { Answer(i, serial, yes); });
                }
            }
        }
    }

private:
    struct Event { float at; std::function<void(UiInput&)> fn; };
    OverlayCore* core_ = nullptr;
    std::vector<Event> events_;
    std::mt19937 rng_{20261020};
    uint32_t serial_ = 1;
    float nextRandom_ = 7.f, nextHostMove_ = 4.5f;
    abyss::Layers hostLayers_{};
    uint32_t answered_[abyss_party::kMaxMembers]{};

    float Frac() { return float(rng_() % 10000) / 10000.f; }
    int Self() const { for (int i = 0; i < view.count; ++i) if (view.members[i].self) return i; return 0; }
    const abyss::Layers& Current() const { return guest ? hostLayers_ : core_->ui.layers; }
    void At(float when, std::function<void(UiInput&)> fn) { events_.push_back({when, std::move(fn)}); }
    void Later(float after, std::function<void(UiInput&)> fn) { At(t + after, std::move(fn)); }
    void Later(float after, std::function<void()> fn) { At(t + after, [fn = std::move(fn)](UiInput&) { fn(); }); }

    void Suggest(int i, int option, int target, uint64_t seconded) {
        auto& m = view.members[i];
        if (option < 0) { m.option = -1; m.serial = 0; m.verdict = {}; return; }
        target = std::clamp(target, abyss::MinLayer(option), abyss::MaxLayer(option));
        if (target == Current()[option]) { m.option = -1; m.serial = 0; m.verdict = {}; return; }
        if (!(m.Pending() && m.option == option)) m.quip = uint8_t(rng_() & 0xff);
        m.option = option; m.target = target; m.seconded = seconded; m.serial = ++serial_; m.verdict = {};
    }
    void Poke(int i, int times) { for (int k = 0; k < times; ++k) Later(.22f * k, [this, i] { ++view.members[i].pokes; }); }
    void Answer(int i, uint32_t serial, bool yes) {
        auto& m = view.members[i];
        if (m.serial != serial || !m.Pending()) return;
        m.verdict = yes ? abyss_party::Verdict::Accepted : abyss_party::Verdict::Rejected;
        if (yes) hostLayers_[m.option] = int8_t(m.target);
    }
    int Bot() { // a teammate that is neither me nor the host
        std::vector<int> bots; for (int i = 0; i < view.count; ++i) if (!view.members[i].self && !view.members[i].host) bots.push_back(i);
        return bots.empty() ? -1 : bots[rng_() % bots.size()];
    }
    int Row() {   // mostly the tab the player is looking at
        const int f = core_->ui.FocusIndex();
        const auto cat = f >= 0 && f < int(abyss::kOptionCount) ? abyss::kOptions[f].category : abyss::Category::Enemy;
        std::vector<int> rows; for (int i = 0; i < int(abyss::kOptionCount); ++i) if (abyss::kOptions[i].category == cat || Frac() < .1f) rows.push_back(i);
        if (f >= 0 && f < int(abyss::kOptionCount) && Frac() < .35f) return f;
        return rows[rng_() % rows.size()];
    }
    void Random() {
        const int b = Bot(); if (b < 0) return;
        const float r = Frac();
        if (r < .5f) {
            const int row = Row(); const int cur = Current()[row];
            const auto& o = abyss::kOptions[row];
            int target = (o.cap == 1 && o.boostCap == 0) ? !cur : cur + int(1 + rng_() % 3) * (Frac() < .55f ? 1 : -1);
            if (Frac() < .12f) target = Frac() < .5f ? abyss::MaxLayer(row) : abyss::MinLayer(row);
            Suggest(b, row, target, 0);
        } else if (r < .7f) {   // 附议 someone
            for (int i = 0; i < view.count; ++i) {
                const auto& m = view.members[i];
                if (i != b && m.Pending()) { Suggest(b, m.option, m.target, m.seconded ? m.seconded : m.id); return; }
            }
            Poke(b, 1);
        } else if (r < .88f) Poke(b, 1 + int(rng_() % 5));
        else Suggest(b, -1, 0, 0);
    }
    void HostWander() {   // the scripted host browses and sometimes changes a value
        auto& h = view.members[0];
        if (Frac() < .12f) { h.focus = int(abyss::kOptionCount); return; }
        int row = h.focus >= 0 && h.focus < int(abyss::kOptionCount) ? h.focus : 0;
        const auto cat = abyss::kOptions[row].category;
        std::vector<int> same; for (int i = 0; i < int(abyss::kOptionCount); ++i) if (abyss::kOptions[i].category == cat) same.push_back(i);
        const int pos = int(std::find(same.begin(), same.end(), row) - same.begin());
        row = same[std::clamp(pos + (Frac() < .5f ? 1 : -1), 0, int(same.size()) - 1)];
        if (Frac() < .1f) row = int(rng_() % abyss::kOptionCount);
        h.focus = row;
        if (Frac() < .35f) {
            const auto& o = abyss::kOptions[row];
            const int next = (o.cap == 1 && o.boostCap == 0) ? !hostLayers_[row] : hostLayers_[row] + (Frac() < .6f ? 1 : -1);
            hostLayers_[row] = int8_t(std::clamp(next, abyss::MinLayer(row), abyss::MaxLayer(row)));
        }
    }
    void HostScript() {
        const auto L = core_->ui.layers;
        At(.5f, [this, L](UiInput&) { Suggest(1, 0, L[0] + 3, 0); view.members[1].quip = 0; });
        At(.9f, [this](UiInput&) { Suggest(2, 7, 1, 0); view.members[2].quip = 1; });
        if (view.count > 3) At(1.3f, [this, L](UiInput&) { Suggest(3, 0, L[0] - 2, 0); view.members[3].quip = 2; });
        if (view.count > 4) At(1.7f, [this](UiInput&) { Suggest(4, view.members[1].option, view.members[1].target, view.members[1].id); view.members[4].quip = 1; });
        if (view.count > 2) At(5.6f, [this](UiInput&) { Suggest(2, -1, 0, 0); });   // 撤回
        if (view.count > 3) { At(2.1f, [this](UiInput&) { ++view.members[3].pokes; }); At(2.3f, [this](UiInput&) { ++view.members[3].pokes; }); At(2.5f, [this](UiInput&) { ++view.members[3].pokes; }); }
    }
    void GuestScript() {
        const auto L = hostLayers_;
        auto& h = view.members[0];
        At(.3f, [&h](UiInput&) { h.focus = 0; });
        At(.8f, [this](UiInput&) { hostLayers_[0] = int8_t(hostLayers_[0] + 1); });
        At(1.f, [this](UiInput&) { hostLayers_[0] = int8_t(hostLayers_[0] + 1); });
        if (view.count > 2) At(1.2f, [this, L](UiInput&) { Suggest(2, 4, L[4] + 2, 0); view.members[2].quip = 3; answered_[2] = view.members[2].serial; });
        if (scriptSelf) At(1.5f, [this, L](UiInput&) { Suggest(1, 1, L[1] + 2, 0); view.members[1].quip = 4; answered_[1] = view.members[1].serial; });
        At(1.9f, [&h](UiInput&) { h.focus = 4; });
        if (view.count > 2) At(2.6f, [this](UiInput&) { Answer(2, view.members[2].serial, false); });
        if (view.count > 3) { At(2.2f, [this](UiInput&) { ++view.members[3].pokes; }); At(2.4f, [this](UiInput&) { ++view.members[3].pokes; }); }
        At(3.f, [&h](UiInput&) { h.focus = 1; });
        if (view.count > 2) At(4.6f, [this, L](UiInput&) { Suggest(2, 4, L[4] + 2, 0); });   // 不服, same row again
        if (scriptSelf) At(3.6f, [this](UiInput&) { Answer(1, view.members[1].serial, true); });
    }
};
