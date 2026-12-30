// LAN invitations at run time (abyss_lan.h has the wire and the screen). This player's room and the
// join come from RevenantFix's LAN bridge (lan_party_abi.h); the other players are the emulator's
// friends list (everyone on the LAN running the game), and the ask and the answer ride in their rich
// presence. A worker thread like the party room's; the render thread reads a snapshot and hands over
// the list's 邀请 and the card's 接受. Nothing here touches the game: the join is the bridge's.
#pragma once
#include <Windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "abyss_lan.h"
#include "abyss_lan_board.h"
#include "abyss_lan_native_invite.h"
#include "abyss_party_net.h"
#include "lan_party_abi.h"

namespace abyss_lan_net {
using Id = abyss_lan::Id;
using abyss_lan::CardStage;
using abyss_lan::PeerState;
using abyss_lan::Verdict;
namespace abi = eldennr::lan_abi;
inline constexpr std::uint64_t kLifeMs = abyss_lan::kInviteLifeMs;
inline constexpr std::uint64_t kGraceMs = 5000;         // an answer may trail the lapse a little
inline constexpr std::uint64_t kRepublishMs = 10000;    // the game may clear rich presence: set ours again
inline constexpr std::uint64_t kJoinGiveUpMs = 75000;   // the bridge itself gives up at 60 s
inline constexpr std::uint64_t kJoinedHoldMs = 8000;
inline constexpr std::uint64_t kGoneMs = 3000;         // an invitation unread this long was withdrawn
inline constexpr int kMaxFriends = 64;
inline constexpr int kFriendFlagImmediate = 4;          // k_EFriendFlagImmediate: the emulator lists LAN players here
inline constexpr std::uint32_t kBackendEsl = 1, kBackendSteam = 2;
inline constexpr int kMaxTries = 60;                    // half-second retries while a persona loads

struct Row { Id id{}; PeerState state{}; float left{}; std::uint32_t error{}; std::string name; };
struct Snapshot {
    bool lan{};          // LAN compatibility mode, the bridge answers
    bool ready{};        // in a room and not on an expedition: can invite
    Id self{}, room{}, owner{}; int roomCount{};
    std::array<Row, abyss_lan::kMaxPeers> rows{}; int count{};
    // the invitation to this player
    CardStage stage{}; Id from{}; std::string fromName; std::uint32_t serial{}; float left{}; std::uint32_t error{};
};

class Net {
public:
    struct Steam {   // flat Steam API (the emulator's); tools/lan_invite_test.cpp fakes it
        void* friends{}; void* utils{};
        int(__cdecl* friendCount)(void*, int){};
        Id(__cdecl* friendAt)(void*, int, int){};
        const char*(__cdecl* name)(void*, Id){};
        const char*(__cdecl* presence)(void*, Id, const char*){};
        bool(__cdecl* setPresence)(void*, const char*, const char*){};
        int(__cdecl* avatar)(void*, Id){};
        bool(__cdecl* request)(void*, Id, bool){};
        bool(__cdecl* imageSize)(void*, int, std::uint32_t*, std::uint32_t*){};
        bool(__cdecl* imageRgba)(void*, int, std::uint8_t*, int){};
        bool Ready() const { return friends && friendCount && friendAt && name && presence && setPresence; }
        bool Pictures() const { return utils && avatar && imageSize && imageRgba; }
    };
    struct Bridge { abi::StatusFn status{}; abi::JoinFn join{}; bool Ready() const { return status && join; } };

    // Only a game the launcher started for a LAN room runs the worker at all: on the emulator, or on real Steam
    // (abyss_lan_board.h).
    static bool LanLaunch() {
        if (abyss_lan_board::Launched()) return true;
        wchar_t mode[16]{};
        const DWORD n = GetEnvironmentVariableW(L"ELDENNR_LAN_MODE", mode, 16);
        return n > 0 && n < 16 && _wcsicmp(mode, L"esl") == 0;
    }
    void Start(abyss_coop::LogFn log) {
        if (started_.exchange(true)) return;
        log_ = log;
        if ((steam_ = abyss_lan_board::Launched())) { abyss_lan_board::board.root = abyss_lan_board::Env(L"ELDENNR_LAN_RUN_ROOT"); abyss_lan_board::board.log = log; }
        HANDLE h = CreateThread(nullptr, 0, Worker, this, 0, nullptr);
        if (h) CloseHandle(h); else started_ = false;
    }
    // Render thread.
    Snapshot Read() { std::lock_guard<std::mutex> l(mutex_); return snap_; }
    std::vector<abyss_party_net::Picture> TakePictures() { std::lock_guard<std::mutex> l(mutex_); std::vector<abyss_party_net::Picture> out; out.swap(pictures_); return out; }
    void Invite(Id id) { std::lock_guard<std::mutex> l(mutex_); if (asks_.size() < 8) asks_.push_back(id); }
    void Accept() { std::lock_guard<std::mutex> l(mutex_); accept_ = true; }
    // Offline tests: one worker step against a fake Steam and bridge.
    void Attach(const Steam& s, const Bridge& b, abyss_coop::LogFn log = nullptr, bool steam = false) { api_ = s; bridge_ = b; log_ = log; steam_ = steam; }
    void Tick(std::uint64_t now, const abyss_coop::Party& party) { Step(now, party); }

private:
    struct Out { Id target{}; std::uint32_t serial{}; std::uint64_t at{}; Verdict verdict{}; std::uint32_t error{}; };
    struct Outcome { PeerState state{}; std::uint32_t error{}; };
    struct Card { CardStage stage{}; Id from{}, room{}, owner{}; std::uint32_t serial{}; std::uint64_t at{}, joinAt{}, doneAt{}, request{}, missing{}; std::uint32_t error{}; };
    struct Heard { Id id{}; bool invite{}, replied{}; abyss_lan::Invite inv; abyss_lan::Reply reply; };
    struct Person { std::string name; bool named{}, pictured{}, counted{}; int tries{}; std::uint64_t nextAt{}; };
    std::mutex mutex_;
    std::atomic<bool> started_{};
    bool steam_{};   // real Steam: teammates and their records come from the launcher (set before the worker starts)
    abyss_coop::LogFn log_{};
    Steam api_{}; Bridge bridge_{};
    std::vector<Id> asks_; bool accept_{};                                   // from the render thread (mutex_)
    Snapshot snap_{}; std::vector<abyss_party_net::Picture> pictures_;       // to the render thread (mutex_)
    // worker only
    bool lanWas_{}; Id self_{}, room_{}, owner_{};
    std::vector<Out> out_; std::unordered_map<Id, Outcome> outcome_;
    Card card_{}; std::unordered_map<Id, std::uint32_t> handled_;           // inviter -> last invitation dealt with
    abyss_lan::Reply reply_{};
    std::string sentInvite_, sentReply_; std::uint64_t inviteAt_{}, replyAt_{};
    std::uint32_t serial_{};
    std::unordered_map<Id, Person> people_; int counted_{};
    int peersLogged_ = -1; unsigned badRecords_{};

    template <class F> static F Export(HMODULE m, const char* n) { return reinterpret_cast<F>(GetProcAddress(m, n)); }
    bool Bind() {
        const HMODULE m = GetModuleHandleW(L"steam_api64.dll"), rf = GetModuleHandleW(L"RevenantFix.dll");
        if (!m || !rf) return false;
        Steam a;
        if (auto f = Export<void*(__cdecl*)()>(m, "SteamAPI_SteamFriends_v017")) a.friends = f();
        if (auto u = Export<void*(__cdecl*)()>(m, "SteamAPI_SteamUtils_v010")) a.utils = u();
        a.friendCount = Export<decltype(a.friendCount)>(m, "SteamAPI_ISteamFriends_GetFriendCount");
        a.friendAt = Export<decltype(a.friendAt)>(m, "SteamAPI_ISteamFriends_GetFriendByIndex");
        a.name = Export<decltype(a.name)>(m, "SteamAPI_ISteamFriends_GetFriendPersonaName");
        a.presence = Export<decltype(a.presence)>(m, "SteamAPI_ISteamFriends_GetFriendRichPresence");
        a.setPresence = Export<decltype(a.setPresence)>(m, "SteamAPI_ISteamFriends_SetRichPresence");
        a.avatar = Export<decltype(a.avatar)>(m, "SteamAPI_ISteamFriends_GetMediumFriendAvatar");
        a.request = Export<decltype(a.request)>(m, "SteamAPI_ISteamFriends_RequestUserInformation");
        a.imageSize = Export<decltype(a.imageSize)>(m, "SteamAPI_ISteamUtils_GetImageSize");
        a.imageRgba = Export<decltype(a.imageRgba)>(m, "SteamAPI_ISteamUtils_GetImageRGBA");
        if (steam_) { a.friendCount = &abyss_lan_board::Count; a.friendAt = &abyss_lan_board::At; a.presence = &abyss_lan_board::Presence; a.setPresence = &abyss_lan_board::SetPresence; }
        Bridge b;
        b.status = Export<abi::StatusFn>(rf, abi::StatusExport);
        b.join = Export<abi::JoinFn>(rf, abi::JoinExport);
        if (!a.Ready() || !b.Ready()) return false;
        api_ = a; bridge_ = b;
        if (log_) log_("ABYSS_LAN_API|friends=1|steam=%u|pictures=%u|bridge=1|invite_key=%s|reply_key=%s", unsigned(steam_), unsigned(a.Pictures()), abyss_lan::InviteKey, abyss_lan::ReplyKey);
        return true;
    }
    static DWORD WINAPI Worker(void* v) {
        auto& n = *static_cast<Net*>(v); std::uint64_t retry = 0; int tries = 0;
        for (;;) {
            const auto now = GetTickCount64();
            if (!n.api_.Ready() && now >= retry) {
                retry = now + 1000;
                if (!n.Bind() && ++tries == 120 && n.log_) n.log_("ABYSS_LAN_API|friends=0|bridge=0|still_trying=1");
            }
            if (n.api_.Ready() && !SafeStep(&n, now)) {   // invitations stay off for this session; nothing else depends on them
                { std::lock_guard<std::mutex> l(n.mutex_); n.snap_ = {}; n.pictures_.clear(); }
                abyss_lan_native::state.active = false;   // the game's 邀请成员 goes back to the emulator
                if (n.log_) n.log_("ABYSS_LAN_FAULT|lan_off=1|no_native_game_call=1");
                return 0;
            }
            Sleep(250);
        }
    }
    static bool SafeStep(Net* n, std::uint64_t now) noexcept { __try { n->StepLive(now); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
    void StepLive(std::uint64_t now) {
        Step(now, abyss_coop::runtime.Read().party);
        abyss_lan_native::Track(lanWas_, api_.friends, api_.utils, GetModuleHandleW(L"steam_api64.dll"), log_);   // the game's own 邀请成员
    }

    void BadRecord(Id id, std::size_t bytes) {
        if (badRecords_ < 8 && log_) { ++badRecords_; log_("ABYSS_LAN_BAD_RECORD|steam=%llu|bytes=%zu", id, bytes); }
    }
    // Rich presence is set when it changes, and again now and then in case the game cleared it.
    void SetKey(const char* key, const std::string& wire, std::string& sent, std::uint64_t& at, std::uint64_t now) {
        if (wire == sent && (wire.empty() || now < at)) return;
        const bool ok = api_.setPresence(api_.friends, key, wire.c_str());
        if (log_ && wire != sent) log_("ABYSS_LAN_PUBLISH|key=%s|bytes=%zu|ok=%u", key, wire.size(), unsigned(ok));
        sent = wire; at = now + kRepublishMs;
    }
    void Reply(Verdict v, std::uint32_t error, std::uint64_t now) {
        reply_ = {card_.from, card_.serial, v, v == Verdict::Failed ? std::min<std::uint32_t>(error, 255) : 0};
        SetKey(abyss_lan::ReplyKey, abyss_lan::EncodeReply(reply_), sentReply_, replyAt_, now);
    }
    std::uint32_t NextSerial() {
        if (!serial_) serial_ = std::uint32_t((GetTickCount64() * 0x9E3779B97F4A7C15ull) >> 40) | 1;   // a restart never repeats a recent one
        if (++serial_ == 0) ++serial_;
        return serial_;
    }
    static std::string Clip(std::string s, std::size_t bytes) {   // keep whole UTF-8 characters
        if (s.size() <= bytes) return s;
        std::size_t n = bytes; while (n && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
        return s.substr(0, n);
    }
    // The same name strip and avatar the party room makes (its upload takes these too).
    void Fetch(Id id, std::uint64_t now, std::vector<abyss_party_net::Picture>& out) {
        Person& p = people_[id];
        if ((p.named && p.pictured) || now < p.nextAt) return;
        if (++p.tries > kMaxTries) { p.named = p.pictured = true; return; }   // a silhouette and "……"
        p.nextAt = now + 500;
        const bool room = p.counted || counted_ < abyss_party_net::kMaxPeople;
        if (room && !p.counted) { p.counted = true; ++counted_; }
        if (!p.named) {
            const std::string name = Clip(abyss_coop::ReadText(api_.name(api_.friends, id)), 96);
            if (name.empty() || name == "[unknown]") { if (api_.request) api_.request(api_.friends, id, false); }
            else {
                p.name = name; p.named = true;
                abyss_party_net::Picture pic{id, false, {}};
                if (room && party_raster::Render(name, abyss_party_net::kNameEm, true, pic.image)) out.push_back(std::move(pic));
            }
        }
        if (!p.pictured) {
            if (!api_.Pictures()) { p.pictured = true; return; }
            const int image = api_.avatar(api_.friends, id);
            if (image == 0) p.pictured = true;
            else if (image < 0) { if (api_.request) api_.request(api_.friends, id, false); }
            else {
                std::uint32_t w{}, h{};
                p.pictured = true;
                if (room && api_.imageSize(api_.utils, image, &w, &h) && w && h && w <= 256 && h <= 256) {
                    abyss_party_net::Picture pic{id, true, {int(w), int(h), 0, std::vector<unsigned char>(std::size_t(w) * h * 4)}};
                    if (api_.imageRgba(api_.utils, image, pic.image.rgba.data(), int(pic.image.rgba.size()))) out.push_back(std::move(pic));
                }
            }
        }
    }
    Out* FindOut(Id id) { for (auto& o : out_) if (o.target == id) return &o; return nullptr; }

    void Off(std::uint64_t now) {
        if (lanWas_ && log_) log_("ABYSS_LAN_OFF|self=%llu", self_);
        if (api_.Ready()) {   // withdraw what this player still offers
            SetKey(abyss_lan::InviteKey, {}, sentInvite_, inviteAt_, now);
            SetKey(abyss_lan::ReplyKey, {}, sentReply_, replyAt_, now);
        }
        lanWas_ = false; room_ = owner_ = 0; out_.clear(); outcome_.clear(); card_ = {};
        std::lock_guard<std::mutex> l(mutex_); snap_ = {}; asks_.clear(); accept_ = false;
    }

    void Step(std::uint64_t now, const abyss_coop::Party& party) {
        std::vector<Id> asks; bool accept;
        { std::lock_guard<std::mutex> l(mutex_); asks.swap(asks_); accept = accept_; accept_ = false; }
        abi::StatusV1 st{};
        const bool bridged = bridge_.status && bridge_.status(&st) == 1 && st.version == 1 && st.size == sizeof st;
        if (!bridged || !st.enabled || st.backend != (steam_ ? kBackendSteam : kBackendEsl) || !api_.Ready()) { if (lanWas_ || !sentInvite_.empty() || !sentReply_.empty()) Off(now); return; }
        if (!st.self) return;   // not signed in yet, or unreadable for a moment while lobbies change: keep the last picture
        if (!lanWas_) { lanWas_ = true; if (log_) log_("ABYSS_LAN_ON|self=%llu|room=%llu|owner=%llu", st.self, st.master, st.owner); }
        self_ = st.self;
        const bool atHall = st.master && st.owner && !st.expedition;
        if (st.master != room_ || st.owner != owner_) {   // another room: open invitations named the old one
            if (log_) log_("ABYSS_LAN_ROOM|room=%llu|owner=%llu|expedition=%llu|invitations_dropped=%zu", st.master, st.owner, st.expedition, out_.size());
            room_ = st.master; owner_ = st.owner; out_.clear(); outcome_.clear();
        }
        const bool partyHere = room_ && party.Valid() && party.lobby == room_;
        auto inRoom = [&](Id id) {
            if (!partyHere) return false;
            for (int i = 0; i < party.count; ++i) if (party.members[i] == id) return true;
            return false;
        };

        // ---- everyone else on the LAN, and what they publish
        std::vector<Id> peers;
        const int n = std::clamp(api_.friendCount(api_.friends, kFriendFlagImmediate), 0, kMaxFriends);
        for (int i = 0; i < n; ++i) {
            const Id id = api_.friendAt(api_.friends, i, kFriendFlagImmediate);
            if (id && id != self_ && std::find(peers.begin(), peers.end(), id) == peers.end()) peers.push_back(id);
        }
        std::sort(peers.begin(), peers.end());
        if (int(peers.size()) != peersLogged_) { peersLogged_ = int(peers.size()); if (log_) log_("ABYSS_LAN_PEERS|count=%d", peersLogged_); }
        std::vector<Heard> heard;
        for (const Id id : peers) {
            Heard h; h.id = id;
            std::string text = abyss_coop::ReadText(api_.presence(api_.friends, id, abyss_lan::InviteKey));
            h.invite = !text.empty() && abyss_lan::DecodeInvite(text, h.inv);
            if (!text.empty() && !h.invite) BadRecord(id, text.size());
            text = abyss_coop::ReadText(api_.presence(api_.friends, id, abyss_lan::ReplyKey));
            h.replied = !text.empty() && abyss_lan::DecodeReply(text, h.reply);
            if (!text.empty() && !h.replied) BadRecord(id, text.size());
            heard.push_back(h);
        }
        auto heardFrom = [&](Id id) -> const Heard* { for (const auto& h : heard) if (h.id == id) return &h; return nullptr; };

        // ---- this player asks
        int joined = 0; for (const auto& [id, o] : outcome_) joined += o.state == PeerState::InRoom;
        const int roomCount = partyHere ? party.count : (room_ ? 1 + joined : 0);
        for (const Id id : asks) {
            const bool listed = std::find(peers.begin(), peers.end(), id) != peers.end();
            const char* refused = !atHall ? "not_at_hall" : roomCount >= abyss_lan::kRoomMax ? "room_full" : !listed ? "not_on_lan" : inRoom(id) ? "in_room" : nullptr;
            if (refused) { if (log_) log_("ABYSS_LAN_INVITE|target=%llu|sent=0|reason=%s", id, refused); continue; }
            Out* o = FindOut(id);
            if (!o) {
                if (out_.size() >= std::size_t(abyss_lan::kMaxTargets)) out_.erase(out_.begin());   // the oldest makes room
                out_.push_back({id}); o = &out_.back();
            }
            o->serial = NextSerial(); o->at = now; o->verdict = Verdict::None; o->error = 0;
            outcome_.erase(id);
            if (log_) log_("ABYSS_LAN_INVITE|target=%llu|sent=1|serial=%u|room=%llu|owner=%llu|room_count=%d", id, o->serial, room_, owner_, roomCount);
        }
        for (auto it = out_.begin(); it != out_.end();) {
            auto& o = *it; bool drop = false;
            if (inRoom(o.target)) { drop = true; if (log_) log_("ABYSS_LAN_ARRIVED|target=%llu|serial=%u", o.target, o.serial); }
            else if (const Heard* h = heardFrom(o.target); h && h->replied && h->reply.inviter == self_ && h->reply.serial == o.serial && h->reply.verdict != o.verdict) {
                o.verdict = h->reply.verdict; o.error = h->reply.error;
                if (log_) log_("ABYSS_LAN_ANSWER|target=%llu|serial=%u|verdict=%u|error=%u", o.target, o.serial, unsigned(o.verdict), o.error);
                if (o.verdict == Verdict::Declined) { outcome_[o.target] = {PeerState::Declined, 0}; drop = true; }
                if (o.verdict == Verdict::Joined) { outcome_[o.target] = {PeerState::InRoom, 0}; drop = true; }   // the room list may lag
            }
            if (!drop && now - o.at > kLifeMs + kGraceMs) {
                const PeerState lapsed = o.verdict == Verdict::Failed ? PeerState::Failed : o.verdict == Verdict::None ? PeerState::NoAnswer : PeerState::Online;
                outcome_[o.target] = {lapsed, o.error};
                if (log_) log_("ABYSS_LAN_LAPSE|target=%llu|serial=%u|verdict=%u", o.target, o.serial, unsigned(o.verdict));
                drop = true;
            }
            it = drop ? out_.erase(it) : it + 1;
        }
        {
            abyss_lan::Invite v; v.room = room_; v.owner = owner_;
            for (const auto& o : out_) { v.target[v.count] = o.target; v.serial[v.count] = o.serial; ++v.count; }
            SetKey(abyss_lan::InviteKey, room_ && owner_ ? abyss_lan::EncodeInvite(v) : std::string{}, sentInvite_, inviteAt_, now);
        }

        // ---- this player is asked
        auto offerFrom = [&](Id from, abyss_lan::Invite& inv) -> std::uint32_t {
            const Heard* h = heardFrom(from);
            if (!h || !h->invite) return 0;
            inv = h->inv; return abyss_lan::SerialFor(h->inv, self_);
        };
        auto finish = [&](CardStage stage, Verdict v, std::uint32_t error) {
            card_.stage = stage; card_.error = error; card_.doneAt = now;
            if (stage == CardStage::Joined) handled_[card_.from] = card_.serial;
            Reply(v, error, now);
            if (log_) log_("ABYSS_LAN_JOIN|from=%llu|serial=%u|request=%llu|result=%s|error=%u|state=%u|ms=%llu", card_.from, card_.serial, card_.request,
                           stage == CardStage::Joined ? "joined" : "failed", error, st.joinState, card_.joinAt ? now - card_.joinAt : 0ull);
        };
        if (card_.stage == CardStage::Invited || card_.stage == CardStage::Failed) {
            abyss_lan::Invite inv; const std::uint32_t serial = offerFrom(card_.from, inv);
            if (serial) card_.missing = 0; else if (!card_.missing) card_.missing = now;
            if (!serial) {   // withdrawn (the inviter left, its room changed, or it asked someone else instead)
                if (now - card_.missing > kGoneMs) {
                    if (log_) log_("ABYSS_LAN_OFFER_GONE|from=%llu|serial=%u", card_.from, card_.serial);
                    handled_[card_.from] = card_.serial; card_ = {};
                }
            } else if (serial != card_.serial || inv.room != card_.room || inv.owner != card_.owner) {   // asked again: a fresh card
                card_ = {CardStage::Invited, card_.from, inv.room, inv.owner, serial, now};
                if (log_) log_("ABYSS_LAN_OFFER|from=%llu|serial=%u|room=%llu|owner=%llu|again=1", card_.from, serial, inv.room, inv.owner);
            } else if (card_.room == room_) {   // already there (the launcher, or an earlier accept)
                finish(CardStage::Joined, Verdict::Joined, 0);
            } else if (now - card_.at > kLifeMs) {
                if (card_.stage == CardStage::Invited) Reply(Verdict::Declined, 0, now);
                if (log_) log_("ABYSS_LAN_OFFER_LAPSE|from=%llu|serial=%u|stage=%u", card_.from, card_.serial, unsigned(card_.stage));
                handled_[card_.from] = card_.serial; card_ = {};
            } else if (accept) {
                std::uint64_t request = 0;
                const std::uint32_t admission = bridge_.join(card_.room, card_.owner, &request);
                if (log_) log_("ABYSS_LAN_ACCEPT|from=%llu|serial=%u|room=%llu|owner=%llu|admission=%u|request=%llu|retry=%u", card_.from, card_.serial,
                               card_.room, card_.owner, admission, request, unsigned(card_.stage == CardStage::Failed));
                if (admission == 0) { card_.stage = CardStage::Joining; card_.request = request; card_.joinAt = now; card_.error = 0; Reply(Verdict::Joining, 0, now); }
                else finish(CardStage::Failed, Verdict::Failed, admission);
            }
        } else if (card_.stage == CardStage::Joining) {
            const bool ours = st.requestId == card_.request;
            if (st.master == card_.room && st.owner == card_.owner) finish(CardStage::Joined, Verdict::Joined, 0);
            else if (ours && (st.joinState == 4 || st.joinState == 7)) finish(CardStage::Joined, Verdict::Joined, 0);
            else if (ours && (st.joinState == 5 || st.joinState == 6)) finish(CardStage::Failed, Verdict::Failed, st.error ? st.error : 100 + st.joinState);
            else if (!ours && st.requestId > card_.request) finish(CardStage::Failed, Verdict::Failed, 3);   // another join (the launcher's) took over
            else if (now - card_.joinAt > kJoinGiveUpMs) finish(CardStage::Failed, Verdict::Failed, 105);
        } else if (card_.stage == CardStage::Joined) {
            if (now - card_.doneAt > kJoinedHoldMs) card_ = {};
        }
        if (card_.stage == CardStage::None && st.self && !st.expedition) {   // a new invitation (none pops up on an expedition)
            for (const auto& h : heard) {
                if (!h.invite) continue;
                const std::uint32_t serial = abyss_lan::SerialFor(h.inv, self_);
                if (!serial) continue;
                if (const auto it = handled_.find(h.id); it != handled_.end() && it->second == serial) continue;
                card_ = {CardStage::Invited, h.id, h.inv.room, h.inv.owner, serial, now};
                if (log_) log_("ABYSS_LAN_OFFER|from=%llu|serial=%u|room=%llu|owner=%llu|again=0", h.id, serial, h.inv.room, h.inv.owner);
                if (h.inv.room == room_) { finish(CardStage::Joined, Verdict::Joined, 0); card_ = {}; }   // already in it: answer, no card
                break;
            }
        }
        if (!sentReply_.empty()) SetKey(abyss_lan::ReplyKey, sentReply_, sentReply_, replyAt_, now);   // keep it up

        // ---- what the screen shows
        Snapshot next;
        next.lan = true; next.ready = atHall; next.self = self_; next.room = room_; next.owner = owner_; next.roomCount = roomCount;
        std::vector<Id> order;
        for (const Id id : peers) if (inRoom(id)) order.push_back(id);
        for (const Id id : peers) if (!inRoom(id)) order.push_back(id);
        std::vector<abyss_party_net::Picture> fetched;
        for (const Id id : order) {
            if (next.count == abyss_lan::kMaxPeers) break;
            Row& r = next.rows[next.count++]; r.id = id;
            if (inRoom(id)) r.state = PeerState::InRoom;
            else if (const Out* o = FindOut(id)) {
                switch (o->verdict) {
                case Verdict::Joining: case Verdict::Joined: r.state = PeerState::Joining; break;
                case Verdict::Failed: r.state = PeerState::Failed; r.error = o->error; break;
                case Verdict::Declined: r.state = PeerState::Declined; break;
                default: r.state = PeerState::Inviting; r.left = float(kLifeMs - std::min(kLifeMs, now - o->at)) / 1000.f;
                }
            } else if (const auto it = outcome_.find(id); it != outcome_.end()) { r.state = it->second.state; r.error = it->second.error; }
            Fetch(id, now, fetched);
            r.name = people_[id].name;
        }
        if (card_.stage != CardStage::None) {
            next.stage = card_.stage; next.from = card_.from; next.serial = card_.serial; next.error = card_.error;
            next.left = float(kLifeMs - std::min(kLifeMs, now - card_.at)) / 1000.f;
            Fetch(card_.from, now, fetched);
            next.fromName = people_[card_.from].name;
        }
        std::lock_guard<std::mutex> l(mutex_);
        snap_ = std::move(next);
        for (auto& p : fetched) pictures_.push_back(std::move(p));
    }
};
inline Net net;
}  // namespace abyss_lan_net
