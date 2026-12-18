#pragma once
#include "DmSettle.h"

namespace dm::kudos {
using settle_abi::KudosV1;
static_assert(sizeof(settle_abi::KudoV1) == 16 && offsetof(KudosV1,pairs) == 16);
static_assert(sizeof(KudosV1) == 16 + 16 * kMaxKudos);

// DMK1 is shorter than every other frame on 19817. RunV1.seq is machine-local.
// The expedition is the shared lobby B latched by RunTracker, never the reusable hub lobby A.
constexpr std::uint32_t Magic = 0x314B4D44U;
constexpr std::size_t Bytes = 40;
using Buffer = std::array<std::uint8_t,Bytes>;
struct Message {
    U64 from = 0, nonce = 0, expedition = 0, to = 0;
};
inline Buffer Encode(const Message& m) noexcept {
    Buffer b{};
    auto* p = b.data();
    wire::Put(p,Magic,4); wire::Put(p+4,1,2); wire::Put(p+6,Bytes,2);
    wire::Put(p+8,m.from,8); wire::Put(p+16,m.nonce,8);
    wire::Put(p+24,m.expedition,8); wire::Put(p+32,m.to,8);
    return b;
}
inline bool Decode(const void* data, std::size_t size, Message& out) noexcept {
    const auto* p = static_cast<const std::uint8_t*>(data);
    if (!p || size != Bytes || wire::Get(p,4) != Magic || wire::Get(p+4,2) != 1 || wire::Get(p+6,2) != Bytes) return false;
    const Message m{wire::Get(p+8,8),wire::Get(p+16,8),wire::Get(p+24,8),wire::Get(p+32,8)};
    if (!m.nonce || !m.expedition || !Kudo{m.from,m.to}.Valid()) return false;
    out = m;
    return true;
}

// Freeze the same authenticated roster as the result cards when settlement starts.
// It can outlive the native actors and the live lobby lookup.
struct Room {
    U64 expedition = 0, self = 0, nonce = 0;
    std::array<U64,kKudosMembers> members{};
    std::size_t count = 0;
    bool Has(U64 id) const noexcept {
        for (std::size_t i = 0; i < count; ++i) if (members[i] == id) return true;
        return false;
    }
    // Once actors disappear, keep receiving from the result roster only. The normal
    // Steam accept loop already covers any players still in the live roster.
    template<class Live, class Accept>
    void AcceptMissing(Live live, Accept accept) const noexcept {
        for (std::size_t i = 0; i < count; ++i) {
            const U64 id = members[i];
            if (id != self && !live(id)) accept(id);
        }
    }
    template<class Send>
    unsigned Broadcast(const Message& m, Send send) const noexcept {
        if (m.from != self || m.nonce != nonce || !expedition || m.expedition != expedition ||
            !Has(self) || !Has(m.to) || m.to == self) return 0;
        const auto bytes = Encode(m);
        unsigned sent = 0;
        for (std::size_t i = 0; i < count; ++i)
            if (members[i] != self && send(members[i],bytes)) ++sent;
        return sent;
    }
};
inline Room FromRoster(const settle::State& state, U64 expedition, U64 self, U64 nonce) noexcept {
    if (!state.seq || !expedition || !wire::Individual(self) || !nonce) return {};
    Room room{expedition,self,nonce};
    for (const auto& m : state.members) {
        if (!m.present || !wire::Individual(m.id) || m.local != (m.id == self) || room.Has(m.id)) continue;
        if (room.count == room.members.size()) return {};
        room.members[room.count++] = m.id;
    }
    return room.Has(self) ? room : Room{};
}

// The worker drains accepted entries exactly once. Only the local author's entries go on the wire.
struct Batch {
    Room room;
    std::uint32_t seq = 0, count = 0;
    std::array<Kudo,kMaxKudos> pairs;

    template<class Send>
    const RunRecord* Commit(RunTracker& run, std::vector<RunRecord>& session, Send send) const {
        if (!count) return nullptr;
        const auto* record = run.InRun() ? &run.Current() : (session.empty() ? nullptr : &session.back());
        if (!record || record->serial != seq || record->expedition != room.expedition) return nullptr;
        for (unsigned i = 0; i < count; ++i) {
            const auto pair = pairs[i];
            if (pair.from == room.self) send(room,pair.to);
            if (run.InRun()) run.NoteKudo(pair);
            else AddKudo(session.back().kudos,pair);
        }
        return record;
    }
};
class Sync {
public:
    // Called with the same lock and seq as publication of RunV1.
    void Publish(std::uint32_t seq, const Room& room, const RunRecord* record) noexcept {
        if (seq != list_.seq) {
            list_ = {}; list_.size = sizeof list_; list_.seq = seq;
            if (seq && record && record->serial == seq)
                for (const auto pair : record->kudos) Append(pair);
            drained_ = list_.count; // a resumed run is a snapshot, not a new send
        }
        // A click between the worker drain and this publication still belongs to the old roster.
        if (drained_ == list_.count) room_ = seq ? room : Room{};
    }
    bool Give(U64 to) noexcept {
        return room_.expedition && room_.Has(to) && Append({room_.self,to});
    }
    bool Receive(U64 sender, U64 peerNonce, const Message& m) noexcept {
        return sender == m.from && sender != room_.self && m.nonce && (!peerNonce || m.nonce == peerNonce) &&
               room_.expedition && m.expedition == room_.expedition && room_.Has(sender) && room_.Has(m.to) &&
               Append({sender,m.to});
    }
    const KudosV1& Read() const noexcept { return list_; }
    void Drain(Batch& out, bool close) noexcept {
        out.count = 0;
        if (drained_ < list_.count) {
            out.seq = list_.seq; out.room = room_;
            while (drained_ < list_.count) {
                const auto& pair = list_.pairs[drained_++];
                out.pairs[out.count++] = {pair.from,pair.to};
            }
        }
        if (close) room_ = {};
    }
private:
    bool Append(Kudo pair) noexcept {
        if (!pair.Valid() || list_.count == kMaxKudos) return false;
        for (unsigned i = 0; i < list_.count; ++i)
            if (list_.pairs[i].from == pair.from && list_.pairs[i].to == pair.to) return false;
        list_.pairs[list_.count++] = {pair.from,pair.to};
        return true;
    }
    Room room_{};
    KudosV1 list_{sizeof(KudosV1),0,0,0,{}};
    std::uint32_t drained_ = 0;
};
} // namespace dm::kudos
