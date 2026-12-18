// 永夜 party room over Steam lobby metadata. The room owner publishes its settings screen (live
// layers, the row it is on, its answers) as lobby data; every member publishes its own suggestion,
// 催房主 count and row as member data. Steam names and avatars for the room screen are read here
// too, on this worker thread, and handed to the render thread as RGBA.
// The keys are separate from the run protocol (eldennr.abyss.v6 and its receipts): nothing here
// arms, blocks or changes a run, and a peer without this build only looks idle.
#pragma once
#include <Windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "abyss_coop_v6.h"
#include "abyss_party.h"
#include "abyss_curse.h"
#include "party_name_raster.h"

namespace abyss_party_net {
using Id = abyss_coop::Id;
inline constexpr char DraftKey[] = "eldennr.abyss.room.v1", SuggestKey[] = "eldennr.abyss.suggest.v1";
inline constexpr std::uint64_t DraftHeartbeatMs = 4000, DraftStaleMs = 12000;
inline constexpr int kNameEm = 44;      // names are drawn once at this size; the UI scales the strip
inline constexpr int kMaxPeople = 48;   // players whose name/avatar textures this process keeps
inline constexpr int kMaxTries = 60;    // half-second retries while Steam still loads a persona

struct Answer { Id member{}; std::uint32_t serial{}; abyss_party::Verdict verdict{}; };
struct Draft {   // the owner's screen; curse: the 深渊 page (tiers, focus over its options) instead of 永夜's
    bool open{}; int focus = -1; abyss::Layers layers{};
    bool curse{}; shenyuan::Tiers tiers{};
    int brave{};   // 深渊 page in 勇敢举动: the chosen level (1..99), 0 = off; the tiers then are not shown
    shenyuan::Bans bans = shenyuan::kNoBans;   // 勇敢举动's 禁用, wire "B<level>,<option>,..."
    int push{};    // 手动强度: after the tier digits as "+N" (none when 0)
    std::array<Answer, abyss_party::kMaxMembers> answers{}; int answerCount{};
    std::uint32_t seq{};
    bool SameContent(const Draft& o) const {
        if (open != o.open || focus != o.focus || curse != o.curse || brave != o.brave || bans != o.bans || push != o.push || answerCount != o.answerCount) return false;
        if (curse ? tiers != o.tiers : layers != o.layers) return false;
        for (int i = 0; i < answerCount; ++i)
            if (answers[i].member != o.answers[i].member || answers[i].serial != o.answers[i].serial || answers[i].verdict != o.answers[i].verdict) return false;
        return true;
    }
};
struct Suggest {   // one member's wish; option -1 = none. curse: on the 深渊 page (option = curse, target = tier)
    bool open{}; int focus = -1, option = -1, target = 0; std::uint32_t serial{}; std::uint8_t quip{}; Id seconded{}; std::uint32_t pokes{};
    bool curse{};
    // 深渊 whole set from the 方案 library: option = kOptionCount, its tiers and its name (T2 on the wire)
    shenyuan::Tiers plan{}; std::string planName;
    bool operator==(const Suggest&) const = default;
};

// ---- wire text. Peers are untrusted: every field is range-checked and a bad record is dropped whole.
inline std::vector<std::string> Split(const std::string& s, char c) {
    std::vector<std::string> out; std::size_t at = 0;
    for (;;) { const auto n = s.find(c, at); out.push_back(s.substr(at, n == std::string::npos ? std::string::npos : n - at)); if (n == std::string::npos) return out; at = n + 1; }
}
inline bool U64(const std::string& t, std::uint64_t& v) {
    if (t.empty() || t.size() > 20) return false;
    for (char ch : t) if (ch < '0' || ch > '9') return false;
    errno = 0; v = std::strtoull(t.c_str(), nullptr, 10); return errno == 0;
}
inline bool Int(const std::string& t, long& v) {
    const bool neg = !t.empty() && t[0] == '-'; std::uint64_t u{};
    if (!U64(neg ? t.substr(1) : t, u) || u > 0x7fffffffull) return false;
    v = neg ? -long(u) : long(u); return true;
}
inline bool ValidLayer(int option, long v) {
    return option >= 0 && option < int(abyss::kOptionCount) && v >= abyss::MinLayer(option) && v <= abyss::MaxLayer(option);
}
inline bool ValidCurseTier(int option, long v) {
    return option >= 0 && option < shenyuan::kOptionCount && v >= 0 && v <= shenyuan::kOptions[option].tiers;
}
// R1 = 永夜 (layers as signed numbers), C1 = 深渊 (one tier digit per curse); the rest is shared.
inline std::string EncodeDraft(const Draft& d) {
    std::string s = std::string(d.curse ? "C1|" : "R1|") + std::to_string(d.seq) + (d.open ? "|1|" : "|0|") + std::to_string(d.focus) + "|";
    if (d.curse && d.brave > 0) {   // 勇敢举动: the level and its bans only
        s += "B" + std::to_string(d.brave);
        for (auto i : d.bans) if (i >= 0) s += "," + std::to_string(int(i));
    }
    else if (d.curse) {
        for (int i = 0; i < shenyuan::kOptionCount; ++i) s += char('0' + d.tiers[i]);
        if (const int p = shenyuan::PushOf(d.tiers, d.push)) s += "+" + std::to_string(p);
    }
    else for (std::size_t i = 0; i < abyss::kOptionCount; ++i) { if (i) s += ','; s += std::to_string(int(d.layers[i])); }
    s += '|';
    for (int i = 0; i < d.answerCount; ++i) {
        if (i) s += ';';
        s += std::to_string(d.answers[i].member) + ":" + std::to_string(d.answers[i].serial) + ":" + std::to_string(int(d.answers[i].verdict));
    }
    return s;
}
inline bool DecodeDraft(const std::string& s, Draft& d) {
    const auto f = Split(s, '|');
    if (f.size() != 6 || (f[0] != "R1" && f[0] != "C1")) return false;
    Draft o; std::uint64_t seq{}; long open{}, focus{};
    o.curse = f[0] == "C1";
    const long focusMax = o.curse ? long(shenyuan::kOptionCount) : long(abyss::kOptionCount);
    if (!U64(f[1], seq) || seq > 0xffffffffull || !Int(f[2], open) || (open != 0 && open != 1) ||
        !Int(f[3], focus) || focus < -1 || focus > focusMax) return false;
    if (o.curse && !f[4].empty() && f[4][0] == 'B') {
        const auto parts = Split(f[4].substr(1), ',');
        long level{};
        if (parts.size() > 1 + std::size_t(shenyuan::kBanMax) || !Int(parts[0], level) || level < 1 || level > 99) return false;
        o.brave = int(level);
        int got[shenyuan::kBanMax]{}, n = 0;
        for (std::size_t k = 1; k < parts.size(); ++k) {
            long v{};
            if (!Int(parts[k], v) || v < 0 || v >= shenyuan::kOptionCount) return false;
            got[n++] = int(v);
        }
        o.bans = shenyuan::CleanBans(got, n);
        if (shenyuan::BanSlots(o.bans) != n) return false;   // a repeat or a retired option
    } else if (o.curse) {
        std::string digits = f[4];
        if (const auto plus = digits.find('+'); plus != std::string::npos) {   // 手动强度
            long p{};
            if (!Int(digits.substr(plus + 1), p) || p < 1 || p > shenyuan::kPushMax) return false;
            o.push = int(p); digits.resize(plus);
        }
        if (digits.size() != std::size_t(shenyuan::kOptionCount)) return false;
        for (int i = 0; i < shenyuan::kOptionCount; ++i) {
            const long v = long(digits[i]) - '0';
            if (!ValidCurseTier(i, v)) return false;
            o.tiers[i] = std::uint8_t(v);
        }
        auto settled = o.tiers; shenyuan::DropLocked(settled);
        if (settled != o.tiers || shenyuan::PushOf(o.tiers, o.push) != o.push) return false;
    } else {
        const auto L = Split(f[4], ',');
        if (L.size() != abyss::kOptionCount) return false;
        for (std::size_t i = 0; i < L.size(); ++i) { long v{}; if (!Int(L[i], v) || !ValidLayer(int(i), v)) return false; o.layers[i] = std::int8_t(v); }
    }
    if (!f[5].empty()) {
        const auto A = Split(f[5], ';');
        if (A.size() > o.answers.size()) return false;
        for (const auto& a : A) {
            const auto p = Split(a, ':'); std::uint64_t member{}, serial{}; long v{};
            if (p.size() != 3 || !U64(p[0], member) || !member || !U64(p[1], serial) || !serial || serial > 0xffffffffull ||
                !Int(p[2], v) || (v != 1 && v != 2)) return false;
            o.answers[o.answerCount++] = {member, std::uint32_t(serial), abyss_party::Verdict(v)};
        }
    }
    o.open = open == 1; o.focus = int(focus); o.seq = std::uint32_t(seq);
    d = o; return true;
}
inline constexpr std::size_t kPlanNameMax = 48;   // bytes of UTF-8 (the library allows 8 characters)
inline bool IsPlanWish(const Suggest& s) { return s.curse && s.option == shenyuan::kOptionCount; }
inline std::string EncodeSuggest(const Suggest& s) {
    if (IsPlanWish(s)) {
        std::string t, name;
        for (int i = 0; i < shenyuan::kOptionCount; ++i) t += char('0' + s.plan[i]);
        for (char ch : s.planName) if (ch != '|' && static_cast<unsigned char>(ch) >= 0x20 && name.size() < kPlanNameMax) name += ch;
        return std::string("T2|") + std::string(s.open ? "1|" : "0|") + std::to_string(s.focus) + "|" + std::to_string(s.option) + "|0|" +
            std::to_string(s.serial) + "|" + std::to_string(unsigned(s.quip)) + "|0|" + std::to_string(s.pokes) + "|" + t + "|" + name;
    }
    return std::string(s.curse ? "T1|" : "S1|") + std::string(s.open ? "1|" : "0|") + std::to_string(s.focus) + "|" + std::to_string(s.option) + "|" + std::to_string(s.target) + "|" +
        std::to_string(s.serial) + "|" + std::to_string(unsigned(s.quip)) + "|" + std::to_string(s.seconded) + "|" + std::to_string(s.pokes);
}
inline bool DecodeSuggest(const std::string& text, Suggest& s) {
    const auto f = Split(text, '|');
    const bool plan = f[0] == "T2";
    if (plan ? f.size() != 11 : f.size() != 9 || (f[0] != "S1" && f[0] != "T1")) return false;
    Suggest o; long open{}, focus{}, option{}, target{}, quip{}; std::uint64_t serial{}, seconded{}, pokes{};
    o.curse = f[0] == "T1" || plan;
    if (plan) {   // a whole set: option = kOptionCount, every tier valid and settled, a short printable name
        long op{};
        if (!Int(f[3], op) || op != long(shenyuan::kOptionCount) || f[9].size() != std::size_t(shenyuan::kOptionCount) || f[10].size() > kPlanNameMax) return false;
        for (int i = 0; i < shenyuan::kOptionCount; ++i) {
            const long v = long(f[9][i]) - '0';
            if (!ValidCurseTier(i, v)) return false;
            o.plan[i] = std::uint8_t(v);
        }
        auto settled = o.plan; shenyuan::DropLocked(settled);
        if (settled != o.plan) return false;
        for (char ch : f[10]) if (static_cast<unsigned char>(ch) < 0x20) return false;
        long open2{}, focus2{}, quip2{}; std::uint64_t serial2{}, pokes2{};
        if (!Int(f[1], open2) || (open2 != 0 && open2 != 1) || !Int(f[2], focus2) || focus2 < -1 || focus2 > long(shenyuan::kOptionCount) ||
            !U64(f[5], serial2) || !serial2 || serial2 > 0xffffffffull || !Int(f[6], quip2) || quip2 < 0 || quip2 > 255 ||
            !U64(f[8], pokes2) || pokes2 > 0xffffffffull) return false;
        o.open = open2 == 1; o.focus = int(focus2); o.pokes = std::uint32_t(pokes2);
        o.option = shenyuan::kOptionCount; o.serial = std::uint32_t(serial2); o.quip = std::uint8_t(quip2); o.planName = f[10];
        s = o; return true;
    }
    const long count = o.curse ? long(shenyuan::kOptionCount) : long(abyss::kOptionCount);
    if (!Int(f[1], open) || (open != 0 && open != 1) || !Int(f[2], focus) || focus < -1 || focus > count ||
        !Int(f[3], option) || option < -1 || option >= count || !Int(f[4], target) ||
        !U64(f[5], serial) || serial > 0xffffffffull || !Int(f[6], quip) || quip < 0 || quip > 255 ||
        !U64(f[7], seconded) || !U64(f[8], pokes) || pokes > 0xffffffffull) return false;
    if (option >= 0 && (!(o.curse ? ValidCurseTier(int(option), target) : ValidLayer(int(option), target)) || !serial)) return false;
    o.open = open == 1; o.focus = int(focus); o.pokes = std::uint32_t(pokes);
    if (option >= 0) { o.option = int(option); o.target = int(target); o.serial = std::uint32_t(serial); o.quip = std::uint8_t(quip); o.seconded = seconded; }
    s = o; return true;
}

// ---- what the render thread reads
struct Snapshot {
    bool ready{};                     // Steam bound and a valid room of two or more with this player in it
    abyss_coop::Party party;
    bool draftSeen{}, draftFresh{}; Draft draft;   // members: the owner's screen (fresh = changed within DraftStaleMs)
    std::array<Suggest, abyss_party::kMaxMembers> suggest{};   // by party.members index; never this player's own
    std::array<bool, abyss_party::kMaxMembers> heard{};        // that member publishes this room data
    std::array<std::string, abyss_party::kMaxMembers> names{};
};
struct Picture { Id id{}; bool avatar{}; party_raster::Image image; };   // name strip or avatar, RGBA

class Net {
public:
    void Start(abyss_coop::LogFn log) {
        if (started_.exchange(true)) return;
        log_ = log;
        HANDLE h = CreateThread(nullptr, 0, Worker, this, 0, nullptr);
        if (h) CloseHandle(h); else started_ = false;
    }
    // Render thread, every frame: this player's own screen.
    void SetHosting(bool hosting, const Draft& d) { std::lock_guard<std::mutex> l(mutex_); hosting_ = hosting; local_ = d; }
    void SetOwn(const Suggest& s) { std::lock_guard<std::mutex> l(mutex_); own_ = s; }
    Snapshot Read() { std::lock_guard<std::mutex> l(mutex_); return snap_; }
    std::vector<Picture> TakePictures() { std::lock_guard<std::mutex> l(mutex_); std::vector<Picture> out; out.swap(pictures_); return out; }

    struct Steam {   // the flat Steam API calls this room uses (tools/party_room_test.cpp fakes them)
        void* mm{}; void* friends{}; void* utils{};
        const char*(__cdecl* data)(void*, Id, const char*){};
        bool(__cdecl* setData)(void*, Id, const char*, const char*){};
        const char*(__cdecl* memberData)(void*, Id, Id, const char*){};
        void(__cdecl* setMemberData)(void*, Id, const char*, const char*){};
        const char*(__cdecl* name)(void*, Id){};
        int(__cdecl* avatar)(void*, Id){};
        bool(__cdecl* request)(void*, Id, bool){};
        bool(__cdecl* imageSize)(void*, int, std::uint32_t*, std::uint32_t*){};
        bool(__cdecl* imageRgba)(void*, int, std::uint8_t*, int){};
        bool Rooms() const { return mm && data && setData && memberData && setMemberData; }
        bool People() const { return friends && utils && name && avatar && imageSize && imageRgba; }
    };
    // Offline tests: drive one worker step against a fake Steam without the thread or the coop runtime.
    void Attach(const Steam& a, abyss_coop::LogFn log = nullptr) { api_ = a; log_ = log; }
    void Tick(std::uint64_t now, const abyss_coop::Party& party) { Step(now, party); }

private:
    struct Person { std::string name; bool named{}, pictured{}, counted{}; int tries{}; std::uint64_t nextAt{}; };
    std::mutex mutex_;
    std::atomic<bool> started_{};
    abyss_coop::LogFn log_{};
    Steam api_{};
    bool hosting_{}; Draft local_{}; Suggest own_{};          // from the render thread (mutex_)
    Snapshot snap_{}; std::vector<Picture> pictures_;        // to the render thread (mutex_)
    // worker only
    Id lobby_{}; std::string sentOwn_, sentDraft_; Draft published_{}; std::uint32_t seq_{}; std::uint64_t draftAt_{};
    Draft heardDraft_{}; bool heardDraftSeen_{}; std::uint64_t draftChangedAt_{};
    std::unordered_map<Id, Person> people_; int counted_{};
    unsigned badRecords_{};

    template <class F> static F Export(HMODULE m, const char* n) { return reinterpret_cast<F>(GetProcAddress(m, n)); }
    bool Bind() {
        const HMODULE m = GetModuleHandleW(L"steam_api64.dll");
        if (!m) return false;
        Steam a;
        if (auto mm = Export<void*(__cdecl*)()>(m, "SteamAPI_SteamMatchmaking_v009")) a.mm = mm();
        a.data = Export<decltype(a.data)>(m, "SteamAPI_ISteamMatchmaking_GetLobbyData");
        a.setData = Export<decltype(a.setData)>(m, "SteamAPI_ISteamMatchmaking_SetLobbyData");
        a.memberData = Export<decltype(a.memberData)>(m, "SteamAPI_ISteamMatchmaking_GetLobbyMemberData");
        a.setMemberData = Export<decltype(a.setMemberData)>(m, "SteamAPI_ISteamMatchmaking_SetLobbyMemberData");
        if (!a.Rooms()) return false;
        if (auto f = Export<void*(__cdecl*)()>(m, "SteamAPI_SteamFriends_v017")) a.friends = f();
        if (auto u = Export<void*(__cdecl*)()>(m, "SteamAPI_SteamUtils_v010")) a.utils = u();
        a.name = Export<decltype(a.name)>(m, "SteamAPI_ISteamFriends_GetFriendPersonaName");
        a.avatar = Export<decltype(a.avatar)>(m, "SteamAPI_ISteamFriends_GetMediumFriendAvatar");
        a.request = Export<decltype(a.request)>(m, "SteamAPI_ISteamFriends_RequestUserInformation");
        a.imageSize = Export<decltype(a.imageSize)>(m, "SteamAPI_ISteamUtils_GetImageSize");
        a.imageRgba = Export<decltype(a.imageRgba)>(m, "SteamAPI_ISteamUtils_GetImageRGBA");
        api_ = a;
        if (log_) log_("ABYSS_PARTY_ROOM_API|rooms=1|people=%u|draft_key=%s|suggest_key=%s", unsigned(a.People()), DraftKey, SuggestKey);
        return true;
    }
    static DWORD WINAPI Worker(void* v) {
        auto& n = *static_cast<Net*>(v); std::uint64_t retry = 0;
        for (;;) {
            const auto now = GetTickCount64();
            if (!n.api_.Rooms() && now >= retry) { retry = now + 1000; n.Bind(); }
            if (n.api_.Rooms() && !SafeStep(&n, now)) {   // the room stays off for this session; the run never depended on it
                { std::lock_guard<std::mutex> l(n.mutex_); n.snap_ = {}; n.pictures_.clear(); }
                if (n.log_) n.log_("ABYSS_PARTY_ROOM_FAULT|room_off=1|no_native_game_call=1");
                return 0;
            }
            Sleep(200);
        }
    }
    static bool SafeStep(Net* n, std::uint64_t now) noexcept { __try { n->StepLive(now); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
    void StepLive(std::uint64_t now) { Step(now, abyss_coop::runtime.Read().party); }

    static std::string Clip(std::string s, std::size_t bytes) {   // keep whole UTF-8 characters
        if (s.size() <= bytes) return s;
        std::size_t n = bytes; while (n && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
        return s.substr(0, n);
    }
    void Fetch(Id id, Person& p, std::uint64_t now, std::vector<Picture>& out) {
        if ((p.named && p.pictured) || now < p.nextAt) return;
        if (!api_.People() || ++p.tries > kMaxTries) {   // Steam never answered: the card keeps a silhouette and "……"
            p.named = p.pictured = true;
            if (log_) log_("ABYSS_PARTY_ROOM_PERSON|steam=%llu|named=%u|tries=%d|textures=%u|gave_up=1", id, unsigned(!p.name.empty()), p.tries - 1, unsigned(p.counted));
            return;
        }
        p.nextAt = now + 500;
        const bool room = p.counted || counted_ < kMaxPeople;   // textures only for the first kMaxPeople players
        if (room && !p.counted) { p.counted = true; ++counted_; }
        if (!p.named) {
            const std::string name = Clip(abyss_coop::ReadText(api_.name(api_.friends, id)), 96);
            if (name.empty() || name == "[unknown]") { if (api_.request) api_.request(api_.friends, id, false); }
            else {
                p.name = name; p.named = true;
                Picture pic{id, false, {}};
                if (room && party_raster::Render(name, kNameEm, true, pic.image)) out.push_back(std::move(pic));
            }
        }
        if (!p.pictured) {
            const int image = api_.avatar(api_.friends, id);
            if (image == 0) p.pictured = true;                       // no avatar set: the UI draws a silhouette
            else if (image < 0) { if (api_.request) api_.request(api_.friends, id, false); }   // still loading
            else {
                std::uint32_t w{}, h{};
                p.pictured = true;
                if (room && api_.imageSize(api_.utils, image, &w, &h) && w && h && w <= 256 && h <= 256) {
                    Picture pic{id, true, {int(w), int(h), 0, std::vector<unsigned char>(std::size_t(w) * h * 4)}};
                    if (api_.imageRgba(api_.utils, image, pic.image.rgba.data(), int(pic.image.rgba.size()))) out.push_back(std::move(pic));
                }
            }
        }
        if (p.named && p.pictured && log_) log_("ABYSS_PARTY_ROOM_PERSON|steam=%llu|named=%u|tries=%d|textures=%u|gave_up=0", id, unsigned(!p.name.empty()), p.tries, unsigned(p.counted));
    }

    void Step(std::uint64_t now, const abyss_coop::Party& party) {
        bool hosting; Draft local; Suggest own;
        { std::lock_guard<std::mutex> l(mutex_); hosting = hosting_; local = local_; own = own_; }
        Snapshot next; next.party = party;
        if (!party.Valid() || party.count < 2) {
            if (lobby_ && log_) log_("ABYSS_PARTY_ROOM_LEAVE|lobby=%llu", lobby_);
            lobby_ = 0; heardDraftSeen_ = false;
            std::lock_guard<std::mutex> l(mutex_); snap_ = next; return;
        }
        if (party.lobby != lobby_) {
            lobby_ = party.lobby; sentOwn_.clear(); sentDraft_.clear(); published_ = {}; draftAt_ = 0; heardDraftSeen_ = false;
            if (log_) log_("ABYSS_PARTY_ROOM_ENTER|lobby=%llu|owner=%llu|self=%llu|members=%d|role=%s", party.lobby, party.owner, party.self, party.count, abyss_coop::RoleName(party.GetRole()));
        }
        next.ready = true;
        // this player's own wish, pokes and row (the owner's row also rides in its draft)
        const std::string mine = EncodeSuggest(own);
        if (mine != sentOwn_) { api_.setMemberData(api_.mm, party.lobby, SuggestKey, mine.c_str()); sentOwn_ = mine; }
        if (party.self == party.owner) {
            if (hosting && (!local.SameContent(published_) || now >= draftAt_)) {
                if (++seq_ == 0) ++seq_;
                local.seq = seq_;
                const std::string wire = EncodeDraft(local);
                const bool ok = api_.setData(api_.mm, party.lobby, DraftKey, wire.c_str());
                if (log_ && (sentDraft_.empty() || local.open != published_.open || local.answerCount != published_.answerCount))
                    log_("ABYSS_PARTY_ROOM_DRAFT|lobby=%llu|seq=%u|open=%u|focus=%d|answers=%d|set_ok=%u", party.lobby, local.seq, unsigned(local.open), local.focus, local.answerCount, unsigned(ok));
                published_ = local; sentDraft_ = wire; draftAt_ = now + DraftHeartbeatMs;
            }
        } else {
            Draft d;
            if (DecodeDraft(abyss_coop::ReadText(api_.data(api_.mm, party.lobby, DraftKey)), d)) {
                if (!heardDraftSeen_ || d.seq != heardDraft_.seq) draftChangedAt_ = now;
                if (!heardDraftSeen_ && log_) log_("ABYSS_PARTY_ROOM_HOST_SEEN|lobby=%llu|owner=%llu|seq=%u|open=%u", party.lobby, party.owner, d.seq, unsigned(d.open));
                heardDraft_ = d; heardDraftSeen_ = true;
            } else heardDraftSeen_ = false;
            next.draftSeen = heardDraftSeen_; next.draft = heardDraft_;
            next.draftFresh = heardDraftSeen_ && now - draftChangedAt_ < DraftStaleMs;
        }
        std::vector<Picture> fetched;
        for (int i = 0; i < party.count; ++i) {
            const Id id = party.members[i];
            if (id != party.self) {
                const std::string text = abyss_coop::ReadText(api_.memberData(api_.mm, party.lobby, id, SuggestKey));
                Suggest s;
                if (DecodeSuggest(text, s)) { next.suggest[i] = s; next.heard[i] = true; }
                else if (!text.empty() && badRecords_ < 8 && log_) { ++badRecords_; log_("ABYSS_PARTY_ROOM_BAD_RECORD|steam=%llu|bytes=%zu", id, text.size()); }
            }
            Person& p = people_[id];
            Fetch(id, p, now, fetched);
            next.names[i] = p.name;
        }
        std::lock_guard<std::mutex> l(mutex_);
        snap_ = next;
        for (auto& p : fetched) pictures_.push_back(std::move(p));
    }
};
inline Net net;
}  // namespace abyss_party_net
