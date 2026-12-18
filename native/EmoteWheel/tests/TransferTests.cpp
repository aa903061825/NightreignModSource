#include "../source/EmoteTransfer.h"
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <random>

namespace t = ew::transfer;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool value, const char* expression, int line) { ++checks; if (!value) { ++failures; std::printf("FAIL line %d: %s\n", line, expression); } }
#define CHECK(value) Check((value), #value, __LINE__)
constexpr t::U64 Id(unsigned i) { return 76561197960265728ULL + 2000 + i; }
t::Hash HashOf(const std::vector<std::uint8_t>& bytes) {
    // Test-only digest: FNV over content spread into 32 bytes (production verifies SHA-256).
    t::Hash h{}; std::uint64_t v = 1469598103934665603ULL;
    for (auto b : bytes) { v ^= b; v *= 1099511628211ULL; }
    for (unsigned i = 0; i < 32; ++i) { h[i] = static_cast<std::uint8_t>(v >> ((i % 8) * 8)); if (i % 8 == 7) v = v * 6364136223846793005ULL + 1; }
    h[0] |= 1; return h;
}
std::vector<std::uint8_t> Blob(std::size_t size, unsigned seed) {
    std::mt19937 rng(seed); std::vector<std::uint8_t> b(size); for (auto& x : b) x = static_cast<std::uint8_t>(rng()); return b;
}
struct FakeStore : t::Store {
    std::map<t::Hash, std::shared_ptr<const std::vector<std::uint8_t>>> files;
    unsigned completions = 0, verifyFailures = 0, touches = 0; bool corruptNext = false;
    bool Has(const t::Hash& h) override { return files.count(h) != 0; }
    void Touch(const t::Hash&) override { ++touches; }
    std::shared_ptr<const std::vector<std::uint8_t>> Bytes(const t::Hash& h) override { auto it = files.find(h); return it == files.end() ? nullptr : it->second; }
    bool Complete(const t::Hash& h, std::vector<std::uint8_t>&& bytes, t::U64) override {
        if (HashOf(bytes) != h) { ++verifyFailures; return false; }
        files[h] = std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes)); ++completions; return true;
    }
    t::Hash Add(std::vector<std::uint8_t> bytes) { const auto h = HashOf(bytes); files[h] = std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes)); return h; }
};
struct Client { FakeStore store; t::Manager manager{store}; };
struct Net {
    std::vector<std::unique_ptr<Client>> clients; t::U64 now = 1000;
    std::function<bool(const t::Outgoing&)> drop;
    explicit Net(unsigned n) {
        for (unsigned i = 0; i < n; ++i) clients.push_back(std::make_unique<Client>());
        for (unsigned i = 0; i < n; ++i) { clients[i]->manager.SetIdentity(Id(i), 500 + i); for (unsigned j = 0; j < n; ++j) if (i != j) clients[i]->manager.SetPeerNonce(Id(j), 500 + j); }
    }
    unsigned Index(t::U64 id) { for (unsigned i = 0; i < clients.size(); ++i) if (Id(i) == id) return i; return 999; }
    void Step(unsigned ticks = 1) {
        for (unsigned k = 0; k < ticks; ++k) {
            now += 20;
            for (auto& c : clients) c->manager.Tick(now);
            for (unsigned i = 0; i < clients.size(); ++i) {
                t::Outgoing o;
                while (clients[i]->manager.Pop(o)) {
                    if (drop && drop(o)) continue;
                    t::Header h; const std::uint8_t* payload = nullptr;
                    CHECK(t::Decode(o.bytes.data(), o.bytes.size(), h, payload));
                    const unsigned to = Index(o.peer); if (to >= clients.size()) continue;
                    clients[to]->manager.Receive(Id(i), h, payload, now);
                }
            }
        }
    }
};
void UrgentTransfer() {
    Net net(2); const auto blob = Blob(2893387, 1); const auto hash = net.clients[0]->store.Add(blob);
    net.clients[0]->manager.Used(hash, net.now); // the owner just sent it
    net.clients[1]->manager.Need(hash, Id(0), 0, true, net.now);
    float progress = 0; CHECK(net.clients[1]->manager.State(hash, progress) == t::Status::Queued);
    net.Step(5); CHECK(net.clients[1]->manager.State(hash, progress) == t::Status::Receiving && progress > 0 && progress < 1);
    net.Step(400);
    CHECK(net.clients[1]->store.Has(hash)); CHECK(net.clients[1]->store.completions == 1);
    CHECK(*net.clients[1]->store.Bytes(hash) == blob);
    CHECK(net.clients[1]->manager.IncomingCount() == 0 && net.clients[0]->manager.StreamCount() == 0);
    // Pacing: one 8 KiB chunk per 20 ms tick => ~354 ticks for 2.9 MB.
    CHECK(net.clients[0]->manager.bytesSent == blob.size());
    CHECK(net.clients[1]->manager.Prefetched(Id(0)) == 0);
    std::puts("PASS urgent 2.9 MB transfer: paced chunks, exact bytes, no leftover state");
}
void PrefetchOffers() {
    Net net(3); std::vector<t::Hash> hashes;
    for (unsigned i = 0; i < 3; ++i) hashes.push_back(net.clients[0]->store.Add(Blob(20000 + i * 1000, 10 + i)));
    for (const auto& h : hashes) for (unsigned peer : {1u, 2u}) net.clients[0]->manager.Offer(Id(peer), h, static_cast<std::uint32_t>(net.clients[0]->store.Bytes(h)->size()), net.now);
    net.clients[0]->manager.Offer(Id(1), hashes[0], 20000, net.now + 10); // repeat suppressed
    net.Step(200);
    for (unsigned c : {1u, 2u}) for (const auto& h : hashes) CHECK(net.clients[c]->store.Has(h));
    CHECK(net.clients[1]->store.completions == 3 && net.clients[2]->store.completions == 3);
    CHECK(net.clients[1]->manager.Prefetched(Id(0)) == 20000 + 21000 + 22000);
    net.clients[1]->manager.Clear(); CHECK(net.clients[1]->manager.Prefetched(Id(0)) == 20000 + 21000 + 22000); // per game run
    // A repeated offer of a sticker already held only touches it (keeps it in the cache).
    const unsigned touches = net.clients[1]->store.touches;
    net.clients[0]->manager.Offer(Id(1), hashes[0], 20000, net.now + t::OfferRepeatMs); net.Step(5);
    CHECK(net.clients[1]->store.touches == touches + 1 && net.clients[1]->store.completions == 3);
    std::puts("PASS prefetch offers to two peers, duplicate offer suppressed, totals kept per run, re-offer touches");
}
void LossAndStallRecovery() {
    Net net(2); const auto blob = Blob(100000, 3); const auto hash = net.clients[0]->store.Add(blob);
    unsigned dropped = 0;
    net.drop = [&](const t::Outgoing& o) { if (o.header.kind == t::Kind::Chunk && (o.header.offset / t::ChunkBytes) % 3 == 1 && dropped < 4) { ++dropped; return true; } return false; };
    net.clients[0]->manager.Used(hash, net.now);
    net.clients[1]->manager.Need(hash, Id(0), 100000, true, net.now);
    net.Step(600);
    CHECK(dropped == 4); CHECK(net.clients[1]->store.Has(hash)); CHECK(*net.clients[1]->store.Bytes(hash) == blob);
    std::puts("PASS dropped chunks: stall re-request from first missing chunk, exact bytes");
}
void MissingAndCorruptAndDrop() {
    Net net(2); t::Hash unknown{}; unknown[0] = 9; unknown[5] = 7;
    net.clients[1]->manager.Need(unknown, Id(0), 0, true, net.now); net.Step(10);
    float progress = 0; CHECK(net.clients[1]->manager.State(unknown, progress) == t::Status::Failed);
    net.clients[1]->manager.Need(unknown, Id(0), 0, true, net.now); CHECK(net.clients[1]->manager.IncomingCount() == 0); // retry backoff
    // Owner serves different bytes under the requested hash -> verify fails, discarded.
    const auto real = Blob(30000, 4); const auto hash = HashOf(real);
    net.clients[0]->store.files[hash] = std::make_shared<const std::vector<std::uint8_t>>(Blob(30000, 5));
    net.clients[0]->manager.Used(hash, net.now);
    net.clients[1]->manager.Need(hash, Id(0), 30000, true, net.now); net.Step(50);
    CHECK(!net.clients[1]->store.Has(hash)); CHECK(net.clients[1]->store.verifyFailures == 1);
    // Sender leaves mid-transfer: receiver forgets, sender stops streaming.
    const auto big = Blob(500000, 6); const auto bigHash = net.clients[0]->store.Add(big);
    net.clients[1]->manager.Need(bigHash, Id(0), 0, true, net.now); net.Step(10);
    net.clients[1]->manager.Drop(Id(0)); net.clients[0]->manager.Drop(Id(1));
    CHECK(net.clients[1]->manager.IncomingCount() == 0 && net.clients[0]->manager.StreamCount() == 0);
    std::puts("PASS missing sticker, retry backoff, hash-mismatch discard, peer drop cleanup");
}
void MalformedHeaders() {
    t::Header h; h.kind = t::Kind::Chunk; h.sender = Id(0); h.nonce = 1; h.receiverNonce = 2; h.hash[0] = 1; h.total = 100; h.offset = 0; h.length = 50;
    std::vector<std::uint8_t> payload(50, 7); auto bytes = t::Encode(h, payload.data());
    t::Header out; const std::uint8_t* p = nullptr;
    CHECK(t::Decode(bytes.data(), bytes.size(), out, p) && p && out.length == 50);
    CHECK(!t::Decode(bytes.data(), bytes.size() - 1, out, p));
    { auto bad = bytes; bad[0] ^= 1; CHECK(!t::Decode(bad.data(), bad.size(), out, p)); }
    { auto bad = bytes; t::Put32(bad.data() + 72, 60); CHECK(!t::Decode(bad.data(), bad.size(), out, p)); }
    { auto bad = bytes; t::Put32(bad.data() + 64, t::MaximumBytes + 1); CHECK(!t::Decode(bad.data(), bad.size(), out, p)); }
    { auto bad = bytes; t::Put32(bad.data() + 68, 80); CHECK(!t::Decode(bad.data(), bad.size(), out, p)); }
    { auto bad = bytes; t::Put32(bad.data() + 76, 1); CHECK(!t::Decode(bad.data(), bad.size(), out, p)); }
    { auto bad = bytes; t::Put16(bad.data() + 6, 9); CHECK(!t::Decode(bad.data(), bad.size(), out, p)); }
    { auto zero = h; zero.hash = {}; auto b = t::Encode(zero, payload.data()); CHECK(!t::Decode(b.data(), b.size(), out, p)); }
    { auto big = h; big.length = t::ChunkBytes + 1; big.total = t::ChunkBytes * 2; std::vector<std::uint8_t> pl(t::ChunkBytes + 1); auto b = t::Encode(big, pl.data()); CHECK(!t::Decode(b.data(), b.size(), out, p)); }
    { t::Header w = h; w.kind = t::Kind::Want; w.length = 0; w.offset = 100; auto b = t::Encode(w); CHECK(!t::Decode(b.data(), b.size(), out, p)); }
    CHECK(t::IsTransfer(bytes.data(), bytes.size()) && !t::IsTransfer("EWM2", 4));
    // Spoofed sender id is rejected by the manager.
    FakeStore store; t::Manager m(store); m.SetIdentity(Id(1), 2);
    m.Receive(Id(5), out, p, 1); CHECK(m.rejected == 1);
    std::puts("PASS malformed transfer headers, oversize/out-of-range fields, spoofed sender");
}
void ConcurrencyLimit() {
    Net net(2); std::vector<t::Hash> hashes;
    for (unsigned i = 0; i < 5; ++i) hashes.push_back(net.clients[0]->store.Add(Blob(40000, 20 + i)));
    for (const auto& h : hashes) { net.clients[0]->manager.Used(h, net.now); net.clients[1]->manager.Need(h, Id(0), 0, true, net.now); }
    net.Step(1);
    unsigned receiving = 0; for (const auto& h : hashes) { float pr; if (net.clients[1]->manager.State(h, pr) == t::Status::Receiving) ++receiving; }
    CHECK(receiving == t::MaximumIncoming);
    net.Step(200); for (const auto& h : hashes) CHECK(net.clients[1]->store.Has(h));
    std::puts("PASS at most two concurrent incoming transfers, queue drains");
}
void PrefetchPacing() {
    Net net(2); const auto blob = Blob(1000000, 30); const auto hash = net.clients[0]->store.Add(blob);
    net.clients[0]->manager.Offer(Id(1), hash, static_cast<std::uint32_t>(blob.size()), net.now);
    net.Step(150); // 3 s
    const auto slow = net.clients[0]->manager.bytesSent;
    CHECK(slow >= 2 * t::PrefetchBytesPerSecond && slow <= 3 * t::PrefetchBytesPerSecond + 2 * t::ChunkBytes);
    CHECK(!net.clients[1]->store.Has(hash));
    // The owner sends it now: the same transfer switches to full speed.
    net.clients[0]->manager.Used(hash, net.now); net.clients[1]->manager.Need(hash, Id(0), 0, true, net.now);
    net.Step(150);
    CHECK(net.clients[1]->store.Has(hash) && *net.clients[1]->store.Bytes(hash) == blob);
    CHECK(net.clients[1]->manager.Prefetched(Id(0)) == 0); // finished as urgent
    // A use expires after a minute: prefetch of that sticker is paced again.
    Net later(2); const auto hash2 = later.clients[0]->store.Add(blob);
    later.clients[0]->manager.Used(hash2, later.now); later.now += t::RecentUseMs;
    later.clients[0]->manager.Offer(Id(1), hash2, static_cast<std::uint32_t>(blob.size()), later.now);
    later.Step(50);
    CHECK(later.clients[0]->manager.bytesSent > 0 && later.clients[0]->manager.bytesSent <= t::PrefetchBytesPerSecond + 2 * t::ChunkBytes);
    std::puts("PASS prefetch paced at 64 KB/s per teammate, full speed once the owner sends it, use expires");
}
void PrefetchBudget() {
    FakeStore store; t::Manager m(store); m.SetIdentity(Id(1), 501); m.SetPeerNonce(Id(0), 500); m.SetPeerNonce(Id(2), 502);
    // Nine 4 MB offers from one teammate: eight fit in 32 MB, the ninth waits until it is sent.
    std::vector<t::Hash> hashes;
    for (unsigned i = 0; i < 9; ++i) { t::Hash h{}; h[0] = 1; h[1] = static_cast<std::uint8_t>(i + 1); hashes.push_back(h); m.Need(h, Id(0), t::MaximumBytes, false, 1000); }
    CHECK(m.IncomingCount() == 8);
    m.Need(hashes[8], Id(0), 0, true, 1000); CHECK(m.IncomingCount() == 9);
    t::Hash other{}; other[0] = 2; m.Need(other, Id(2), t::MaximumBytes, false, 1000); CHECK(m.IncomingCount() == 10);
    CHECK(store.touches == 11);
    std::puts("PASS prefetch capped at 32 MB per teammate; sent stickers and other teammates unaffected");
}
}
int main() {
    UrgentTransfer(); PrefetchOffers(); LossAndStallRecovery(); MissingAndCorruptAndDrop(); MalformedHeaders(); ConcurrencyLimit(); PrefetchPacing(); PrefetchBudget();
    std::printf("Transfer checks: %u, failures: %u\n", checks, failures);
    return failures ? 1 : 0;
}
