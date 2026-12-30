#pragma once
#include "DmSettle.h"

namespace dm::lineup {
using settle_abi::LineupV1;
using settle_abi::MateV1;
static_assert(sizeof(LineupV1) == 120 && sizeof(settle_abi::LineupMateV1) == 24);
constexpr U64 WaitMs = 350, EarlyMs = 1500, FreshMs = 750;
constexpr int Test = 1, Flag = 2;
struct Room {
    U64 id = 0, owner = 0, self = 0;
    bool Valid() const noexcept { return id && wire::Individual(self) && wire::Individual(owner); }
};
struct Actor { U64 id = 0, handle = 0; bool out = false; };
struct Roster {
    U64 self = 0, nonce = 0, at = 0;
    bool ready = false;
    unsigned count = 0;
    std::array<Actor,16> actors{};
    const Actor* Find(U64 id) const noexcept {
        for (unsigned i = 0; i < count; ++i) if (actors[i].id == id) return &actors[i];
        return nullptr;
    }
    bool CanTest(const Room& room, U64 now) const noexcept {
        return ready && nonce && count > 1 && room.Valid() && self == room.self && self == room.owner &&
               Find(self) && now >= at && now - at <= FreshMs;
    }
};

// 对齐 Abyss RateRun 的浮点运算和稳定排序。三人卡片的左右排列不改变名次。
struct Rating {
    float score[4]{};
    unsigned by[4]{0,1,2,3};
    int mvp = -1;
};
inline Rating Rate(const settle_abi::RunV1& run) noexcept {
    constexpr float weights[]{45,20,20,10,5,5,5};
    constexpr auto n = std::size(weights);
    Rating r;
    double values[4][n]{};
    unsigned hit = 0, stay = 0;
    bool penalty = true;
    for (unsigned i = 0; i < run.count; ++i) {
        const auto& p = run.mates[i];
        hit += p.damage > 0;
        if (!p.left) { ++stay; if (p.downs < 0) penalty = false; }
        auto& v = values[i];
        v[0] = p.damage; v[1] = p.poise; v[2] = p.rescues; v[3] = p.procs;
        v[4] = p.taken; v[5] = p.aggroMs; v[6] = p.kills;
    }
    double total[n]{};
    float sum = 0;
    for (unsigned k = 0; k < n; ++k) {
        bool all = true;
        for (unsigned i = 0; i < run.count; ++i) {
            if (values[i][k] >= 0) total[k] += values[i][k];
            else if (!run.mates[i].left) all = false;
        }
        if (!all) total[k] = 0;
        if (total[k] > 0) sum += weights[k];
    }
    for (unsigned i = 0; i < run.count; ++i) {
        for (unsigned k = 0; k < n; ++k) if (total[k] > 0 && values[i][k] >= 0)
            r.score[i] += float(values[i][k] / total[k]) * weights[k] * 100 / sum;
        if (stay && penalty && run.mates[i].downs > 0) r.score[i] -= 4.f * float(run.mates[i].downs);
        unsigned pos = i;
        while (pos) {
            const unsigned prev = r.by[pos-1];
            if (run.mates[i].left != run.mates[prev].left ? run.mates[i].left : r.score[i] <= r.score[prev]) break;
            r.by[pos--] = prev;
        }
        r.by[pos] = i;
    }
    if (hit >= 2 && stay >= 2 && r.score[r.by[0]] > r.score[r.by[1]]) r.mvp = int(r.by[0]);
    return r;
}

struct Place { U64 id = 0; int slot = -1; bool mvp = false; };
struct Order {
    unsigned count = 0;
    std::array<Place,4> mates{};
};
inline Order Pick(const settle_abi::RunV1& run, const Roster& roster) noexcept {
    Order order;
    if (!run.count || run.count > 4) return order;
    order.count = run.count;
    const auto rating = Rate(run);
    int slot = 0;
    for (unsigned rank = 0; rank < run.count; ++rank) {
        const auto i = rating.by[rank];
        auto& m = order.mates[i];
        m.id = run.mates[i].steamId; m.mvp = int(i) == rating.mvp;
        const Actor* actor = roster.Find(m.id);
        if (!run.mates[i].left && (run.count == 1 || !actor || !actor->out)) m.slot = slot++;
    }
    return order;
}

// 战绩里记的 MVP：7513 那次阵容选的人，0 = 评了没有。圆桌试拍、单人、认不出是谁、隔太久（和 Abyss ReadLineup 一样 60 秒）都不算
inline std::optional<U64> Decided(const LineupV1& l) noexcept {
    if (!l.state || l.trigger != Flag || l.count < 2 || l.count > 4 || l.ageMs > 60000) return {};
    for (unsigned i = 0; i < l.count; ++i)
        if (l.mates[i].mvp) return l.mates[i].steamId ? std::optional<U64>(l.mates[i].steamId) : std::nullopt;
    return 0;
}

// DML1 只传房主认定的身份和站位。句柄、local、ageMs、对外 serial 均由各机填写。
constexpr std::uint32_t Magic = 0x314C4D44U;
constexpr std::size_t Bytes = 80;
using Buffer = std::array<std::uint8_t,Bytes>;
struct Message {
    U64 sender = 0, nonce = 0, room = 0;
    std::uint32_t serial = 0;
    int trigger = 0;
    Order order;
};
inline Buffer Encode(const Message& msg) noexcept {
    Buffer b{}; auto* p = b.data();
    wire::Put(p,Magic,4); wire::Put(p+4,1,2); wire::Put(p+6,Bytes,2);
    wire::Put(p+8,msg.sender,8); wire::Put(p+16,msg.nonce,8); wire::Put(p+24,msg.room,8);
    wire::Put(p+32,msg.serial,4); p[36] = std::uint8_t(msg.trigger); p[37] = std::uint8_t(msg.order.count);
    for (unsigned i = 0; i < msg.order.count && i < 4; ++i) {
        const auto& m = msg.order.mates[i]; auto* q = p+40+i*10;
        wire::Put(q,m.id,8); q[8] = std::uint8_t(m.slot+1); q[9] = m.mvp;
    }
    return b;
}
inline bool Decode(const void* data, std::size_t size, Message& out) noexcept {
    const auto* p = static_cast<const std::uint8_t*>(data);
    if (!p || size != Bytes || wire::Get(p,4) != Magic || wire::Get(p+4,2) != 1 ||
        wire::Get(p+6,2) != Bytes || p[38] || p[39]) return false;
    Message msg;
    msg.sender = wire::Get(p+8,8); msg.nonce = wire::Get(p+16,8); msg.room = wire::Get(p+24,8);
    msg.serial = std::uint32_t(wire::Get(p+32,4)); msg.trigger = p[36]; msg.order.count = p[37];
    if (!wire::Individual(msg.sender) || !msg.nonce || !msg.room || !msg.serial ||
        (msg.trigger != Test && msg.trigger != Flag) || !msg.order.count || msg.order.count > 4) return false;
    unsigned mask = 0, shown = 0, winners = 0;
    bool host = false;
    for (unsigned i = 0; i < 4; ++i) {
        const auto* q = p+40+i*10;
        const U64 id = wire::Get(q,8);
        if (i >= msg.order.count) { if (id || q[8] || q[9]) return false; continue; }
        if (!wire::Individual(id) || q[8] > msg.order.count || q[9] > 1 || (q[9] && q[8] > 1)) return false;
        for (unsigned j = 0; j < i; ++j) if (msg.order.mates[j].id == id) return false;
        if (id == msg.sender) host = true;
        if (q[8]) { mask |= 1u << (q[8]-1); ++shown; }
        winners += q[9];
        msg.order.mates[i] = {id,int(q[8])-1,q[9] != 0};
    }
    if (!host || winners > 1 || mask != (1u << shown)-1) return false;
    out = msg; return true;
}
// 一次上升沿只提交一次站位。双通道副本、迟到包都不能使已开拍的人换位。
class Sync {
public:
    void BeginRun() noexcept {
        current_ = {}; current_.serial = counter_; waiting_ = armed_ = false; early_ = {};
    }
    void Arm() noexcept { armed_ = true; }
    bool Pending() const noexcept { return waiting_ || outgoing_.serial; }
    std::uint32_t TriggerTest(const Room& room, const Roster& roster, const Order& order, U64 now) noexcept {
        if (!roster.CanTest(room,now) || Pending() || !order.count) return 0;
        Commit(order,Test,1,now,roster.self);
        outgoing_ = {roster.self,roster.nonce,room.id,current_.serial,Test,order};
        return current_.serial;
    }
    void Rise(const Room& room, const Roster& roster, const Order& order, U64 now) noexcept {
        if (!armed_ || !order.count) return;
        armed_ = false; waiting_ = false;
        const bool known = room.Valid() && room.self == roster.self;
        if (known && room.owner == roster.self && roster.count > 1) {
            Commit(order,Flag,1,now,roster.self);
            outgoing_ = {roster.self,roster.nonce,room.id,current_.serial,Flag,order};
        } else if (known && early_.serial && early_.room == room.id && early_.sender == room.owner &&
                   now >= earlyAt_ && now - earlyAt_ <= EarlyMs) {
            Commit(early_.order,Flag,1,earlyAt_,roster.self);
        } else if (roster.count <= 1 && order.count == 1 && (!known || room.owner == roster.self)) {
            Commit(order,Flag,2,now,roster.self);
        } else {
            current_ = {}; current_.serial = counter_; waiting_ = true; start_ = now; fallback_ = order; self_ = roster.self;
            waitingRoom_ = known ? room.id : 0;
        }
        early_ = {};
    }
    bool Receive(const Message& msg, const Room& room, U64 now) noexcept {
        if (!room.Valid() || room.self == room.owner || msg.sender != room.owner || msg.room != room.id) return false;
        if (lastHost_ == msg.sender && lastNonce_ == msg.nonce && msg.serial <= lastSerial_) return false;
        lastHost_ = msg.sender; lastNonce_ = msg.nonce; lastSerial_ = msg.serial;
        if (msg.trigger == Test) {
            if (waiting_) return false;
            Commit(msg.order,Test,1,now,room.self);
        } else if (waiting_) {
            if ((waitingRoom_ && msg.room != waitingRoom_) || now < start_ || now - start_ > WaitMs) return false;
            Commit(msg.order,Flag,1,now,room.self);
        } else if (armed_) {
            early_ = msg; earlyAt_ = now;
        } else return false;
        return true;
    }
    void Tick(U64 now) noexcept {
        if (waiting_ && now >= start_ && now - start_ >= WaitMs) Commit(fallback_,Flag,2,now,self_);
    }
    bool TakeSend(Message& msg) noexcept {
        if (!outgoing_.serial) return false;
        msg = outgoing_; outgoing_ = {}; return true;
    }
    LineupV1 Read(const Roster& roster, U64 now) const noexcept {
        auto out = current_; out.size = sizeof out;
        if (out.state && now >= made_) out.ageMs = std::uint32_t(std::min<U64>(UINT32_MAX,now-made_));
        for (unsigned i = 0; i < 4; ++i) {
            auto& m = out.mates[i];
            if (i >= out.count) { m.slot = -1; continue; }
            if (now >= roster.at && now-roster.at <= FreshMs)
                if (const auto* actor = roster.Find(m.steamId)) m.chrHandle = actor->handle;
        }
        return out;
    }
private:
    void Commit(const Order& order, int trigger, int state, U64 now, U64 self) noexcept {
        waiting_ = false;
        if (!++counter_) ++counter_;
        made_ = now; current_ = {};
        current_.state = state; current_.trigger = trigger; current_.serial = counter_; current_.count = order.count;
        for (unsigned i = 0; i < order.count; ++i) {
            const auto& p = order.mates[i]; auto& m = current_.mates[i];
            m.steamId = p.id; m.local = p.id == self; m.slot = p.slot; m.mvp = p.mvp;
        }
    }
    LineupV1 current_{};
    Message early_{}, outgoing_{};
    Order fallback_{};
    U64 made_ = 0, earlyAt_ = 0, start_ = 0, self_ = 0, waitingRoom_ = 0, lastHost_ = 0, lastNonce_ = 0;
    std::uint32_t counter_ = 0, lastSerial_ = 0;
    bool waiting_ = false, armed_ = false;
};
} // namespace dm::lineup
