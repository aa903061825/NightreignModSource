// LAN (局域网兼容层) invitations in game. The emulator's own invite dialog lived in its overlay, which
// stays off (it lost the D3D12 device next to ours); its LOBBY_INVITE is also accepted on arrival
// without asking when that overlay is off. So the ask travels in rich presence instead, and the
// accept goes through RevenantFix's LAN bridge: the same admission and original NRSC join route as
//the launcher's 「加入游戏」.
//   inviter:  eldennr.lan.invite.v1 = "L1|<room>|<room owner>|<target>:<serial>,..."
//   invitee:  eldennr.lan.reply.v1  = "Y1|<inviter>|<serial>|<verdict>[|<error>]"
// Everything here is presentation and intent; peers are untrusted and a bad record is dropped whole.
#pragma once
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>
#include "abyss_party.h"

namespace abyss_lan {
using Id = std::uint64_t;
inline constexpr char InviteKey[] = "eldennr.lan.invite.v1", ReplyKey[] = "eldennr.lan.reply.v1";
inline constexpr int kMaxPeers = 8;            // rows on the invite list
inline constexpr int kMaxTargets = 5;          // open invitations one player keeps at once
inline constexpr int kRoomMax = 6;             // seats 4–6 come from RevenantFix (abyss_party::kMaxMembers)
inline constexpr std::uint64_t kInviteLifeMs = 90000;   // an unanswered invitation lapses after this

enum class Verdict : std::uint8_t { None = 0, Joining = 1, Declined = 2, Joined = 3, Failed = 4 };

struct Invite {   // what an inviter publishes
    Id room{}, owner{};
    std::array<Id, kMaxTargets> target{}; std::array<std::uint32_t, kMaxTargets> serial{}; int count{};
};
struct Reply { Id inviter{}; std::uint32_t serial{}; Verdict verdict{}; std::uint32_t error{}; };

// ---- wire text
inline std::vector<std::string> Split(const std::string& s, char c) {
    std::vector<std::string> out; std::size_t at = 0;
    for (;;) { const auto n = s.find(c, at); out.push_back(s.substr(at, n == std::string::npos ? std::string::npos : n - at)); if (n == std::string::npos) return out; at = n + 1; }
}
inline bool U64(const std::string& t, std::uint64_t& v) {
    if (t.empty() || t.size() > 20) return false;
    for (char ch : t) if (ch < '0' || ch > '9') return false;
    errno = 0; v = std::strtoull(t.c_str(), nullptr, 10); return errno == 0;
}
inline std::string EncodeInvite(const Invite& v) {
    if (!v.count) return {};
    std::string s = "L1|" + std::to_string(v.room) + "|" + std::to_string(v.owner) + "|";
    for (int i = 0; i < v.count; ++i) { if (i) s += ','; s += std::to_string(v.target[i]) + ":" + std::to_string(v.serial[i]); }
    return s;
}
inline bool DecodeInvite(const std::string& s, Invite& out) {
    const auto f = Split(s, '|');
    if (f.size() != 4 || f[0] != "L1") return false;
    Invite v; if (!U64(f[1], v.room) || !v.room || !U64(f[2], v.owner) || !v.owner || f[3].empty()) return false;
    const auto list = Split(f[3], ',');
    if (list.size() > std::size_t(kMaxTargets)) return false;
    for (const auto& item : list) {
        const auto p = Split(item, ':'); std::uint64_t id{}, serial{};
        if (p.size() != 2 || !U64(p[0], id) || !id || !U64(p[1], serial) || !serial || serial > 0xffffffffull) return false;
        v.target[v.count] = id; v.serial[v.count] = std::uint32_t(serial); ++v.count;
    }
    out = v; return true;
}
inline std::uint32_t SerialFor(const Invite& v, Id self) {
    for (int i = 0; i < v.count; ++i) if (v.target[i] == self) return v.serial[i];
    return 0;
}
inline std::string EncodeReply(const Reply& r) {
    if (!r.inviter || !r.serial || r.verdict == Verdict::None) return {};
    std::string s = "Y1|" + std::to_string(r.inviter) + "|" + std::to_string(r.serial) + "|" + std::to_string(int(r.verdict));
    if (r.verdict == Verdict::Failed) s += "|" + std::to_string(r.error);
    return s;
}
inline bool DecodeReply(const std::string& s, Reply& out) {
    const auto f = Split(s, '|');
    if ((f.size() != 4 && f.size() != 5) || f[0] != "Y1") return false;
    Reply r; std::uint64_t serial{}, verdict{}, error{};
    if (!U64(f[1], r.inviter) || !r.inviter || !U64(f[2], serial) || !serial || serial > 0xffffffffull ||
        !U64(f[3], verdict) || verdict < 1 || verdict > 4) return false;
    r.serial = std::uint32_t(serial); r.verdict = Verdict(verdict);
    if (f.size() == 5) { if (r.verdict != Verdict::Failed || !U64(f[4], error) || error > 255) return false; r.error = std::uint32_t(error); }
    else if (r.verdict == Verdict::Failed) return false;
    out = r; return true;
}

// ---- what the screen shows
enum class PeerState : std::uint8_t {
    Online,     // in the game, not in this room: can be invited
    InRoom,     // already in this room
    Inviting,   // asked; waits for the F9 on the other side
    Joining,    // accepted; the game is moving them over
    Declined,
    NoAnswer,   // the invitation lapsed
    Failed,     // accepted but the join did not go through
};
struct Peer {
    abyss_party::Member who;   // id, name, avatar (the party room's Steam strip and picture)
    PeerState state{};
    float left{};              // Inviting: seconds before it lapses
    std::uint32_t error{};     // Failed: the bridge's error
};
// The inviter's list (F10 at the Roundtable).
struct Panel {
    bool lan{};                // LAN compatibility mode with the bridge: the list exists at all
    bool ready{};              // this player has a room to invite into
    int roomCount{};           // players in this room, this player included
    int count{};
    std::array<Peer, kMaxPeers> peers{};
    bool Full() const { return roomCount >= kRoomMax; }
};
// The invitee's card.
enum class CardStage : std::uint8_t { None, Invited, Joining, Joined, Failed };
struct Card {
    CardStage stage{};
    abyss_party::Member from;  // who asked
    std::uint32_t serial{};    // a new serial is a new card
    float left{};              // Invited: seconds before it lapses
    std::uint32_t error{};     // Failed: the bridge's error
};
struct View {
    Panel panel; Card card;
    bool pad{};                // key hints for the device used last
    const char* key = "F9";    // the accept key (the 永夜 invitation's, [Party] invite_key)
};

// Short, plain reasons for a join that did not go through (bridge errors, eldennr::lan::Error),
// and 5 = TimedOut / 6 = Rejected join states folded into 100 + state; then what to do about it.
inline const char* FailText(std::uint32_t e) {
    switch (e) {
    case 1: return "游戏还没准备好";
    case 2: return "你们的联机方式不一样";
    case 3: return "上一次加入还没结束";
    case 4: case 7: return "对方的房间变了";
    case 8: return "你还在远征里";
    case 9: case 105: return "一分钟内没能进去";
    case 200: return "对方已经不在这个房间了";
    default: return "游戏没接受这次加入";
    }
}
inline const char* FailHint(std::uint32_t e) {
    switch (e) {
    case 1: return "进圆桌后再试一次";
    case 2: return "两边都从启动器选局域网联机再试";
    case 3: return "稍等一下再试";
    case 4: case 7: case 200: return "请对方重新邀请你";
    case 8: return "回到圆桌后再接受";
    default: return "邀请还在，可以再试一次";
    }
}
}  // namespace abyss_lan
