// 局内队友 uses reliable Steam P2P channel 19825 (19824 = 罪人联机, 19823 = Abyss).
// The room = the Abyss party export the 罪人联机 reads (sinner_invasion::coop::party). Included inside namespace relic_sys,
// after the engine / 据点 modules. Messages (version 2, one header each):
//   装备  every 3 s and at once on change: the hero, its active vessel (six relics + 核心遗物), the two switches (自制遗物失效,
// 非常规遗物失效), the run id (RelicRunSave.inc) and the run's mode / depth (a member settles by the owner's,
//         see RunInfo below). Each machine checks every teammate's relic with Legal() and its
//         socket (bad bit per socket = 非常规; 自制 = the relic's own flag) and hands the list to Abyss (EldenNR_RelicPeersV1).
// The room's switches = the owner's  , this machine's when alone,
//         when it is the owner or while the owner is silent; fixed from 出击 to the hub (RelicSystem.h legalHold).
//   击杀  a 强敌 / 夜晚首领 / 群体首领的成员 died near this machine (actor loaded): kind + rune base, to everyone. A teammate who got the same
// kill as a far one pays it up to the 强敌 rate (eng::MatchFar; 猎首).
//   据点  a member -> the owner: the instances it saw cleared (bit = unit x 10 + instance); the owner counts each once and sends
// everyone the counted set every 2 s and on change. Owner silent = count locally.
//  天赋树 every 5 s and at once on change: the blob Abyss hands
//         over (EldenNR_TreeShareV1, its tree_share.h; Core never reads it), back to Abyss as EldenNR_TreePeersV1. Older Cores
//         drop it (unknown type; past their receive buffer).
//  潜在能力十张 (AbilityBatch10.inc): TRescue = type 10 (指巫女 / 协力)
namespace morgott { inline bool Take(std::uint64_t,const U8*,int,ULONGLONG) noexcept; }
namespace hawk { inline bool Take(std::uint64_t,const U8*,int,ULONGLONG) noexcept; }
namespace general_v1 { inline void Mirror(UP) noexcept; inline bool Receive(std::uint64_t,const U8*,int,ULONGLONG) noexcept; }
namespace ph {
 inline bool Take(std::uint64_t,const U8*,int,ULONGLONG) noexcept;
 inline void Network(const sinner_invasion::coop::PartyV1&,ULONGLONG) noexcept;
 inline void Alone() noexcept;
}
namespace ab10 { bool PeerTake(std::uint64_t from, const U8* buf, int n) noexcept; void PeerTick(const sinner_invasion::coop::PartyV1& p, ULONGLONG now) noexcept; }
} // namespace relic_sys (temp close for recluse_tree decl)
namespace blind_sword { inline bool Take(std::uint64_t,const U8*,int) noexcept; }
namespace recluse_tree { bool PeerTake(std::uint64_t from, const U8* buf, int n) noexcept; void PeerTick(const sinner_invasion::coop::PartyV1& p, ULONGLONG now) noexcept; }
// 流浪商人 (WeaponSell.h): type 13 = quest, guard setting and 放行; 26 = waiting sales and shares. Scope peer state before receiving a new room.
namespace weapon_sell { bool PeerTake(std::uint64_t from, const U8* buf, int n) noexcept; void PeerTick(const sinner_invasion::coop::PartyV1& p, ULONGLONG now) noexcept; void PeerRoom(const sinner_invasion::coop::PartyV1& p) noexcept; }
// 队友骑大狗 (BeastRide.inc): types 19 (a rider) and 20 (a beast's seats)
namespace beast_ride { bool PeerTake(std::uint64_t from, const U8* buf, int n) noexcept; void PeerTick(const sinner_invasion::coop::PartyV1& p, ULONGLONG now) noexcept; }
namespace relic_sys {
namespace peers {
namespace C = sinner_invasion::coop;
using Id = std::uint64_t;
inline constexpr int Channel = 19825;
inline constexpr U32 Magic = 0x31504C52u;   // "RLP1"
inline constexpr U8 Version = 2;
enum Type : U8 { TLoadout = 1, TKill = 2, TSeen = 3, TCounted = 4, TBuffs = 5, TStats = 6, TTree = 8, TRows = 9, THawk = 14, TAncestral = 15, TPlayerHero = 18, TStyle = 21, TBlindSword = 22, TMorgott = 23, TPacks = 80 };   // v27 TStats,  TTree,  TRows (7 = the tree line's TAid): older Cores drop them
inline constexpr ULONGLONG TickMs = 100, EveryMs = 3000, MaskMs = 2000, StaleMs = 15000, AcceptMs = 1000, StatsMs = 60000, TreeEveryMs = 5000;
// the last row needs only its own bits, so the 塔之镇 row fits in the length older Cores send and take (they drop another
// length, and a member would then count no 据点 at all); they never look at its bits
inline constexpr U32 kMaskBytes = ((outpost::kN - 1) * 10 + outpost::kUnits[outpost::kN - 1].inst + 7) / 8;
static_assert(kMaskBytes == 147);
#pragma pack(push, 1)
struct Head { U32 magic; U8 version, type, pad[2]; U32 seq; Id lobby, self; };
struct Loadout { Head h; U8 hero, has, legal, info; U32 run; Rec rec[kSlots]; };   // info: PackRun (older Cores send 0)
struct Kill { Head h; U8 kind, pad[3]; float base; U32 run; };
struct Mask { Head h; U32 run; U8 bits[kMaskBytes]; };
struct Buffs { Head h; std::uint64_t bits; };
struct StatsMsg { Head h; U8 level, hero, pad[2]; std::uint16_t base[8], total[8]; };
struct StyleMsg { Head h; U8 level[::style::Count]; };   // how the sender fights this run (StyleLean.h), 0..100 each; h.pad[0] its picked categories, h.pad[1] 1 = 执行者's 大狗嚼嚼嚼 too (older Cores send 0 and ignore them); level[Jump] kJumpSent = 跳跃攻击 is picked
struct TreeMsg { Head h; U32 size; U8 blob[relic_api::kTreeBlob]; };   // sent as 32 + size bytes
struct RowEnt { U32 id; U8 n; };   // nodes of id on the sender's (bits 0-6), bit 7 kRemoveOnly
struct RowsMsg { Head h; std::uint16_t n, pad; RowEnt e[rowsync::kMax]; };   // sent as 32 + 5 n bytes, ids ascending
#pragma pack(pop)
static_assert(sizeof(Head) == 28 && sizeof(Loadout) == 36 + kSlots * sizeof(Rec) && sizeof(Kill) == 40 && sizeof(Buffs) == 36);
static_assert(sizeof(TreeMsg) == 32 + relic_api::kTreeBlob && sizeof(TreeMsg) >= sizeof(Loadout));
inline constexpr U32 kTreeHead = U32(sizeof(TreeMsg) - relic_api::kTreeBlob);
static_assert(sizeof(RowEnt) == 5 && sizeof(RowsMsg) == 32 + 5 * rowsync::kMax);
inline constexpr U32 kRowsHead = U32(sizeof(RowsMsg) - sizeof(RowEnt) * rowsync::kMax);
inline constexpr std::size_t kRecordMax = 36 + 11 * 384;   // 记录: RunRecord.inc's PeerMsg (checked there)
inline constexpr std::size_t kRecvMax = std::max({sizeof(TreeMsg), sizeof(RowsMsg), kRecordMax});

// the game's steam_api64 (same calls as SinnerCoop.h's Steam, on this channel)
struct Net {
    using Identity = C::Steam::Identity; using Prefix = C::Steam::Prefix;
    void* messages{}; int(__cdecl* send)(void*, const Identity*, const void*, U32, int, int){}; int(__cdecl* receive)(void*, int, void**, int){};
    bool(__cdecl* accept)(void*, const Identity*){}; void(__cdecl* release)(void*){};
    void* legacy{}; bool(__cdecl* legacySend)(void*, Id, const void*, U32, int, int){}; bool(__cdecl* available)(void*, U32*, int){};
    bool(__cdecl* read)(void*, void*, U32, U32*, Id*, int){}; bool(__cdecl* legacyAccept)(void*, Id){};
    ULONGLONG retryAt{}; bool logged{};
    bool Modern() const noexcept { return messages && send && receive && accept && release; }
    bool Legacy() const noexcept { return legacy && legacySend && available && read && legacyAccept; }
    bool Ready() const noexcept { return Modern() || Legacy(); }
    template <class F> static F Get(HMODULE m, const char* n) noexcept { return reinterpret_cast<F>(GetProcAddress(m, n)); }
    bool Bind(ULONGLONG now) noexcept {
        if (Ready()) return true; if (now < retryAt) return false; retryAt = now + 5000;
        const HMODULE m = GetModuleHandleW(L"steam_api64.dll"); if (!m) return false;
        __try {
            if (auto g = Get<void*(__cdecl*)()>(m, "SteamAPI_SteamNetworkingMessages_SteamAPI_v002")) messages = g();
            send = Get<decltype(send)>(m, "SteamAPI_ISteamNetworkingMessages_SendMessageToUser"); receive = Get<decltype(receive)>(m, "SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel");
            accept = Get<decltype(accept)>(m, "SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser"); release = Get<decltype(release)>(m, "SteamAPI_SteamNetworkingMessage_t_Release");
            if (auto g = Get<void*(__cdecl*)()>(m, "SteamAPI_SteamNetworking_v006")) legacy = g();
            legacySend = Get<decltype(legacySend)>(m, "SteamAPI_ISteamNetworking_SendP2PPacket"); available = Get<decltype(available)>(m, "SteamAPI_ISteamNetworking_IsP2PPacketAvailable");
            read = Get<decltype(read)>(m, "SteamAPI_ISteamNetworking_ReadP2PPacket"); legacyAccept = Get<decltype(legacyAccept)>(m, "SteamAPI_ISteamNetworking_AcceptP2PSessionWithUser");
        } __except (EXCEPTION_EXECUTE_HANDLER) { messages = legacy = nullptr; }
        if (Ready() && !logged) { logged = true; Log("RELIC_PEERS_P2P|channel=%d|messages=%u|legacy=%u", Channel, unsigned(Modern()), unsigned(Legacy())); }
        return Ready();
    }
    bool Send(Id peer, const void* data, U32 size) noexcept {
        bool ok = false;
        __try {
            if (Modern()) { Identity id; id.steam = peer; ok = send(messages, &id, data, size, 8, Channel) == 1; }   // 8 = reliable
            if (Legacy()) ok = legacySend(legacy, peer, data, size, 2, Channel) || ok;                              // 2 = reliable
        } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
        return ok;
    }
    void Accept(Id peer) noexcept {
        __try { if (Modern()) { Identity id; id.steam = peer; (void)accept(messages, &id); } if (Legacy()) (void)legacyAccept(legacy, peer); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    int Receive(Id& from, void* buffer, U32 capacity) noexcept {   // bytes; 0 none; -1 broken / oversized (dropped)
        if (Modern()) {
            void* message = nullptr; int n = 0;
            __try { n = receive(messages, Channel, &message, 1); } __except (EXCEPTION_EXECUTE_HANDLER) { n = -1; }
            if (n == 1 && message) {
                int bytes = -1;
                __try { const auto& p = *static_cast<const Prefix*>(message);
                    if (p.data && p.bytes > 0 && U32(p.bytes) <= capacity && p.peer.type == 16 && p.peer.size == 8) { memcpy(buffer, p.data, std::size_t(p.bytes)); from = p.peer.steam; bytes = p.bytes; }
                    release(message); } __except (EXCEPTION_EXECUTE_HANDLER) { bytes = -1; }
                return bytes;
            }
        }
        if (Legacy()) {
            __try {
                U32 size = 0; if (!available(legacy, &size, Channel)) return 0;
                U32 got = 0; Id sender = 0; static U8 sink[4096];
                if (size > capacity) { (void)read(legacy, sink, sizeof sink, &got, &sender, Channel); return -1; }
                if (!read(legacy, buffer, capacity, &got, &sender, Channel) || got != size) return -1;
                from = sender; return int(got);
            } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
        }
        return 0;
    }
};

// Old readers ignore the two reserved bytes in Loadout::h.
inline constexpr U8 PlaceVersion=0xD1;
inline bool placeReady{};
struct Mate { Id steam{}; ULONGLONG at{}; U32 seq{}, bad{0xFFu}, run{}; U8 legal{}, info{}, weaponStage{}; relic_api::Peer p{}; bool hasStats{}; relic_api::Stats st{}; U8 bow{}; bool sword{}; bool hasStyle{}; U8 style[::style::Count]{}, pick{}; bool placeV1{}; };   // bow: StatsMsg pad[0]; sword: pad[1]
inline SRWLOCK lock = SRWLOCK_INIT;   // mates: the game thread writes, Abyss reads
inline Mate mates[5]{};
inline U32 mateN{};
inline relic_api::Stats ownSt{}; inline bool ownOk{};   // 能力值: this player's (game thread writes under lock, Abyss reads)
//  天赋树: the teammates' (game thread writes, Abyss reads) and this player's (Abyss writes, the game thread sends; gen
// moves on each change, 0 = Abyss never handed one: an older Abyss, nothing sent)
struct TreeMate { Id steam{}; ULONGLONG at{}; relic_api::TreePeer p{}; };
inline TreeMate trees[5]{};
inline U32 treeN{};
inline U8 ownTree[relic_api::kTreeBlob]{};
inline U32 ownTreeN{}, ownTreeGen{};
struct State {
    Net net; Id lobby{}, owner{}; ULONGLONG tickAt{}, sentAt{}, maskAt{}, acceptAt{}, statsAt{};
    U32 seq{}, sig{}, kseq{}, maskSig{}, sent{}, failed{}, got{}, dropped{}, kills{}, heard{};
    U32 run{};          // this run's id (0 = not known yet; RelicRunSave.inc)
    U8 info{};          // this run's mode / depth as sent (PackRun; RelicSystem sets it every tick)
    bool member{};      // a member whose owner's Core answers
    std::uint64_t buffBits{}; U32 bseq{}, buffPuts{}, buffTakes{}; ULONGLONG buffAt{}, scanAt{}; U8 rosterAbi{2};   // 天赋树效果 (Mirror below)
    ULONGLONG ownAt{}, statsSentAt{}; U32 statsSig{}, statsLogs{};   // 能力值
    ULONGLONG styleAt{}; U32 styleSig{}, styleLogs{};                 // 潜在能力倾向
    ULONGLONG treeAt{}; U32 treeGen{}, treeSeq{};                     // 天赋树
    ULONGLONG rowsAt{}, rowsCountAt{}; U32 rowsSig{}, rseq{}, rowsSent{}, rowsTakes{}, rowsPuts{}, rowsLogs{}, rowsBad{}; U8 rowsAbi{2};   // 队友副本对齐
};
inline State s{};

// 天赋树效果. The buff rows c0000.hks holds on the local 送葬者
// for the tree are local-only rows (isDisableNetSync): the game sends a player's added effects to the room only for synced
// rows (0x3C80A0 -> 0x51B920) and never a removal, so a teammate's copy of us never had them. Each machine sends which of
// these its own player has (on change, and every 2 s); the others put exactly those on their copy of that player (0x3C80A0
// refuses a remote player only synced rows) and take off what it no longer has. c0000.hks runs none of the tree logic for a
// copy (NCUTFormTick, local player only), so nothing there clears them. the seven held rows that were synced (骨矛血焰／
// 圣附魔 5 s, 背水／迅捷 30 s) lingered on teammates' copies until they ran out; the regulation (reg/t4) makes them local-only
// too and they are mirrored like the rest.
namespace SN = sinner_native;
inline constexpr std::array<int, 36> kMirror{
    1260055, 1260057,                                                                            // 血之狂热, 放血
    1260064, 1260065, 1260066, 1260067, 1260068, 1260069, 1260070, 1260071, 1260072, 1260073,   // 孤注一掷
    1260090, 1260093, 1260094,                                                                   // 薄冰稳固, 琉璃觉醒
    1260126, 1260127, 1260128, 1260129, 1260130, 1260131,                                        // 蓄力重击 势如破竹 磐石 圣槌 不祥重压
    1260146, 1260151, 1260152, 1260160,                                                          // 圣槌（猩红）, 锋芒, 速战, 不祥圣咏
    1260230, 1260231, 1260232,                                                                   // 强化玻璃恍惚 3 / 2 / 1 层
    1260083, 1260259, 1260262, 1260263,                                                          // 骨矛血焰 ×2, 骨矛圣附魔 ×2
    1260092, 1260154, 1260167,                                                                   // 镜水, 迅步 ×2 (NCUTSwiftTick reads 1260154)
    1263676};                                                                                    // 隐士: 血棘爆发特效 (1263669 走原生同步)
// Two untagged local-only incantation boosts absent from kMirror. Send their presence
// only for this card. A copy only cleans up rows it actually put on for this purpose.
inline constexpr U32 oathOnly[]{1260159, 1260166};
static_assert(kMirror.size() + std::size(oathOnly) <= 64);
inline constexpr ULONGLONG BuffEveryMs = 2000, ScanMs = 1000;
struct Copy { Id steam{}; std::uint64_t bits{}; U32 seq{}; ULONGLONG at{}; UP actor{}; std::uint64_t handle{};
    all_knowing::Watch oath{}; U8 mirrored{};
};
inline Copy copies[5]{};
inline std::uint64_t OwnBuffs() noexcept {
    const UP me = LocalPlayer(); if (!me) return 0;
    std::uint64_t bits = 0;
    for (std::size_t i = 0; i < kMirror.size(); ++i) if (SN::HasEffect(me, U32(kMirror[i]))) bits |= std::uint64_t{1} << i;
    if (all_knowing::enabled && HasAbility(me, all_knowing::Card)) {
        for (size_t i = 0; i < std::size(oathOnly); ++i)
            if (SN::HasEffect(me, oathOnly[i])) bits |= std::uint64_t{1} << (kMirror.size() + i);
    }
    return bits;
}
inline void TakeBuffs(Id from, const Buffs& m, ULONGLONG now) noexcept {
    Copy* c = nullptr; Copy* slot = nullptr;
    for (auto& x : copies) { if (x.steam == from) c = &x; else if (!x.steam && !slot) slot = &x; }
    if (!c) { if (!slot) return; c = slot; *c = Copy{}; c->steam = from; s.scanAt = 0; }
    else if (c->at && static_cast<std::int32_t>(m.h.seq - c->seq) < 0) return;   // an older one late (both Steam APIs)
    if (!c->at || c->bits != m.bits) Log("RELIC_PEER_BUFFS|from=%llx|seq=%u|bits=%016llx", from, m.h.seq, m.bits);
    c->bits = m.bits; c->seq = m.h.seq; c->at = now;
}
inline bool Here(UP world, const Copy& c) noexcept {
    __try { return c.actor && SN::Resolve(world, c.handle) == c.actor; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool PutOn(UP chr, int id) noexcept {
    __try { SN::ApplyEffect(chr, U32(id)); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// 能力值: what this player's status page shows =
// the level's (PlayerGameData +0x68 level; +0x34.. the eight HeroStatusParam gives, SetLevel 0x209E20) + what its active
// effects add (SpEffectParam s8 add*Status at +0x31E..+0x326: 生命力 集中力 耐力 [体力, unused] 力气 灵巧 智力 信仰 感应;
// offsets from the NR schema, stateInfo +0x156 checks out with Present()). Read on the game thread every 0.5 s; sent to the
// room on change and every 3 s; Abyss's 查看 shows everyone's (EldenNR_RelicStatsV1).
inline constexpr std::uint16_t kAddAt[8] = {0x31E, 0x31F, 0x320, 0x322, 0x323, 0x324, 0x325, 0x326};
inline bool OwnStats(relic_api::Stats& o) noexcept {
    o = relic_api::Stats{};
    const UP pg = PlayerData(), me = LocalPlayer();
    if (!pg || !me) return false;
    int add[8]{};
    __try {
        const int lv = Read<int>(pg + 0x68, -1);
        if (lv <= 0 || lv > 255) return false;
        o.level = static_cast<U8>(lv);
        for (int k = 0; k < 8; ++k) { const int v = Read<int>(pg + 0x34 + 4 * k, -1); if (v < 0 || v > 999) return false; o.base[k] = static_cast<std::uint16_t>(v); }
        const UP m = Read<UP>(me + 0x190);
        if (m && Read<UP>(m + 0x10) == me) {
            unsigned guard = 0;
            for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
                if (Read<U32>(node + 0x68) & 0x80000003u) continue;   // active ones only (Present's test)
                const UP row = Read<UP>(node); if (!row) continue;
                for (int k = 0; k < 8; ++k) add[k] += Read<std::int8_t>(row + kAddAt[k]);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    const int hero = Hero(); o.hero = hero >= 0 ? static_cast<U8>(hero) : 0xFF;
    for (int k = 0; k < 8; ++k) o.total[k] = static_cast<std::uint16_t>(std::clamp(int(o.base[k]) + add[k], 0, 999));
    all_knowing::ForReader(me, pg, o.total[5], o.total[6]);
    return true;
}
inline void TakeStats(Id from, const StatsMsg& m) noexcept {
    AcquireSRWLockExclusive(&lock);
    for (U32 i = 0; i < mateN; ++i) {
        if (mates[i].steam != from) continue;
        relic_api::Stats& t = mates[i].st;
        const bool changed = !mates[i].hasStats || t.level != m.level || memcmp(t.total, m.total, sizeof t.total) != 0;
        t = relic_api::Stats{}; t.steam = from; t.level = m.level; t.hero = m.hero;
        memcpy(t.base, m.base, sizeof t.base); memcpy(t.total, m.total, sizeof t.total);
        mates[i].hasStats = true; mates[i].bow = m.pad[0] <= 100 ? m.pad[0] : 0;
        const bool sword = m.pad[1] == 1, turned = mates[i].sword != sword; mates[i].sword = sword;
        ReleaseSRWLockExclusive(&lock);
        if (turned) Log("DRAW_SWORD_PEER|from=%llx|qualified=%u", from, unsigned(sword));
        if (changed && s.statsLogs < 400) { ++s.statsLogs; Log("RELIC_PEER_STATS|from=%llx|lv=%u|%u,%u,%u,%u,%u,%u,%u,%u", from, unsigned(m.level), m.total[0], m.total[1], m.total[2], m.total[3], m.total[4], m.total[5], m.total[6], m.total[7]); }
        return;
    }
    ReleaseSRWLockExclusive(&lock);   // not on the list yet: its next one (every 3 s) lands after its loadout
}
inline void TakeStyle(Id from, const StyleMsg& m) noexcept {
    for (const U8 v : m.level) if (v > 100) { ++s.dropped; return; }
    U8 pick = ::style::PickMask(m.h.pad[0], m.h.pad[1]), level[::style::Count]; memcpy(level, m.level, sizeof level);
    if (level[::style::Jump] == ::style::kJumpSent) { level[::style::Jump] = 0; pick |= ::style::kPickJump; }
    AcquireSRWLockExclusive(&lock);
    for (U32 i = 0; i < mateN; ++i) {
        if (mates[i].steam != from) continue;
        const bool changed = !mates[i].hasStyle || mates[i].pick != pick || memcmp(mates[i].style, level, sizeof level) != 0;
        memcpy(mates[i].style, level, sizeof level); mates[i].pick = pick; mates[i].hasStyle = true;
        ReleaseSRWLockExclusive(&lock);
        if (changed && s.styleLogs < 200) {
            ++s.styleLogs; ::style::Level l; memcpy(l.v, level, sizeof l.v); l.pick = pick; char text[240]; ::style::Print(text, sizeof text, l);
            Log("RELIC_PEER_STYLE|from=%llx|level=%s", from, text);
        }
        return;
    }
    ReleaseSRWLockExclusive(&lock);
}
// a teammate's levels as its Core sent them; false = none heard (an older Core): no lean for it
bool RecipientStyle(UP actor, U8* out, U8& pick) noexcept {
    const bool abi = s.rosterAbi == 1 || (s.rosterAbi == 2 && SN::RosterAbi());
    const Id steam = actor && abi ? SN::SteamOf(actor) : 0;
    if (!steam) return false;
    bool ok = false;
    AcquireSRWLockShared(&lock);
    for (U32 i = 0; i < mateN && !ok; ++i) if (mates[i].steam == steam && mates[i].hasStyle) { memcpy(out, mates[i].style, ::style::Count); pick = mates[i].pick; ok = true; }
    ReleaseSRWLockShared(&lock);
    return ok;
}
// 亮出你的剑 : this player may be offered it / a teammate may, as its Core sent it. An older Core sends 0: not offered.
inline U8 OwnSword() noexcept { return ::draw_sword::Snapshot().Qualified() && !::reward_eligibility::Has(LocalPlayer(), ::draw_sword::Card) ? 1 : 0; }
bool RecipientSword(UP actor) noexcept {
    const bool abi = s.rosterAbi == 1 || (s.rosterAbi == 2 && SN::RosterAbi());
    const Id steam = actor && abi ? SN::SteamOf(actor) : 0;
    if (!steam) return false;
    bool ok = false;
    AcquireSRWLockShared(&lock);
    for (U32 i = 0; i < mateN && !ok; ++i) ok = mates[i].steam == steam && mates[i].sword;
    ReleaseSRWLockShared(&lock);
    return ok;
}
inline void OwnStatsTick(ULONGLONG now) noexcept {
    if (now - s.ownAt < 500) return; s.ownAt = now;
    relic_api::Stats o; const bool ok = OwnStats(o);
    AcquireSRWLockExclusive(&lock);
    const bool changed = ok != ownOk || (ok && (o.level != ownSt.level || memcmp(o.base, ownSt.base, sizeof o.base) != 0 || memcmp(o.total, ownSt.total, sizeof o.total) != 0));
    ownSt = o; ownOk = ok;
    ReleaseSRWLockExclusive(&lock);
    if (changed && ok && s.statsLogs < 400) {
        ++s.statsLogs;
        Log("RELIC_STATS|lv=%u|hero=%u|base=%u,%u,%u,%u,%u,%u,%u,%u|total=%u,%u,%u,%u,%u,%u,%u,%u", unsigned(o.level), unsigned(o.hero),
            o.base[0], o.base[1], o.base[2], o.base[3], o.base[4], o.base[5], o.base[6], o.base[7],
            o.total[0], o.total[1], o.total[2], o.total[3], o.total[4], o.total[5], o.total[6], o.total[7]);
    }
}
inline U32 Hash(const void* p, std::size_t n) noexcept { U32 h = 2166136261u; for (std::size_t i = 0; i < n; ++i) h = (h ^ static_cast<const U8*>(p)[i]) * 16777619u; return h; }
// a teammate's socket: the relic passes Legal() and sits in its kind of socket (自制 ones too: 自制 / 非常规自制)
inline U8 Check(const Loadout& m) noexcept {
    U8 bad = 0;
    for (int k = 0; k < kSlots; ++k) {
        if (!((m.has >> k) & 1)) continue;
        const Rec& r = m.rec[k];
        if (bool(r.core) != (k == kCoreSlot) || !Legal(r)) bad |= U8(1u << k);
    }
    return bad;
}
inline void Clear() noexcept { AcquireSRWLockExclusive(&lock); mateN = 0; treeN = 0; ReleaseSRWLockExclusive(&lock); ::run_record::PeerClear(); }
inline Head Make(Type t, const C::PartyV1& p, U32 seq) noexcept { Head h{}; h.magic = Magic; h.version = Version; h.type = t; h.seq = seq; h.lobby = p.lobby; h.self = p.self; return h; }
inline void SendAll(const C::PartyV1& p, const void* m, U32 n) noexcept {
    for (U32 i = 0; i < p.count && i < 6; ++i) if (p.members[i] && p.members[i] != p.self) { if (s.net.Send(p.members[i], m, n)) ++s.sent; else ++s.failed; }
}
#include "PackPeers.inc"
inline void Take(Id from, const Loadout& m, ULONGLONG now) noexcept {
    const U8 bad = Check(m);
    AcquireSRWLockExclusive(&lock);
    U32 i = 0; while (i < mateN && mates[i].steam != from) ++i;
    if (i == mateN) { if (mateN >= 5) { ReleaseSRWLockExclusive(&lock); return; } mates[mateN++] = Mate{}; mates[i].steam = from; }
    Mate& x = mates[i];
    const bool fresh = !x.at, older = !fresh && static_cast<std::int32_t>(m.h.seq - x.seq) < 0;
    if (older) { ReleaseSRWLockExclusive(&lock); return; }   // both Steam APIs carry each message: an older one late
    const U8 legal = static_cast<U8>(m.legal & 3);   // a Core sends 0 / 1: its one switch = 非常规
    const bool changed = fresh || m.h.seq != x.seq || legal != x.legal;
    // Bits 2..3 in the loadout rule byte: none / up to purple / all.
    x.weaponStage = static_cast<U8>((m.legal >> 2) & 3);
    x.placeV1=m.h.pad[0]==PlaceVersion && m.h.pad[1]==1;
    x.at = now; x.seq = m.h.seq; x.run = m.run; x.legal = legal; x.info = m.info;
    x.p.steam = from; x.p.seq = m.h.seq; x.p.hero = m.hero < kHeroes ? m.hero : 0xFF; x.p.has = m.has; x.p.bad = bad; x.p.legal = legal;
    for (int k = 0; k < kSlots; ++k) x.p.rec[k] = ((m.has >> k) & 1) ? m.rec[k] : Rec{};
    const U32 lastBad = x.bad; x.bad = bad;
    ReleaseSRWLockExclusive(&lock);
    if (changed || bad != lastBad) Log("RELIC_PEER|from=%llx|seq=%u|hero=%u|has=%02x|bad=%02x|legal=%u|run=%08x", from, m.h.seq, unsigned(m.hero), unsigned(m.has), unsigned(bad), unsigned(m.legal), m.run);
}
// 天赋树: Abyss (its present thread) hands over this player's, as it is now
inline void ShareTree(const void* blob, U32 size) noexcept {
    if (size > relic_api::kTreeBlob || (size && !blob)) return;
    AcquireSRWLockExclusive(&lock);
    __try {
        if (!ownTreeGen || size != ownTreeN || (size && memcmp(ownTree, blob, size) != 0)) { if (size) memcpy(ownTree, blob, size); ownTreeN = size; ++ownTreeGen; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    ReleaseSRWLockExclusive(&lock);
}
inline void TakeTree(Id from, const TreeMsg& m, ULONGLONG now) noexcept {
    AcquireSRWLockExclusive(&lock);
    U32 i = 0; while (i < treeN && trees[i].steam != from) ++i;
    if (i == treeN) { if (treeN >= 5) { ReleaseSRWLockExclusive(&lock); return; } trees[treeN++] = TreeMate{}; trees[i].steam = from; }
    TreeMate& x = trees[i];
    const bool fresh = !x.at;
    if (!fresh && static_cast<std::int32_t>(m.h.seq - x.p.seq) < 0) { ReleaseSRWLockExclusive(&lock); return; }   // both Steam APIs: an older one late
    const bool changed = fresh || m.h.seq != x.p.seq;
    x.at = now; x.p.steam = from; x.p.seq = m.h.seq; x.p.size = m.size;
    memcpy(x.p.blob, m.blob, m.size);
    ReleaseSRWLockExclusive(&lock);
    if (changed) Log("RELIC_PEER_TREE|from=%llx|seq=%u|size=%u", from, m.h.seq, m.size);
}
// what we have on now (the hero we play, its active vessel)
inline U8 WeaponStage(U32 spins) noexcept { return spins >= 6 ? 2 : spins >= 3 ? 1 : 0; }
inline U8 LoadoutRules() noexcept {
    const U8 flags = static_cast<U8>(legalLocal.load() & 3);
    if (!eng::on.load(std::memory_order_acquire) || eng::cur.e != eng::Gamble) return flags;
    return static_cast<U8>(flags | (WeaponStage(::lottery::runSpins.load()) << 2));
}
inline Loadout Own(const C::PartyV1& p) noexcept {
    Loadout m{}; m.h = Make(TLoadout, p, 0);
    const int hero = Hero(); m.hero = hero >= 0 ? U8(hero) : 0xFF;
    m.legal = LoadoutRules(); m.run = runsave::PublishedRun(); m.info = s.info;
    if(placeReady&&p.owner==p.self&&m.run&&SN::RosterAbi()){m.h.pad[0]=PlaceVersion;m.h.pad[1]=1;}
    if (hero >= 0) {
        Shared l;
        const U32* e = store.equip[hero][store.active[hero] % kVessels];
        for (int k = 0; k < kSlots; ++k) if (const Rec* r = Find(e[k])) { m.rec[k] = *r; m.rec[k].flags = static_cast<U8>(r->flags & relic_api::FlagMade); m.has |= U8(1u << k); }
    }
    return m;
}
#include "StyleRelics.inc"   //  潜在能力倾向: the styles our relics name
// 据点 sets as bits (unit x 10 + instance)
inline void ToBits(const std::uint16_t* m, U8* bits) noexcept {
    memset(bits, 0, kMaskBytes);
    for (U32 u = 0; u < outpost::kN; ++u) for (int i = 0; i < outpost::kUnits[u].inst; ++i) if (m[u] >> i & 1) { const U32 b = u * 10 + static_cast<U32>(i); bits[b >> 3] = static_cast<U8>(bits[b >> 3] | 1u << (b & 7)); }
}
inline void CountBits(const U8* bits, const char* by) noexcept {
    for (U32 u = 0; u < outpost::kN; ++u) for (int i = 0; i < outpost::kUnits[u].inst; ++i) { const U32 b = u * 10 + static_cast<U32>(i); if (bits[b >> 3] >> (b & 7) & 1) outpost::Count(u, i, by); }
}
inline bool OwnerAnswers(Id owner, ULONGLONG now) noexcept {
    AcquireSRWLockShared(&lock);
    bool ok = false; for (U32 i = 0; i < mateN; ++i) ok |= mates[i].steam == owner && now - mates[i].at <= StaleMs;
    ReleaseSRWLockShared(&lock);
    return ok;
}
// 结算. Abyss tells Core the
// mode / depth only at the hub (relic_ui Pump), and a member learns the room's 深渊 from the owner after the run starts, so a
// member's run kept 普通 0. 0 unknown, 1 普通, 2..7 深夜 0..5, 8..107 深渊 0..99.
inline U8 PackRun(int mode, int level) noexcept {
    if (mode == 2) return static_cast<U8>(8 + (level < 0 ? 0 : level > 99 ? 99 : level));
    if (mode == 1) return static_cast<U8>(2 + (level < 0 ? 0 : level > 5 ? 5 : level));
    return 1;
}
// a member in the owner's run: the owner's mode / depth
inline bool OwnerRunInfo(int& mode, int& level) noexcept {
    if (!s.member || !s.run) return false;
    AcquireSRWLockShared(&lock);
    U8 v = 0; for (U32 i = 0; i < mateN; ++i) if (mates[i].steam == s.owner && mates[i].run == s.run) v = mates[i].info;
    ReleaseSRWLockShared(&lock);
    if (v == 1) { mode = 0; level = 0; return true; }
    if (v >= 2 && v <= 7) { mode = 1; level = v - 2; return true; }
    if (v >= 8 && v <= 107) { mode = 2; level = v - 8; return true; }
    return false;
}
inline U32 OwnerRun(Id owner) noexcept {
    AcquireSRWLockShared(&lock);
    U32 r = 0; for (U32 i = 0; i < mateN; ++i) if (mates[i].steam == owner) r = mates[i].run;
    ReleaseSRWLockShared(&lock);
    return r;
}
// 队友副本对齐 (RelicSystem.h rowsync): each machine sends how many nodes its player has of every id Core put on,
// took off or wants on it, and of every copy_row_watch row (c0000.hks clears those only here, or under HKS state a copy
// doesn't share) it has had lately (on change, and every 2 s); the others make their copy of that player match:
//   more on the copy : the extra nodes come off (the game never sends a removal);
//   none on the copy : one goes on with the game's own "received" add 0x3C8A40, as a peer's send would (rows that outlive the
//                      roundtable -> run load are not sent again, and Abyss's 出击 rows go on with that add, never sent).
//                      Core's rows only: the copy's own c0000.hks may clear a watch row again, and some carry music / vfx.
// Only synced rows count on either side (a local-only row on a copy is that machine's own, e.g. 天赋树效果 above). A mismatch
// is acted on once it has held for RowsGraceMs with the copy's count unchanged: the game's add can arrive before the list
// that has it, and a list can arrive before the game's add.
inline constexpr ULONGLONG RowsEveryMs = 2000, RowsCountMs = 250, RowsGraceMs = 4000;
inline constexpr U8 kNoSync = 0x10, kPutTries = 3;   // SpEffectParam +0x259 bit 4, isDisableNetSync
inline constexpr U8 kRemoveOnly = 0x80, kCountMask = 0x7F;   // RowEnt.n: a copy_row_watch row (c0000.hks) is never put on
struct RowCopy { Id steam{}; U32 seq{}; ULONGLONG at{}, checkAt{}; U32 n{}; RowEnt e[rowsync::kMax]{}; ULONGLONG since[rowsync::kMax]{}; U8 seen[rowsync::kMax]{}, tries[rowsync::kMax]{}; };
inline RowCopy rowCopies[5]{};
inline RowsMsg ownRows{};   // game thread
inline int FindRow(const RowEnt* e, U32 n, U32 id) noexcept {   // e ascending by id
    U32 lo = 0, hi = n;
    while (lo < hi) { const U32 mid = (lo + hi) / 2; if (e[mid].id < id) lo = mid + 1; else hi = mid; }
    return lo < n && e[lo].id == id ? int(lo) : -1;
}
inline bool CountSynced(UP chr, const RowEnt* e, U32 n, U8* out) noexcept {   // out[i] = synced nodes of e[i].id on chr
    memset(out, 0, n);
    __try {
        const UP m = Read<UP>(chr + 0x190); if (!m || Read<UP>(m + 0x10) != chr) return false;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            const int k = FindRow(e, n, Read<U32>(node + 8)); if (k < 0) continue;
            const UP row = Read<UP>(node); if (!row || (Read<U8>(row + 0x259) & kNoSync)) continue;
            if (out[k] < 255) ++out[k];
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// this player's list; ids it has had none of for RetainMs leave rowsync (this list still says 0 for them)
inline U32 WatchOn(UP chr, U32* out, U32 cap) noexcept {   // copy_row_watch rows the player has now
    U32 k = 0;
    __try {
        const UP m = Read<UP>(chr + 0x190); if (!m || Read<UP>(m + 0x10) != chr) return 0;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096 && k < cap; node = Read<UP>(node + 0x38), ++guard) {
            const U32 id = Read<U32>(node + 8);
            if (std::binary_search(copy_row_watch::kIds, copy_row_watch::kIds + copy_row_watch::kN, id)) out[k++] = id;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return k;
}
inline bool OwnRows(ULONGLONG now) noexcept {
    const UP me = LocalPlayer(); if (!me) return false;
    rowsync::Touch(me,draw_sword::Card);
    { U32 w[64]; const U32 wn = WatchOn(me, w, 64);
      if (wn) { AcquireSRWLockExclusive(&rowsync::lock); for (U32 i = 0; i < wn; ++i) rowsync::Add(w[i], false, now); ReleaseSRWLockExclusive(&rowsync::lock); } }
    struct Id2 { U32 id; U8 put; } ids[rowsync::kMax]; U32 n;
    AcquireSRWLockShared(&rowsync::lock); n = rowsync::n; for (U32 i = 0; i < n; ++i) ids[i] = Id2{rowsync::ids[i], rowsync::put[i]}; ReleaseSRWLockShared(&rowsync::lock);
    std::sort(ids, ids + n, [](const Id2& a, const Id2& b) { return a.id < b.id; });
    RowEnt e[rowsync::kMax]; for (U32 i = 0; i < n; ++i) e[i] = RowEnt{ids[i].id, 0};
    U8 have[rowsync::kMax]; if (!CountSynced(me, e, n, have)) return false;
    for (U32 i = 0; i < n; ++i) e[i].n = static_cast<U8>((have[i] < kCountMask ? have[i] : kCountMask) | (ids[i].put ? 0 : kRemoveOnly));
    AcquireSRWLockExclusive(&rowsync::lock);
    for (U32 i = 0; i < rowsync::n;) {
        const int k = FindRow(e, n, rowsync::ids[i]);
        const bool on = k >= 0 && (e[k].n & kCountMask);
        if (on) rowsync::lastOn[i] = now;
        if (k >= 0 && !on && now - rowsync::lastOn[i] > rowsync::RetainMs) { --rowsync::n; rowsync::ids[i] = rowsync::ids[rowsync::n]; rowsync::lastOn[i] = rowsync::lastOn[rowsync::n]; rowsync::put[i] = rowsync::put[rowsync::n]; }
        else ++i;
    }
    ReleaseSRWLockExclusive(&rowsync::lock);
    ownRows.n = static_cast<std::uint16_t>(n); memcpy(ownRows.e, e, n * sizeof(RowEnt));
    return true;
}
inline void SendRows(const C::PartyV1& p, ULONGLONG now) noexcept {
    if (now - s.rowsCountAt < RowsCountMs) return; s.rowsCountAt = now;
    if (!OwnRows(now)) return;
    const U32 sig = Hash(ownRows.e, ownRows.n * sizeof(RowEnt)) ^ ownRows.n;
    if (sig == s.rowsSig && s.rowsAt && now - s.rowsAt < RowsEveryMs) return;
    s.rowsSig = sig; s.rowsAt = now; s.rseq = s.rseq ? s.rseq + 1 : static_cast<U32>(now) | 1u;
    ownRows.h = Make(TRows, p, s.rseq); SendAll(p, &ownRows, kRowsHead + ownRows.n * U32(sizeof(RowEnt))); ++s.rowsSent;
}
inline RowCopy* RowsOf(Id steam, bool make) noexcept {
    RowCopy* slot = nullptr;
    for (auto& r : rowCopies) { if (r.steam == steam) return &r; if (!r.steam && !slot) slot = &r; }
    if (!make || !slot) return nullptr;
    *slot = RowCopy{}; slot->steam = steam; return slot;
}
inline void TakeRows(Id from, const RowsMsg& m, ULONGLONG now) noexcept {
    for (U32 i = 1; i < m.n; ++i) if (m.e[i - 1].id >= m.e[i].id) { ++s.dropped; return; }
    RowCopy* r = RowsOf(from, true); if (!r) return;
    if (r->at && now - r->at <= StaleMs && static_cast<std::int32_t>(m.h.seq - r->seq) < 0) return;   // an older one late
    if ((!r->at || r->n != m.n) && s.rowsLogs < 400) { ++s.rowsLogs; Log("RELIC_PEER_ROWS|from=%llx|seq=%u|ids=%u", from, m.h.seq, unsigned(m.n)); }
    static ULONGLONG since[rowsync::kMax]; static U8 seen[rowsync::kMax], tries[rowsync::kMax];   // each id's state carries over
    for (U32 i = 0; i < m.n; ++i) {
        const int k = FindRow(r->e, r->n, m.e[i].id);
        since[i] = k >= 0 ? r->since[k] : 0; seen[i] = k >= 0 ? r->seen[k] : 0;
        tries[i] = k >= 0 && ((r->e[k].n & kCountMask) != 0) == ((m.e[i].n & kCountMask) != 0) ? r->tries[k] : 0;   // the sender put it on again: try again
    }
    r->n = m.n; memcpy(r->e, m.e, m.n * sizeof(RowEnt)); memcpy(r->since, since, m.n * sizeof(ULONGLONG)); memcpy(r->seen, seen, m.n); memcpy(r->tries, tries, m.n);
    r->seq = m.h.seq; r->at = now;
}
inline bool RowsAbi() noexcept {   // the game's remove 0x504E80 and "received" add 0x3C8A40 (mov r9b,1 at +0x68) as read
    __try {
        return SN::Same(SN::RemoveEffectRva, SN::RemoveEffectBytes, sizeof SN::RemoveEffectBytes) &&
               SN::Same(SN::ReceivedApplyRva, SN::ReceivedApplyEntry, sizeof SN::ReceivedApplyEntry) &&
               SN::Same(SN::ReceivedApplyRva + 0x68, SN::ReceivedApplyFlag, sizeof SN::ReceivedApplyFlag);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void RowsCopy(const Copy& c, ULONGLONG now) noexcept {   // c is here (Mirror)
    if (s.rowsAbi == 2) { s.rowsAbi = RowsAbi() ? 1 : 0; Log("RELIC_PEER_ROWS_ABI|ok=%u", unsigned(s.rowsAbi)); }
    if (!s.rowsAbi) return;
    RowCopy* r = RowsOf(c.steam, false);
    if (!r || !r->at || now - r->at > StaleMs || now - r->checkAt < RowsCountMs) return;
    r->checkAt = now;
    U8 have[rowsync::kMax];
    if (!CountSynced(c.actor, r->e, r->n, have)) { if (!s.rowsBad++) Log("RELIC_PEER_ROWS_UNREAD|from=%llx|actor=%p", c.steam, reinterpret_cast<void*>(c.actor)); return; }
    for (U32 i = 0; i < r->n; ++i) {
        const U32 id = r->e[i].id; const int want = r->e[i].n & kCountMask, got = have[i]; const bool mayPut = !(r->e[i].n & kRemoveOnly);
        if (have[i] != r->seen[i]) r->since[i] = 0;   // the copy's count moved: wait again
        r->seen[i] = have[i];
        const bool extra = got > want, lack = mayPut && got == 0 && want > 0 && r->tries[i] < kPutTries;   // a short copy (A1 doubles): left
        if (!extra && !lack) { r->since[i] = 0; if (got) r->tries[i] = 0; continue; }
        if (!r->since[i]) { r->since[i] = now; continue; }
        if (now - r->since[i] < RowsGraceMs) continue;
        r->since[i] = 0;
        if (extra) {
            int took = 0; for (int k = 0; k < got - want; ++k) if (SN::RemoveEffect(c.actor, id)) ++took;
            s.rowsTakes += U32(took); r->seen[i] = static_cast<U8>(got - took);
            if (s.rowsLogs < 400) { ++s.rowsLogs; Log("RELIC_PEER_ROWS_TAKE|from=%llx|id=%u|copy=%d|owner=%d|took=%d", c.steam, id, got, want, took); }
        } else {
            ++r->tries[i];
            __try { SN::ApplyHere(c.actor, id); } __except (EXCEPTION_EXECUTE_HANDLER) {}
            const bool on = SN::HasEffect(c.actor, id); s.rowsPuts += on ? 1u : 0u;
            if (s.rowsLogs < 400) { ++s.rowsLogs; Log("RELIC_PEER_ROWS_PUT|from=%llx|id=%u|owner=%d|on=%u|try=%u", c.steam, id, want, unsigned(on), unsigned(r->tries[i])); }
        }
    }
}
// game thread, every peers tick in a room: put each teammate's rows on our copy of that teammate
inline void Mirror(const C::PartyV1& p, ULONGLONG now) noexcept {
    const std::uint64_t own = OwnBuffs();
    if (own != s.buffBits || !s.buffAt || now - s.buffAt >= BuffEveryMs) {
        if (own != s.buffBits) { s.buffBits = own; Log("RELIC_PEERS_OWN_BUFFS|bits=%016llx", own); }
        Buffs m{}; m.h = Make(TBuffs, p, ++s.bseq); m.bits = own; SendAll(p, &m, sizeof m); s.buffAt = now;
    }
    const UP world = SN::World();
    if (!world) return;
    if (s.rosterAbi == 2) { s.rosterAbi = SN::RosterAbi() ? 1 : 0; Log("RELIC_PEERS_BUFFS_ABI|ok=%u", unsigned(s.rosterAbi)); }
    if (!s.rosterAbi) return;
    if (now - s.scanAt >= ScanMs) {   // teammates here: steam -> character
        s.scanAt = now;
        UP found[6]{}; const U32 n = SN::Teammates(world, found, 6);
        for (auto& c : copies) {
            if (!c.steam) continue;
            UP actor = 0; for (U32 i = 0; i < n && !actor; ++i) if (SN::SteamOf(found[i]) == c.steam) actor = found[i];
            if (actor != c.actor) { c.mirrored = 0; c.oath = {}; c.actor = actor; c.handle = actor ? Read<std::uint64_t>(actor + 8) : 0; Log("RELIC_PEER_BUFFS_COPY|from=%llx|actor=%p", c.steam, reinterpret_cast<void*>(actor)); }
        }
    }
    for (auto& c : copies) {
        if (!c.steam) continue;
        const bool live = C::Member(c.steam) && now - c.at <= StaleMs;
        if (Here(world, c)) {
            if (live) {hp_skill::Frame(c.actor);general_v1::Mirror(c.actor);} // only its own synced card and its own battle module
            const std::uint64_t want = live ? c.bits : 0;
            for (std::size_t i = 0; i < kMirror.size(); ++i) {
                const bool on = (want >> i) & 1, has = SN::HasEffect(c.actor, U32(kMirror[i]));
                if (on && !has) { if (PutOn(c.actor, kMirror[i])) ++s.buffPuts; }
                else if (!on && has) { if (SN::RemoveEffect(c.actor, U32(kMirror[i]))) ++s.buffTakes; }
            }
            if (live) RowsCopy(c, now);   // 队友副本对齐
            const bool oath = live && c.oath.Poll(c.actor);
            for (size_t i = 0; i < std::size(oathOnly); ++i) {
                const U8 bit = U8(1u << i);
                const U32 id = oathOnly[i];
                if (oath && ((want >> (kMirror.size() + i)) & 1)) {
                    if (!SN::HasEffect(c.actor, id) && PutOn(c.actor, int(id)) && SN::HasEffect(c.actor, id)) c.mirrored |= bit;
                } else if (c.mirrored & bit) {
                    if (!SN::HasEffect(c.actor, id) || SN::RemoveEffect(c.actor, id)) c.mirrored &= U8(~bit);
                }
            }
        }
        if (!live) { Log("RELIC_PEER_BUFFS_GONE|from=%llx", c.steam); if (RowCopy* r = RowsOf(c.steam, false)) *r = RowCopy{}; c = Copy{}; }
    }
}
inline void Receive(const C::PartyV1& p, ULONGLONG now) noexcept {
    for (int k = 0; k < 24; ++k) {
        alignas(8) U8 buf[kRecvMax + 64]; Id from = 0;   // the largest (记录; RowsMsg; TreeMsg; was Loadout)
        const int n = s.net.Receive(from, buf, sizeof buf);
        if (!n) break;
        Head h{}; if (n >= int(sizeof h)) memcpy(&h, buf, sizeof h);
        if (n < int(sizeof h) || h.magic != Magic || h.version != Version || h.lobby != p.lobby || h.self != from || from == p.self || !C::Member(from)) { ++s.dropped; continue; }
        ++s.got;
        if (h.type == TLoadout && n == int(sizeof(Loadout))) { Loadout m; memcpy(&m, buf, sizeof m); Take(from, m, now); }
        else if (h.type == TKill && n == int(sizeof(Kill))) {
            Kill m; memcpy(&m, buf, sizeof m);
            if (m.kind < 1 || m.kind > 4 || !(m.base > 0.f) || !eng::live.load()) continue;   // 3 = 群体首领的成员 (runes only); 4 = 蓝球敌人 ( 如履薄冰 only; older Cores drop it here)
            ++s.heard; eng::Heard(from, m.h.seq, m.kind, m.base, now);
        }
        else if (h.type == TSeen && n == int(sizeof(Mask))) {   // to the owner: count, the next 据点 send tells everyone
            if (p.self != p.owner || !outpost::run.live) continue;
            Mask m; memcpy(&m, buf, sizeof m); CountBits(m.bits, "room_seen");
        }
        else if (h.type == TCounted && n == int(sizeof(Mask))) {
            if (from != p.owner || !outpost::run.live) continue;
            Mask m; memcpy(&m, buf, sizeof m); CountBits(m.bits, "room");
        }
        else if (h.type == TBuffs && n == int(sizeof(Buffs))) { Buffs m; memcpy(&m, buf, sizeof m); TakeBuffs(from, m, now); }
        else if (h.type == TStats && n == int(sizeof(StatsMsg))) { StatsMsg m; memcpy(&m, buf, sizeof m); TakeStats(from, m); }
        else if (h.type == TStyle && n == int(sizeof(StyleMsg))) { StyleMsg m; memcpy(&m, buf, sizeof m); TakeStyle(from, m); }
        else if (h.type == TTree && n >= int(kTreeHead) && n <= int(sizeof(TreeMsg))) {   //  天赋树
            TreeMsg m; memcpy(&m, buf, std::size_t(n));
            if (m.size <= relic_api::kTreeBlob && n == int(kTreeHead + m.size)) TakeTree(from, m, now); else ++s.dropped;
        }
        else if (h.type == TRows && n >= int(kRowsHead) && n <= int(sizeof(RowsMsg))) {   //  队友副本对齐
            RowsMsg m; memcpy(&m, buf, std::size_t(n));
            if (m.n <= rowsync::kMax && n == int(kRowsHead + m.n * sizeof(RowEnt))) TakeRows(from, m, now); else ++s.dropped;
        }
        else if (h.type == TPacks && pack_v1::Generation() && packs::ReceivePacks(p,from,buf,n,now)) {}
        else if (h.type == TMorgott && morgott::Take(from,buf,n,now)) {}
        else if (h.type == THawk && hawk::Take(from,buf,n,now)) {}
        else if (h.type == TBlindSword && ::blind_sword::Take(from,buf,n)) {}
        else if (h.type == TAncestral && general_v1::Receive(from,buf,n,now)) {}
        else if (h.type == TPlayerHero && ph::Take(from,buf,n,now)) {}
        else if (h.type == 10 && ab10::PeerTake(from, buf, n)) {}   //  TRescue
        else if (h.type == 11 && ::run_record::PeerTake(from, buf, n)) {}   //  记录 v2: a teammate's list
        else if (h.type == 12 && ::recluse_tree::PeerTake(from, buf, n)) {}   // 隐士 r21: 魔女契约 & 属性痕归属
        else if ((h.type == 13 || h.type == 26) && ::weapon_sell::PeerTake(from, buf, n)) {}   // 防误卖 / 放行; 26 = 挂卖和均分
        else if ((h.type == 19 || h.type == 20 || h.type == 24 || h.type == 25 || h.type == 27 || h.type == 28 || h.type == 29) && ::beast_ride::PeerTake(from, buf, n)) {}   // 队友骑大狗; 29 深渊投技
        else ++s.dropped;
    }
}
inline void Tick(ULONGLONG now, bool transition) noexcept {
    if (!transition && now - s.tickAt < TickMs) return; s.tickAt = now;
    // This tick also runs solo, in training and for a client. TRows repairs missed
    // additions and removes the card on copies when it disappears on the owner.
    static all_knowing::Watch ownOath;
    const UP actor = LocalPlayer();
    if (ownOath.Poll(actor)) rowsync::Touch(actor, all_knowing::Card);
    OwnStatsTick(now);   // 能力值: alone too (查看 shows your own)
    C::ReadParty(now);
    const C::PartyV1 p = C::party;
    ::weapon_sell::PeerRoom(p);
    auto alone = [&] {
        if(pack_v1::Generation())packs::Room({});
        ph::Alone();
        ResolveGuard(false);
        ::run_record::PeerClear();   // 记录 (cheap when already empty)
        if (mateN) { Clear(); Log("RELIC_PEERS|room=0"); }
        for (auto& c : copies) c = Copy{};
        for (auto& r : rowCopies) if (r.steam) r = RowCopy{};
        s.buffBits = 0; s.buffAt = 0; s.rowsAt = 0;
        s.lobby = s.owner = 0; s.member = false; outpost::member = false;
        if (!legalHold.load()) { legalRoom = legalLocal.load(); legalFollow = false; }   // in a run they stay as at 出击
        { eng::KillNote drop[16]; (void)eng::TakeOutbox(drop, 16); }
    };
    if (p.count < 2 || !p.lobby || !p.self) { alone(); return; }
    if (!s.net.Bind(now)) { alone(); return; }
    if (p.lobby != s.lobby) { Clear(); for (auto& r : rowCopies) if (r.steam) r = RowCopy{}; s.lobby = p.lobby; s.sentAt = s.maskAt = s.treeAt = s.rowsAt = 0; s.sig = s.maskSig = 0; Log("RELIC_PEERS|room=%llx|members=%u|owner=%u", p.lobby, p.count, unsigned(p.self == p.owner)); }
    if (now - s.acceptAt >= AcceptMs) { s.acceptAt = now; for (U32 i = 0; i < p.count && i < 6; ++i) if (p.members[i] && p.members[i] != p.self) s.net.Accept(p.members[i]); }
    ph::Network(p,now);
    if(pack_v1::Generation()){packs::Room(p);packs::Publish(p,now);}
    Receive(p, now);
    ab10::PeerTick(p, now);   //  TRescue: card bits, rescue hits, revives
    ::run_record::PeerTick(now);   //  记录 v2: ours out, the teammates' gone when they leave
    ::recluse_tree::PeerTick(p, now);   // 隐士 r21: 魔女契约 & 属性痕归属
    ::weapon_sell::PeerTick(p, now);   // 防误卖 / 放行
    ::beast_ride::PeerTick(p, now);   // 队友骑大狗
    {   // gone from the room or silent: off the list.  the room's switches = the owner's (房主); this machine's own when it
        // is the owner or the owner's Core is silent (was everyone's OR'd). Held from 出击 to the hub (legalHold).
        U8 room = legalLocal.load(); bool follow = false;
        AcquireSRWLockExclusive(&lock);
        for (U32 i = 0; i < mateN;) {
            if (!C::Member(mates[i].steam) || now - mates[i].at > StaleMs) { Log("RELIC_PEER_GONE|from=%llx|left=%u", mates[i].steam, unsigned(!C::Member(mates[i].steam))); mates[i] = mates[--mateN]; }
            else { if (p.self != p.owner && mates[i].steam == p.owner) { room = U8(mates[i].legal & 3); follow = true; } ++i; }
        }
        for (U32 i = 0; i < treeN;) { if (!C::Member(trees[i].steam) || now - trees[i].at > StaleMs) trees[i] = trees[--treeN]; else ++i; }
        ReleaseSRWLockExclusive(&lock);
        //back in after a drop, 出击 locked the
        // switches before the owner's Core was heard, i.e. this machine's own (here 禁用自制 on) for the rest of the run. A run
        // locked while not following yet still takes the owner's once (follow off -> on); after that the lock holds as before.
        const bool late = legalHold.load() && follow && !legalFollow.load();
        if (late) Log("RELIC_LEGAL_HOLD_LATE_OWNER|owner=%llx|room=%u|was=%u", p.owner, unsigned(room), unsigned(legalRoom.load()));
        if (!legalHold.load() || late) {
            if (legalFollow.exchange(follow) != follow) Log("RELIC_LEGAL_FOLLOW|on=%u|owner=%llx", unsigned(follow), p.owner);
            if (legalRoom.exchange(room) != room) Log("RELIC_LEGAL_ROOM|on=%u|mine=%u|owner=%u", unsigned(room), unsigned(legalLocal.load()), unsigned(follow));
        }
    }
    // who counts 据点: the owner, or each machine alone while the owner's Core is silent
    const bool member = p.self != p.owner && OwnerAnswers(p.owner, now);
    if (member != s.member || p.owner != s.owner) { s.member = member; s.owner = p.owner; Log("RELIC_PEERS_ROLE|owner=%llx|member=%u", p.owner, unsigned(member)); }
    outpost::member = member;
    // 装备
    Loadout out = Own(p);
    const U32 sig = Hash(&out.hero, 4) ^ Hash(out.rec, sizeof out.rec) ^ out.run;
    if (sig != s.sig || !s.sentAt || now - s.sentAt >= EveryMs) {
        if (sig != s.sig) { s.sig = sig; s.seq = s.seq ? s.seq + 1 : static_cast<U32>(now); }
        out.h.seq = s.seq; SendAll(p, &out, sizeof out); s.sentAt = now;
    }
    // 能力值
    {
        AcquireSRWLockShared(&lock); const relic_api::Stats o = ownSt; const bool ok = ownOk; ReleaseSRWLockShared(&lock);
        const U8 sword = OwnSword();   // part of the signature: sent the moment it changes
        const U32 ss = ok ? Hash(&o.level, 2) ^ Hash(o.base, sizeof o.base) ^ Hash(o.total, sizeof o.total) ^ (sword ? 0x5D8A0000u : 0u) : 0;
        if (ok && (ss != s.statsSig || now - s.statsSentAt >= EveryMs)) {
            s.statsSig = ss; s.statsSentAt = now;
            StatsMsg m{}; m.h = Make(TStats, p, ++s.kseq); m.level = o.level; m.hero = o.hero;
            m.pad[0] = ::quest_odds::OwnBow();   //  任务卡权重: this run's bow share (older Cores send 0 and ignore it)
            m.pad[1] = sword;   //  亮出你的剑, the same way
            memcpy(m.base, o.base, sizeof m.base); memcpy(m.total, o.total, sizeof m.total);
            SendAll(p, &m, sizeof m);
        }
    }
    // 潜在能力倾向 : the machine that rolls a teammate's orb reads it; steps of 5 so a hit is not a message
    {
        StyleMsg m{}; const ::style::Level l = ::style::Own();
        for (U32 k = 0; k < ::style::Count; ++k) m.level[k] = U8((l.v[k] + 2) / 5 * 5);
        if (l.pick & ::style::kPickJump) m.level[::style::Jump] = ::style::kJumpSent;
        const U32 levels = Hash(m.level, sizeof m.level) ^ l.pick * 0x9E3779B1u;
        if ((levels != s.styleSig && now - s.styleAt >= 1000) || now - s.styleAt >= EveryMs) {
            s.styleSig = levels; s.styleAt = now; m.h = Make(TStyle, p, ++s.kseq); m.h.pad[0] = l.pick & ::style::kPickSent; m.h.pad[1] = (l.pick & ::style::kPickOwn) != 0; SendAll(p, &m, sizeof m);
        }
    }
    // 天赋树: on change, and every few seconds (a teammate who came in later)
    {
        TreeMsg m{};
        AcquireSRWLockShared(&lock);
        const U32 gen = ownTreeGen;
        if (gen && (gen != s.treeGen || !s.treeAt || now - s.treeAt >= TreeEveryMs)) { m.size = ownTreeN; memcpy(m.blob, ownTree, ownTreeN); }
        ReleaseSRWLockShared(&lock);
        if (gen && (gen != s.treeGen || !s.treeAt || now - s.treeAt >= TreeEveryMs)) {
            if (gen != s.treeGen) { s.treeGen = gen; s.treeSeq = s.treeSeq ? s.treeSeq + 1 : static_cast<U32>(now) | 1u; Log("RELIC_TREE_SHARE|seq=%u|size=%u", s.treeSeq, m.size); }
            m.h = Make(TTree, p, s.treeSeq); SendAll(p, &m, kTreeHead + m.size); s.treeAt = now;
        }
    }
    // 天赋树效果; 队友副本对齐
    SendRows(p, now);
    Mirror(p, now);
    // 击杀
    { eng::KillNote k[16]; const U32 n = eng::TakeOutbox(k, 16);
      for (U32 i = 0; i < n; ++i) { Kill m{}; m.h = Make(TKill, p, ++s.kseq); m.kind = k[i].kind; m.base = k[i].base; m.run = out.run; SendAll(p, &m, sizeof m); ++s.kills; } }
    // 据点
    if (outpost::run.live) {
        Mask m{}; m.run = out.run;
        const bool owner = p.self == p.owner;
        ToBits(owner ? outpost::run.ok : outpost::run.done, m.bits);
        const U32 ms = Hash(m.bits, sizeof m.bits);
        if ((owner || member) && (ms != s.maskSig || now - s.maskAt >= MaskMs)) {
            s.maskSig = ms; s.maskAt = now;
            if (owner) { m.h = Make(TCounted, p, ++s.kseq); SendAll(p, &m, sizeof m); }
            else { m.h = Make(TSeen, p, ++s.kseq); if (s.net.Send(p.owner, &m, sizeof m)) ++s.sent; else ++s.failed; }
        }
    }
    if (now - s.statsAt >= StatsMs) { s.statsAt = now; Log("RELIC_PEERS_STATS|sent=%u|failed=%u|got=%u|dropped=%u|mates=%u|kills=%u|heard=%u|legal_room=%u|buff_puts=%u|buff_takes=%u|rows_sent=%u|rows_ids=%u|rows_takes=%u|rows_puts=%u", s.sent, s.failed, s.got, s.dropped, mateN, s.kills, s.heard, unsigned(legalRoom.load()), s.buffPuts, s.buffTakes, s.rowsSent, unsigned(ownRows.n), s.rowsTakes, s.rowsPuts); }
}
// 能力值: you first (steam 0), then the teammates whose Core sent theirs
inline U32 ExportStats(relic_api::Stats* out, U32 cap) noexcept {
    if (!out || !cap) return 0;
    AcquireSRWLockShared(&lock);
    U32 n = 0;
    if (ownOk) { out[n] = ownSt; out[n].steam = 0; ++n; }
    for (U32 i = 0; i < mateN && n < cap; ++i) if (mates[i].hasStats) out[n++] = mates[i].st;
    ReleaseSRWLockShared(&lock);
    return n;
}
// 天赋树: the teammates whose Core sent one (an empty one: no hero yet, left out)
inline U32 ExportTrees(relic_api::TreePeer* out, U32 cap) noexcept {
    if (!out) return 0;
    AcquireSRWLockShared(&lock);
    U32 n = 0;
    for (U32 i = 0; i < treeN && n < cap; ++i) if (trees[i].p.size) out[n++] = trees[i].p;
    ReleaseSRWLockShared(&lock);
    return n;
}
//  任务卡权重 (QuestCardOdds.h): a reward recipient's five attack stats (力气 灵巧 智力 信仰 感应, the status page's totals)
// and the share of its run's hits that were arrows. 1 = the local player (read now), 2 = a teammate, from what its Core sent
// (StatsMsg, every 3 s), 3 = a character no Core told us about: its PlayerGameData level stats (+0x40..), no bow share; 0 = none.
inline U8 RecipientStats(UP actor, std::uint16_t (&attack)[5], U8& bow) noexcept {
    bow = 0; for (auto& a : attack) a = 0;
    if (!actor) return 0;
    if (actor == LocalPlayer()) {
        relic_api::Stats o{};
        if (!OwnStats(o)) return 0;
        for (int k = 0; k < 5; ++k) attack[k] = o.total[3 + k];
        bow = ::quest_odds::OwnBow();
        return 1;
    }
    const bool abi = s.rosterAbi == 1 || (s.rosterAbi == 2 && SN::RosterAbi());
    const Id steam = abi ? SN::SteamOf(actor) : 0;
    if (steam) {
        AcquireSRWLockShared(&lock);
        for (U32 i = 0; i < mateN; ++i) {
            if (mates[i].steam != steam || !mates[i].hasStats) continue;
            for (int k = 0; k < 5; ++k) attack[k] = mates[i].st.total[3 + k];
            bow = mates[i].bow;
            ReleaseSRWLockShared(&lock);
            return 2;
        }
        ReleaseSRWLockShared(&lock);
    }
    const UP pg = Read<UP>(actor + 0x5a0);
    if (!pg) return 0;
    for (int k = 0; k < 5; ++k) {
        const int v = Read<int>(pg + 0x40 + 4 * k, -1);
        if (v < 1 || v > 999) { for (auto& a : attack) a = 0; return 0; }
        attack[k] = static_cast<std::uint16_t>(v);
    }
    all_knowing::ForReader(actor, pg, attack[2], attack[3]);
    return 3;
}
inline U32 Export(relic_api::Peer* out, U32 cap) noexcept {
    if (!out) return 0;
    AcquireSRWLockShared(&lock);
    U32 n = 0; for (; n < mateN && n < cap; ++n) out[n] = mates[n].p;
    ReleaseSRWLockShared(&lock);
    return n;
}
} // namespace peers
