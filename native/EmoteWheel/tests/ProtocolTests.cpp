#include "../source/EmoteProtocol.h"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <vector>

namespace p = ew::protocol;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool value, const char* expression, int line) {
    ++checks; if (!value) { ++failures; std::printf("FAIL line %d: %s\n", line, expression); }
}
#define CHECK(value) Check((value), #value, __LINE__)
constexpr p::U64 Id(unsigned index) { return 76561197960265728ULL + 1000 + index; }
p::Hash Sticker(unsigned index) { p::Hash h{}; h[0] = static_cast<std::uint8_t>(0xA0 + index); h[31] = static_cast<std::uint8_t>(index + 1); return h; }
p::Binding Binding(unsigned index, unsigned localIndex, p::U64 actorDelta = 0) {
    p::Binding b; b.id = Id(index); b.actor = 0x100000 + index * 0x1000 + actorDelta; b.handle = 0x100000001ULL + index;
    b.local = index == localIndex; std::snprintf(b.name, sizeof(b.name), "Player %u", index + 1); return b;
}
void Roster(p::Protocol& protocol, unsigned local, unsigned count, p::U64 nonce, p::U64 context = 1, p::U64 now = 100, int omitted = -1, p::U64 actorDelta = 0) {
    std::array<p::Binding, 16> bindings{}; std::size_t n = 0;
    for (unsigned i = 0; i < count; ++i) if (static_cast<int>(i) != omitted) bindings[n++] = Binding(i, local, actorDelta);
    (void)protocol.SetRoster(Id(local), nonce, context, bindings.data(), n, now);
}
struct Delivery { unsigned from = 0; p::Directed directed{}; };
struct Network {
    std::vector<p::Protocol> clients;
    std::deque<Delivery> queue;
    p::U64 now = 100;
    explicit Network(unsigned n) : clients(n) { for (unsigned i = 0; i < n; ++i) Roster(clients[i], i, n, 10000 + i); }
    void Collect() {
        for (unsigned i = 0; i < clients.size(); ++i) { p::Directed d; while (clients[i].Pop(d)) queue.push_back({i, d}); }
    }
    // Each private transport lane may deliver the same reliable event; the
    // receiver must apply it once and retain its original local expiry time.
    void Pump(bool duplicateBothLanes = false, bool dropAck = false) {
        Collect(); unsigned budget = 10000;
        while (!queue.empty() && budget--) {
            const auto delivery = queue.front(); queue.pop_front();
            if (dropAck && delivery.directed.frame.kind == p::Kind::Ack) continue;
            const p::U64 target = delivery.directed.peer;
            unsigned receiver = 0; for (; receiver < clients.size(); ++receiver) if (Id(receiver) == target) break;
            if (receiver == clients.size()) continue;
            const auto bytes = p::Encode(delivery.directed.frame);
            const auto route = delivery.directed.lane == p::Lane::Both ? p::Lane::Messages : delivery.directed.lane;
            (void)clients[receiver].Receive(Id(delivery.from), bytes.data(), bytes.size(), now, route);
            if (duplicateBothLanes && delivery.directed.lane == p::Lane::Both)
                (void)clients[receiver].Receive(Id(delivery.from), bytes.data(), bytes.size(), now, p::Lane::Legacy);
            Collect();
        }
        CHECK(budget != 0);
    }
    void Handshake(bool duplicateBothLanes = false) { for (auto& client : clients) client.Tick(now); Pump(duplicateBothLanes); }
};
unsigned PopupCount(const p::Protocol& protocol) { unsigned n = 0; for (const auto& popup : protocol.popups) if (popup.member.id) ++n; return n; }
const p::Popup* Popup(const p::Protocol& protocol, p::U64 id) { for (const auto& popup : protocol.popups) if (popup.member.id == id) return &popup; return nullptr; }
p::Frame Event(const p::Protocol& from, const p::Protocol& to, p::U64 sequence = 1) {
    p::Frame event; event.kind = p::Kind::Event; event.flags = 0; event.sender = from.self; event.nonce = from.nonce; event.receiverNonce = to.nonce;
    event.sequence = sequence; event.choice.gesture = 7; event.choice.sticker = Sticker(2); return event;
}
void TwoPlayersBidirectional() {
    Network network(2); network.Handshake(true);
    for (const auto& client : network.clients) { CHECK(client.ConnectedCount(network.now) == 1); CHECK(client.CompatibleCount(network.now) == 1); }
    p::Choice mixed; mixed.gesture = 7; mixed.sticker = Sticker(2);
    CHECK(network.clients[0].Submit(mixed, network.now));
    p::Choice image; image.sticker = Sticker(3);
    CHECK(network.clients[1].Submit(image, network.now)); network.Pump(true);
    for (const auto& client : network.clients) { CHECK(client.localEvents == 1); CHECK(client.remoteEvents == 1); CHECK(client.acknowledgements == 1); CHECK(client.PendingCount() == 0); CHECK(PopupCount(client) == 2); }
    const auto* remote = Popup(network.clients[1], Id(0)); CHECK(remote && remote->remote && remote->choice.gesture == 7 && remote->choice.sticker == Sticker(2));
    std::puts("PASS two players: mixed/native metadata and image events both ways, both lanes, ACKs");
}
void SixPlayersAllDirections() {
    Network network(6); network.Handshake(true);
    for (const auto& client : network.clients) CHECK(client.CompatibleCount(network.now) == 5);
    for (unsigned i = 0; i < 6; ++i) { p::Choice choice; choice.gesture = i % 2 ? 0 : 7; choice.sticker = Sticker(i % 4); CHECK(network.clients[i].Submit(choice, network.now)); }
    network.Pump(true);
    for (const auto& client : network.clients) { CHECK(client.remoteEvents == 5); CHECK(client.acknowledgements == 5); CHECK(client.PendingCount() == 0); CHECK(PopupCount(client) == 6); }
    std::puts("PASS six players: all 30 directed event/ACK paths");
}
void NoHandshakeAndUnknownIdentity() {
    Network network(2);
    auto event = Event(network.clients[0], network.clients[1]);
    CHECK(!network.clients[1].Receive(Id(0), event, network.now, p::Lane::Messages).accepted);
    CHECK(network.clients[1].remoteEvents == 0);
    const auto hello = network.clients[0].Hello(*network.clients[0].Find(Id(1)));
    CHECK(network.clients[1].Receive(Id(0), hello, network.now, p::Lane::Messages).accepted);
    CHECK(network.clients[1].ConnectedCount(network.now) == 1);
    CHECK(network.clients[1].CompatibleCount(network.now) == 0);
    CHECK(!network.clients[1].Receive(Id(0), event, network.now, p::Lane::Messages).accepted);
    auto forged = hello; forged.sender = Id(5); CHECK(!network.clients[1].Receive(Id(5), forged, network.now, p::Lane::Messages).accepted);
    CHECK(!network.clients[1].Receive(Id(1), hello, network.now, p::Lane::Messages).accepted);
    CHECK(network.clients[1].CompatibleCount(network.now) == 0);
    // All outbound packets can be considered transport-successful without any
    // receive. Neither the queue nor an API return can confirm a peer.
    network.clients[0].Tick(network.now); p::Directed ignored; while (network.clients[0].Pop(ignored)) {}
    CHECK(network.clients[0].CompatibleCount(network.now) == 0);
    std::puts("PASS handshake: send success, one-way hello and outsider IDs cannot authorize events");
}
void RetriesDeduplicateAndDoNotExtendTtl() {
    Network network(2); network.Handshake(); p::Choice choice; choice.sticker = Sticker(1);
    CHECK(network.clients[0].Submit(choice, network.now)); network.Pump(false, true);
    CHECK(network.clients[1].remoteEvents == 1); CHECK(network.clients[0].PendingCount() == 1);
    const auto* popup = Popup(network.clients[1], Id(0)); CHECK(popup && popup->receivedAt == network.now && popup->expiresAt == network.now + 3000);
    const p::U64 originalExpiry = popup ? popup->expiresAt : 0;
    network.now += 400; network.clients[0].Tick(network.now); network.Pump(true);
    CHECK(network.clients[0].retransmissions == 1); CHECK(network.clients[1].remoteEvents == 1); CHECK(network.clients[0].acknowledgements == 1);
    popup = Popup(network.clients[1], Id(0)); CHECK(popup && popup->expiresAt == originalExpiry);
    network.now = originalExpiry; for (auto& client : network.clients) client.Expire(network.now);
    CHECK(Popup(network.clients[1], Id(0)) == nullptr);
    std::puts("PASS reliable retry: dropped ACK, duplicate lanes, one popup, unchanged receiver-local TTL");
}
void SenderSessionReplacement() {
    Network network(2); network.Handshake(); const auto oldEvent = Event(network.clients[0], network.clients[1]);
    Roster(network.clients[0], 0, 2, 99999, 2, network.now);
    network.Handshake(); CHECK(network.clients[0].CompatibleCount(network.now) == 1); CHECK(network.clients[1].CompatibleCount(network.now) == 1);
    CHECK(!network.clients[1].Receive(Id(0), oldEvent, network.now, p::Lane::Messages).accepted);
    auto oldHello = oldEvent; oldHello.kind = p::Kind::Hello; oldHello.flags = p::Capabilities; oldHello.receiverNonce = 0;
    oldHello.sequence = 0; oldHello.choice = {}; oldHello.choice.durationMs = 0;
    CHECK(!network.clients[1].Receive(Id(0), oldHello, network.now, p::Lane::Legacy).accepted);
    p::Choice choice; choice.sticker = Sticker(0); CHECK(network.clients[0].Submit(choice, network.now)); network.Pump();
    CHECK(network.clients[1].remoteEvents == 1);
    std::puts("PASS sender replacement: retired session event and hello rejected, fresh session works");
}
void ReceiverWorldAndBodyChangeWithUnchangedRemoteNonce() {
    Network network(2); network.Handshake(); const auto oldEvent = Event(network.clients[0], network.clients[1]);
    const auto unchangedRemoteNonce = network.clients[0].nonce;
    Roster(network.clients[1], 1, 2, 55555, 3, network.now, -1, 0x80000);
    CHECK(network.clients[1].CompatibleCount(network.now) == 0);
    CHECK(!network.clients[1].Receive(Id(0), oldEvent, network.now, p::Lane::Messages).accepted);
    // A genuine hello can still carry the same remote nonce after our local
    // world/body change. It must echo our NEW nonce before events are enabled.
    auto unboundHello = network.clients[0].Hello(*network.clients[0].Find(Id(1))); unboundHello.receiverNonce = 0;
    CHECK(network.clients[1].Receive(Id(0), unboundHello, network.now, p::Lane::Messages).accepted);
    CHECK(network.clients[1].CompatibleCount(network.now) == 0);
    CHECK(!network.clients[1].Receive(Id(0), oldEvent, network.now, p::Lane::Messages).accepted);
    network.Handshake(); CHECK(network.clients[0].nonce == unchangedRemoteNonce); CHECK(network.clients[1].CompatibleCount(network.now) == 1);
    CHECK(!network.clients[1].Receive(Id(0), oldEvent, network.now, p::Lane::Messages).accepted);
    p::Choice choice; choice.gesture = 0; CHECK(network.clients[0].Submit(choice, network.now)); network.Pump();
    CHECK(network.clients[1].remoteEvents == 1);
    std::puts("PASS receiver world/body change: unchanged peer nonce requires fresh local challenge echo");
}
void LeaveRosterLossAndRejoin() {
    Network network(2); network.Handshake(); p::Choice choice; choice.sticker = Sticker(0);
    CHECK(network.clients[0].Submit(choice, network.now)); network.Pump(); const auto oldEvent = Event(network.clients[0], network.clients[1], 2);
    Roster(network.clients[1], 1, 2, 22222, 1, network.now, 0);
    CHECK(network.clients[1].MemberCount() == 1); CHECK(PopupCount(network.clients[1]) == 0);
    CHECK(!network.clients[1].Receive(Id(0), oldEvent, network.now, p::Lane::Messages).accepted);
    network.clients[1].ClearRoster(); CHECK(!network.clients[1].rosterReady); CHECK(network.clients[1].CompatibleCount(network.now) == 0);
    CHECK(!network.clients[1].Submit(choice, network.now)); CHECK(!network.clients[1].Receive(Id(0), oldEvent, network.now, p::Lane::Messages).accepted);
    Roster(network.clients[1], 1, 2, 33333, 1, network.now);
    network.Handshake(); CHECK(network.clients[1].CompatibleCount(network.now) == 1);
    CHECK(!network.clients[1].Receive(Id(0), oldEvent, network.now, p::Lane::Messages).accepted);
    network.now += p::SendIntervalMs; CHECK(network.clients[0].Submit(choice, network.now)); network.Pump(); CHECK(network.clients[1].remoteEvents == 2);
    std::puts("PASS leave/lost roster/rejoin: bindings and popups cleared, stale queued events cannot replay");
}
void SequenceAndClockBoundaries() {
    Network network(2); network.Handshake(); auto event = Event(network.clients[0], network.clients[1], 5);
    CHECK(network.clients[1].Receive(Id(0), event, network.now, p::Lane::Messages).event);
    event.sequence = 4; CHECK(!network.clients[1].Receive(Id(0), event, network.now + 300, p::Lane::Legacy).accepted);
    event.sequence = 6; CHECK(!network.clients[1].Receive(Id(0), event, network.now + 10, p::Lane::Legacy).accepted);
    CHECK(network.clients[1].Receive(Id(0), event, network.now + 300, p::Lane::Legacy).event);
    event.sequence = 0; CHECK(!network.clients[1].Receive(Id(0), event, network.now + 600, p::Lane::Messages).accepted);
    p::Choice choice; choice.sticker = Sticker(1); network.clients[0].sequence = (std::numeric_limits<p::U64>::max)(); CHECK(!network.clients[0].Submit(choice, network.now));
    auto* popup = Popup(network.clients[1], Id(0)); CHECK(popup && popup->receivedAt == network.now + 300);
    network.clients[1].Expire(1); CHECK(PopupCount(network.clients[1]) == 0); CHECK(network.clients[1].CompatibleCount(1) == 0);
    std::puts("PASS monotonic sequence, rate limit, counter overflow and local-clock rollback boundaries");
}
void MalformedWireAndChoices() {
    Network network(2); network.Handshake(); const auto event = Event(network.clients[0], network.clients[1]); const auto bytes = p::Encode(event); p::Frame output;
    CHECK(p::Decode(bytes.data(), bytes.size(), output)); CHECK(output.choice.gesture == 7 && output.choice.sticker == Sticker(2));
    CHECK(!p::Decode(nullptr, bytes.size(), output)); CHECK(!p::Decode(bytes.data(), bytes.size() - 1, output)); CHECK(!p::Decode(bytes.data(), bytes.size() + 1, output));
    for (const std::size_t offset : {0U, 4U, 8U, 12U, 96U, 103U}) { auto bad = bytes; bad[offset] ^= 0x80; CHECK(!p::Decode(bad.data(), bad.size(), output)); }
    for (const auto gesture : {-2, 1, 6, 9, 140, 2147483647}) { auto bad = bytes; p::Put32(bad.data() + 56, static_cast<std::uint32_t>(gesture)); CHECK(!p::Decode(bad.data(), bad.size(), output)); }
    for (const auto duration : {0U, 1U, 999U, 10001U, 0xFFFFFFFFU}) { auto bad = bytes; p::Put32(bad.data() + 60, duration); CHECK(!p::Decode(bad.data(), bad.size(), output)); }
    { auto ok = bytes; p::Put32(ok.data() + 60, 6000U); CHECK(p::Decode(ok.data(), ok.size(), output)); }
    { auto stickerOnly = event; stickerOnly.choice.gesture = -1; const auto b = p::Encode(stickerOnly); CHECK(p::Decode(b.data(), b.size(), output) && output.choice.gesture == -1); }
    { auto neither = event; neither.choice.gesture = -1; neither.choice.sticker = {}; const auto b = p::Encode(neither); CHECK(!p::Decode(b.data(), b.size(), output)); }
    for (const int g : p::Gestures) { auto good = event; good.choice.gesture = g; const auto b = p::Encode(good); CHECK(p::Decode(b.data(), b.size(), output) && output.choice.gesture == g); }
    for (const auto identity : {p::U64{0}, p::U64{100}, p::U64{0xFFFFFFFFFFFFFFFFULL}, Id(1) ^ (1ULL << 52)}) { auto bad = bytes; p::Put64(bad.data() + 16, identity); CHECK(!p::Decode(bad.data(), bad.size(), output)); }
    auto forged = event; forged.sender = Id(1); CHECK(!network.clients[1].Receive(Id(0), forged, network.now, p::Lane::Messages).accepted);
    forged = event; forged.receiverNonce = 0; CHECK(!network.clients[1].Receive(Id(0), forged, network.now, p::Lane::Messages).accepted);
    forged = event; forged.nonce = 0; CHECK(!network.clients[1].Receive(Id(0), forged, network.now, p::Lane::Messages).accepted);
    p::Choice empty; CHECK(!p::ValidChoice(empty)); p::Choice invalid; invalid.sticker = Sticker(0); invalid.durationMs = 60000; CHECK(!network.clients[0].Submit(invalid, network.now));
    CHECK(network.clients[1].remoteEvents == 0);
    std::puts("PASS malformed framing, Steam IDs, gesture/sticker ranges, duration and session fields");
}
void HandshakeExpiryAndPendingExpiry() {
    Network network(2); network.Handshake(); p::Choice choice; choice.sticker = Sticker(1);
    CHECK(network.clients[0].Submit(choice, network.now)); network.Pump(false, true); CHECK(network.clients[0].PendingCount() == 1);
    network.now += p::RetryLifetimeMs; network.clients[0].Expire(network.now); CHECK(network.clients[0].PendingCount() == 0); CHECK(network.clients[0].dropped == 1);
    network.now = 100 + p::HandshakeMs; for (auto& client : network.clients) client.Expire(network.now);
    CHECK(network.clients[1].CompatibleCount(network.now) == 0); CHECK(PopupCount(network.clients[1]) == 0);
    const auto event = Event(network.clients[0], network.clients[1], 2); CHECK(!network.clients[1].Receive(Id(0), event, network.now, p::Lane::Messages).accepted);
    network.Handshake(); CHECK(network.clients[1].CompatibleCount(network.now) == 1);
    CHECK(network.clients[0].Submit(choice, network.now)); network.Pump(); CHECK(network.clients[1].remoteEvents == 2);
    std::puts("PASS handshake and retry expiry, fresh real hello re-enables delivery");
}
void InvalidRosterAndStableRefresh() {
    Network network(2); network.Handshake(); const auto nonce = network.clients[0].nonce;
    Roster(network.clients[0], 0, 2, 99999, 1, network.now); CHECK(network.clients[0].nonce == nonce); CHECK(network.clients[0].CompatibleCount(network.now) == 1);
    std::array<p::Binding, 2> bindings{{Binding(0, 0), Binding(0, 1)}};
    (void)network.clients[0].SetRoster(Id(0), 88, 1, bindings.data(), bindings.size(), network.now);
    CHECK(!network.clients[0].rosterReady); CHECK(network.clients[0].MemberCount() == 0);
    (void)network.clients[0].SetRoster(Id(0), 88, 1, bindings.data(), 17, network.now); CHECK(!network.clients[0].rosterReady);
    (void)network.clients[0].SetRoster(Id(0), 88, 1, nullptr, 1, network.now); CHECK(!network.clients[0].rosterReady);
    std::puts("PASS roster stability, duplicate identities, missing roster and invalid count fail closed");
}
void BriefRosterInterruption() {
    Network network(2); network.Handshake(); p::Choice choice; choice.sticker = Sticker(1);
    CHECK(network.clients[0].Submit(choice, network.now)); network.Pump();
    const auto previousNonce = network.clients[1].nonce;
    const auto seenEvent = Event(network.clients[0], network.clients[1]);
    network.clients[1].SuspendRoster(); CHECK(!network.clients[1].rosterReady); CHECK(PopupCount(network.clients[1]) == 0);
    CHECK(network.clients[1].ConnectedCount(network.now) == 0); CHECK(network.clients[1].CompatibleCount(network.now) == 0);
    CHECK(!network.clients[1].Submit(choice, network.now)); CHECK(!network.clients[1].Receive(Id(0), seenEvent, network.now, p::Lane::Messages).accepted);
    network.now += 200; Roster(network.clients[1], 1, 2, 88888, 1, network.now);
    CHECK(network.clients[1].nonce == previousNonce); CHECK(network.clients[1].CompatibleCount(network.now) == 0);
    network.Handshake(); CHECK(network.clients[1].CompatibleCount(network.now) == 1);
    const auto duplicate = network.clients[1].Receive(Id(0), seenEvent, network.now, p::Lane::Messages);
    CHECK(duplicate.accepted && duplicate.duplicate && !duplicate.event); CHECK(PopupCount(network.clients[1]) == 0);
    network.now += p::SendIntervalMs; CHECK(network.clients[0].Submit(choice, network.now)); network.Pump(); CHECK(network.clients[1].remoteEvents == 2);
    std::puts("PASS brief roster interruption: fail closed, stable binding nonce, new hello required, sequence fence retained");
}
}
void EmotePace() {
    Network network(2); network.Handshake(); p::Choice choice; choice.sticker = Sticker(0);
    for (unsigned i = 0; i < p::SendInWindow; ++i) {
        CHECK(network.clients[0].Submit(choice, network.now)); network.Pump(); CHECK(!network.clients[0].Submit(choice, network.now + p::SendIntervalMs - 1));
        network.now += p::SendIntervalMs; network.Handshake();
    }
    CHECK(!network.clients[0].Submit(choice, network.now)); CHECK(network.clients[1].remoteEvents == p::SendInWindow);
    // An older DLL sends one every 0.5 s: all acknowledged, only a few shown.
    Network old(2); old.Handshake(); unsigned shown = 0, excess = 0;
    for (unsigned i = 1; i <= 16; ++i) {
        const auto r = old.clients[1].Receive(Id(0), Event(old.clients[0], old.clients[1], i), old.now, p::Lane::Messages);
        CHECK(r.accepted && r.event); if (r.excess) ++excess; else ++shown;
        const auto* popup = Popup(old.clients[1], Id(0)); if (popup) CHECK(popup->serial <= p::ShowInWindow);
        old.now += 500; old.Handshake();
    }
    CHECK(shown == p::ShowInWindow && excess == 16 - shown);
    std::puts("PASS emote pace: sender limits, and an older sender's excess is acknowledged but not shown");
}
int main() {
    EmotePace();
    TwoPlayersBidirectional(); SixPlayersAllDirections(); NoHandshakeAndUnknownIdentity(); RetriesDeduplicateAndDoNotExtendTtl();
    SenderSessionReplacement(); ReceiverWorldAndBodyChangeWithUnchangedRemoteNonce(); LeaveRosterLossAndRejoin();
    SequenceAndClockBoundaries(); MalformedWireAndChoices(); HandshakeExpiryAndPendingExpiry(); InvalidRosterAndStableRefresh(); BriefRosterInterruption();
    std::printf("Protocol checks: %u, failures: %u\n", checks, failures);
    std::puts("Coverage is deterministic production-protocol simulation; native game replication and real Steam peers require in-game tests.");
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
