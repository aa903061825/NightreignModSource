// AbyssPreview only: scripted LAN players for the 邀请队友 list (--lan-host) and the invitation card
// (--lan-guest). No Steam, no network; the answers come from a script.
#pragma once
#include <algorithm>
#include <functional>
#include <vector>
#include "overlay_core.h"
#include "party_name_raster.h"

struct PreviewLanSim {
    abyss_lan::View view;
    bool host = true, failFirst = false;
    float t = 0;

    void Init(OverlayCore& core, ID3D12Device* dev, ID3D12CommandQueue* queue, bool hostMode, bool fail) {
        host = hostMode; failFirst = fail; core_ = &core;
        struct Seat { const char* name; const char* avatar; };
        static const Seat seats[] = {{"铁锅炖大鹅", "AVATAR_5"}, {"夜行者", "AVATAR_1"}, {"阿猫", "AVATAR_2"}, {"今天不想加班", nullptr}};
        for (int i = 0; i < 4; ++i) {
            auto& m = who_[i]; m = {};
            m.id = 76561198000000000ull + 1000 * (i + 1);
            m.name = seats[i].name;
            m.avatar = seats[i].avatar ? core.sprites.Get(seats[i].avatar).tex : ImTextureID{};
            party_raster::Image strip;   // the same path the game uses for Steam names
            char key[32]; sprintf_s(key, "LAN_NAME_%d", i);
            if (party_raster::Render(m.name, 44, true, strip) &&
                (core.sprites.Get(key) || core.sprites.AddRgba(key, UINT(strip.w), UINT(strip.h), strip.rgba.data(), dev, queue, core.heap))) {
                m.nameTex = core.sprites.Get(key).tex; m.nameW = float(strip.w); m.nameH = float(strip.h); m.nameEm = float(strip.em);
            }
        }
        view = {};
        if (host) {
            auto& p = view.panel; p.lan = p.ready = true; p.roomCount = 2; p.count = 4;
            for (int i = 0; i < 4; ++i) { p.peers[i].who = who_[i]; p.peers[i].state = i == 0 ? abyss_lan::PeerState::InRoom : abyss_lan::PeerState::Online; }
        } else {
            view.panel.lan = true;
            At(1.2f, [this] { Invite(); });
        }
    }
    // Screenshots: the host presses invite on these rows at these seconds.
    void AutoInvite(int row, float at) { At(at, [this, row] { Asked(who_[row].id); }); }

    void Tick(float dt) {
        t += dt;
        for (size_t k = 0; k < events_.size();) {
            if (events_[k].at <= t) { auto fn = std::move(events_[k].fn); events_.erase(events_.begin() + k); fn(); }
            else ++k;
        }
        for (int i = 0; i < view.panel.count; ++i) {
            auto& peer = view.panel.peers[i];
            if (peer.state == abyss_lan::PeerState::Inviting && (peer.left -= dt) <= 0) peer.state = abyss_lan::PeerState::NoAnswer;
        }
        auto& c = view.card;
        if ((c.stage == abyss_lan::CardStage::Invited || c.stage == abyss_lan::CardStage::Failed) && (c.left -= dt) <= 0) c = {};
    }
    // The UI asked to invite `id` (host) or accepted the card (guest).
    void Asked(std::uint64_t id) {
        auto* peer = Find(id); if (!peer) return;
        peer->state = abyss_lan::PeerState::Inviting; peer->left = 90;
        const int row = int(peer - view.panel.peers.data());
        if (row == 1) {   // 夜行者 accepts, the game moves them over
            Later(3.5f, [this, id] { if (auto* p = Find(id); p && p->state == abyss_lan::PeerState::Inviting) p->state = abyss_lan::PeerState::Joining; });
            Later(8.f, [this, id] { if (auto* p = Find(id); p && p->state == abyss_lan::PeerState::Joining) { p->state = abyss_lan::PeerState::InRoom; ++view.panel.roomCount; } });
        } else if (row == 2) {   // 阿猫 lets it pass
            Later(5.f, [this, id] { if (auto* p = Find(id); p && p->state == abyss_lan::PeerState::Inviting) p->state = abyss_lan::PeerState::Declined; });
        } else if (row == 3) {   // 今天不想加班 says nothing (the preview lapses after 20 s, the game after 90 s)
            peer->left = 20;
        }
    }
    void Accept() {
        auto& c = view.card;
        if (c.stage != abyss_lan::CardStage::Invited && c.stage != abyss_lan::CardStage::Failed) return;
        c.stage = abyss_lan::CardStage::Joining;
        const bool fail = failFirst && !failed_;
        Later(fail ? 3.f : 4.f, [this, fail] {
            auto& card = view.card;
            if (card.stage != abyss_lan::CardStage::Joining) return;
            if (fail) { failed_ = true; card.stage = abyss_lan::CardStage::Failed; card.error = 9; return; }
            card.stage = abyss_lan::CardStage::Joined;
            Later(4.f, [this] { view.card = {}; Later(4.f, [this] { Invite(); }); });   // again, for another look
        });
    }

private:
    struct Event { float at; std::function<void()> fn; };
    OverlayCore* core_ = nullptr;
    abyss_party::Member who_[4];
    std::vector<Event> events_;
    std::uint32_t serial_ = 0;
    bool failed_ = false;
    void At(float when, std::function<void()> fn) { events_.push_back({when, std::move(fn)}); }
    void Later(float after, std::function<void()> fn) { At(t + after, std::move(fn)); }
    abyss_lan::Peer* Find(std::uint64_t id) {
        for (int i = 0; i < view.panel.count; ++i) if (view.panel.peers[i].who.id == id) return &view.panel.peers[i];
        return nullptr;
    }
    void Invite() {
        auto& c = view.card; c = {};
        c.stage = abyss_lan::CardStage::Invited; c.from = who_[0]; c.serial = ++serial_; c.left = 90;
        failed_ = false;
    }
};
