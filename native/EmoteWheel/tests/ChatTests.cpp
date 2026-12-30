#include "../source/EmoteChat.h"
#ifdef _WIN32
#include "../source/EmoteFocusTrace.h"
#endif
#include <cstdio>
#include <deque>
#include <functional>
#include <string>
#include <vector>

// Party chat state machine: wire format, text rules, delivery (ack / retry /
// give up), duplicates, rate limits and session changes, over a fake network.
namespace c = ew::chat;
namespace p = ew::protocol;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool value, const char* expression, int line) { ++checks; if (!value) { ++failures; std::printf("FAIL line %d: %s\n", line, expression); } }
#define CHECK(value) Check((value), #value, __LINE__)
constexpr c::U64 Id(unsigned i) { return 76561197960265728ULL + 3000 + i; }
struct Client { c::Chat chat; c::U64 id = 0, nonce = 0; bool online = true; };
struct Net {
    std::vector<Client> clients; c::U64 now = 10000;
    std::function<bool(c::U64 from, c::U64 to, const c::Packet&)> drop;
    unsigned delivered = 0, rejected = 0;
    explicit Net(unsigned n) : clients(n) {
        for (unsigned i = 0; i < n; ++i) { clients[i].id = Id(i); clients[i].nonce = 0x1000 + i; clients[i].chat.SetSession(clients[i].id, clients[i].nonce); }
    }
    std::vector<c::PeerView> Views(unsigned self) const {
        std::vector<c::PeerView> v;
        for (unsigned i = 0; i < clients.size(); ++i) if (i != self) v.push_back({clients[i].id, clients[i].nonce, clients[i].online});
        return v;
    }
    Client* Find(c::U64 id) { for (auto& x : clients) if (x.id == id) return &x; return nullptr; }
    // Delivers queued packets the way the DLL does: decode, then the caller's authorization.
    void Pump(unsigned rounds = 4) {
        for (unsigned r = 0; r < rounds; ++r) {
            std::deque<std::pair<c::U64, c::Outgoing>> wire;
            for (auto& x : clients) { c::Outgoing o; while (x.chat.Pop(o)) wire.push_back({x.id, o}); }
            for (auto& [from, o] : wire) {
                Client* to = Find(o.peer); Client* sender = Find(from);
                if (!to || !sender || !to->online || (drop && drop(from, o.peer, o.packet))) continue;
                c::Header h; const char* text = nullptr;
                if (!c::Decode(o.packet.bytes.data(), o.packet.size, h, text)) { ++rejected; continue; }
                const auto result = to->chat.Receive(from, h, text, sender->nonce, "队友", now);
                if (result.accepted) ++delivered; else ++rejected;
            }
        }
    }
    void Tick() { for (unsigned i = 0; i < clients.size(); ++i) { const auto v = Views(i); clients[i].chat.Tick(now, v.data(), v.size()); } }
    c::SubmitResult Say(unsigned i, const std::string& text, bool phrase = false) {
        const auto v = Views(i); return clients[i].chat.Submit(c::Clean(text.data(), text.size()), phrase, "我", v.data(), v.size(), now);
    }
};
const c::Line* Last(const c::Chat& chat) { const c::Line* last = nullptr; chat.ForEachLine([&](const c::Line& l) { last = &l; }); return last; }
std::size_t Count(const c::Chat& chat) { std::size_t n = 0; chat.ForEachLine([&](const c::Line&) { ++n; }); return n; }

#ifdef _WIN32
void FocusTraceChecks() {
    namespace f = ew::focus_trace;
    CHECK(f::IsLoss(WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 1)) && !f::IsLoss(WM_ACTIVATE, WA_CLICKACTIVE));
    CHECK(f::IsLoss(WM_ACTIVATEAPP, FALSE) && !f::IsLoss(WM_ACTIVATEAPP, TRUE));
    CHECK(f::IsLoss(WM_KILLFOCUS, 1) && !f::IsLoss(WM_SETFOCUS, 0));
    CHECK(f::Age(1500, 1234) == 266 && f::Age(1500, 0) == -1);

    static f::Recorder log;
    for (unsigned i = 0; i < 15; ++i) log.Capture(nullptr, WM_KILLFOCUS, 0, 0, false, false);
    unsigned idle = 0;
    while (const auto* s = log.Take()) {
        ++idle;
        CHECK(!s->chat && !s->ime && s->exclusive == -1 && s->compositionMs == -1 && s->listMs == -1);
    }
    CHECK(idle == 10 && !log.Full());
    log.Capture(nullptr, WM_ACTIVATEAPP, FALSE, GetCurrentThreadId(), true, false);
    const auto* app = log.Take();
    CHECK(app && app->peer.tid == GetCurrentThreadId() && app->chat && !app->ime);

    // A message-only target exercises both HWND parameters without activating a window.
    HWND target = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    CHECK(target != nullptr);
    log.Fullscreen(GetTickCount64(), true);
    f::timing.ObserveImm(WM_IME_STARTCOMPOSITION, 0);
    f::timing.ObserveImm(WM_IME_NOTIFY, IMN_CHANGECANDIDATE);
    log.Capture(nullptr, WM_ACTIVATE, WA_INACTIVE, reinterpret_cast<LPARAM>(target), true, true);
    f::timing.ObserveImm(WM_IME_ENDCOMPOSITION, 0);
    log.Fullscreen(GetTickCount64(), false);
    log.Capture(nullptr, WM_KILLFOCUS, reinterpret_cast<WPARAM>(target), 0, false, true);
    if (target) DestroyWindow(target);
    f::timing = {};
    const auto* a = log.Take();
    const auto* b = log.Take();
    CHECK(a && a->peer.pid == GetCurrentProcessId() && a->peer.cls[0] && a->composing && a->compositionMs >= 0 && a->listMs >= 0);
    CHECK(b && b->peer.pid == GetCurrentProcessId() && b->peer.cls[0] && !b->composing && b->compositionMs >= 0);
    CHECK(a && b && a->exclusive == 1 && a->exclusiveMs >= 0 && b->exclusive == 0);
    for (unsigned i = 0; i < 40; ++i) log.Capture(nullptr, WM_KILLFOCUS, 0, 0, true, true);
    unsigned remaining = 0;
    while (log.Take()) ++remaining;
    CHECK(remaining == 17 && log.Full()); // draining never replenishes the 30 slots
}
#endif
}

int main() {
#ifdef _WIN32
    FocusTraceChecks();
#endif
    {   // text rules
        CHECK(c::ValidText("跟我来", std::strlen("跟我来")));
        CHECK(!c::ValidText("", 0) && !c::ValidText("   ", 3) && !c::ValidText("a\nb", 3) && !c::ValidText("\x7F", 1));
        CHECK(!c::ValidText("\xC0\xAF", 2));                 // overlong '/'
        CHECK(!c::ValidText("\xED\xA0\x80", 3));             // UTF-16 surrogate
        CHECK(!c::ValidText("a\xE2\x80\xAE" "b", 5));        // right-to-left override
        CHECK(!c::ValidText("\xE2\x80\x8B", 3));             // zero-width space only
        CHECK(c::Clean("  打   Boss\t吧 \n", 16) == "打 Boss 吧");
        CHECK(c::Clean("a\xE2\x80\xAE" "b", 5) == "ab");
        CHECK(c::Clean("\x01\x02  ", 4).empty());
        std::string many; for (int i = 0; i < 70; ++i) many += "字";
        const std::string cut = c::Clean(many.data(), many.size());
        CHECK(c::Codepoints(cut.data(), cut.size()) == c::MaximumCodepoints && cut.size() == 150 && c::ValidText(cut.data(), cut.size()));
        std::string ascii(200, 'x'); CHECK(c::Clean(ascii.data(), ascii.size()).size() == c::MaximumCodepoints);
        std::string broken = "好\xFF" "的"; CHECK(c::Clean(broken.data(), broken.size()) == "好的");
    }
    {   // wire format
        c::Header h; h.kind = c::Kind::Text; h.sender = Id(1); h.nonce = 5; h.receiverNonce = 6; h.sequence = 7; h.flags = c::FlagPhrase;
        const std::string text = "准备好了"; h.length = static_cast<std::uint16_t>(text.size());
        const auto p = c::Encode(h, text.data());
        CHECK(p.size == c::HeaderBytes + text.size() && c::IsChat(p.bytes.data(), p.size));
        c::Header back; const char* body = nullptr;
        CHECK(c::Decode(p.bytes.data(), p.size, back, body) && back.sequence == 7 && back.flags == c::FlagPhrase && std::string(body, back.length) == text);
        CHECK(!c::Decode(p.bytes.data(), p.size - 1, back, body));          // length mismatch
        auto bad = p; bad.bytes[44] = 1; CHECK(!c::Decode(bad.bytes.data(), bad.size, back, body)); // reserved must be zero
        bad = p; bad.bytes[c::HeaderBytes] = '\n'; CHECK(!c::Decode(bad.bytes.data(), bad.size, back, body)); // control char
        bad = p; bad.bytes[4] = 2; CHECK(!c::Decode(bad.bytes.data(), bad.size, back, body));   // version
        c::Header z = h; z.sender = 12345; CHECK(!c::Decode(c::Encode(z, text.data()).bytes.data(), p.size, back, body)); // not a Steam individual id
        c::Header ack = h; ack.kind = c::Kind::Ack; ack.flags = 0; ack.length = 0;
        const auto a = c::Encode(ack, nullptr); CHECK(a.size == c::HeaderBytes && c::Decode(a.bytes.data(), a.size, back, body) && !body);
        // The emote frame (104 bytes) and transfer frames never look like chat.
        std::uint8_t ewm2[104]{}; ewm2[0] = 0x45; ewm2[1] = 0x57; ewm2[2] = 0x4D; ewm2[3] = 0x32; CHECK(!c::IsChat(ewm2, sizeof(ewm2)));
    }
    {
        Net net(3);
        CHECK(net.Say(0, "跟我来", true) == c::SubmitResult::Sent);
        net.Pump();
        const c::Line* mine = Last(net.clients[0].chat);
        CHECK(mine && mine->local && mine->phrase && mine->peers == 2 && mine->acked == 2 && mine->failed == 0);
        for (unsigned i = 1; i < 3; ++i) { const c::Line* l = Last(net.clients[i].chat); CHECK(l && !l->local && l->member == Id(0) && std::string(l->text) == "跟我来" && l->phrase && std::string(l->name) == "队友"); }
        CHECK(net.clients[0].chat.PendingCount() == 0);
    }
    {   // lost packets are retried; a lost ack does not show the line twice
        Net net(2); int dropped = 0;
        net.drop = [&](c::U64 from, c::U64, const c::Packet& p) {
            c::Header h; const char* t = nullptr; c::Decode(p.bytes.data(), p.size, h, t);
            if (h.kind == c::Kind::Text && dropped < 1) { ++dropped; return true; }   // first send lost
            if (h.kind == c::Kind::Ack && from == Id(1) && dropped < 2) { ++dropped; return true; } // first ack lost
            return false;
        };
        CHECK(net.Say(0, "等等我") == c::SubmitResult::Sent);
        net.Pump();
        for (int k = 0; k < 4; ++k) { net.now += c::RetryMs; net.Tick(); net.Pump(); }
        CHECK(Count(net.clients[1].chat) == 1 && Last(net.clients[0].chat)->acked == 1 && net.clients[0].chat.retries >= 2 && net.clients[1].chat.PendingCount() == 0);
    }
    {   // an old teammate (never answers) is given up on after the lifetime
        Net net(3); net.drop = [](c::U64, c::U64 to, const c::Packet&) { return to == Id(2); };
        CHECK(net.Say(0, "这边有好东西") == c::SubmitResult::Sent);
        for (c::U64 t = 0; t <= c::LifetimeMs + c::RetryMs; t += 100) { net.now += 100; net.Tick(); net.Pump(); }
        const c::Line* mine = Last(net.clients[0].chat);
        CHECK(mine->peers == 2 && mine->acked == 1 && mine->failed == 1 && net.clients[0].chat.PendingCount() == 0 && net.clients[0].chat.expired == 1);
    }
    {   // nobody compatible: kept locally only
        Net net(2); net.clients[1].online = false;
        CHECK(net.Say(0, "谢谢") == c::SubmitResult::LocalOnly && Last(net.clients[0].chat)->peers == 0);
        c::Chat solo; CHECK(solo.Submit("先撤", false, "我", nullptr, 0, 5000) == c::SubmitResult::LocalOnly && Count(solo) == 1);
    }
    {   // sender limits: interval, 4 in ten seconds, 15 a minute
        Net net(2);
        CHECK(net.Say(0, "1") == c::SubmitResult::Sent); net.Pump();
        CHECK(net.Say(0, "2") == c::SubmitResult::TooFast);
        for (int k = 0; k < 3; ++k) { net.now += p::ChatIntervalMs; CHECK(net.Say(0, "x" + std::to_string(k)) == c::SubmitResult::Sent); net.Pump(); }
        net.now += p::ChatIntervalMs; CHECK(net.Say(0, "5") == c::SubmitResult::TooFast);
        net.now += p::WindowMs; CHECK(net.Say(0, "6") == c::SubmitResult::Sent); net.Pump();
        unsigned sent = 0; const auto from = net.now + p::MinuteMs; net.now = from;   // a fresh minute, trying four times a second
        for (; net.now < from + p::MinuteMs; net.now += 250) { if (net.Say(0, "y") == c::SubmitResult::Sent) ++sent; net.Tick(); net.Pump(); }
        CHECK(sent == p::SendInMinute && net.clients[1].chat.received == 5 + sent);   // a teammate gets every one of them
        CHECK(net.Say(0, "   ") == c::SubmitResult::Invalid);
    }
    {   // receiver limits a flood that ignores the sender's own limit
        Net net(2); c::Chat& rx = net.clients[1].chat; unsigned shown = 0;
        for (unsigned k = 1; k <= 30; ++k) {
            c::Header h; h.kind = c::Kind::Text; h.sender = Id(0); h.nonce = net.clients[0].nonce; h.receiverNonce = net.clients[1].nonce; h.sequence = k; h.length = 1;
            const auto r = rx.Receive(Id(0), h, "x", net.clients[0].nonce, "队友", net.now + k * 300);
            if (r.text) ++shown;
        }
        CHECK(shown == p::ShowInWindow);
        // Old sequence numbers and replays are not shown again.
        c::Header old; old.kind = c::Kind::Text; old.sender = Id(0); old.nonce = net.clients[0].nonce; old.receiverNonce = net.clients[1].nonce; old.sequence = 1; old.length = 1;
        const auto replay = rx.Receive(Id(0), old, "x", net.clients[0].nonce, "队友", net.now + 60000);
        CHECK(replay.accepted && replay.duplicate && !replay.text);
    }
    {   // wrong session or sender: rejected, nothing shown
        Net net(2); c::Chat& rx = net.clients[1].chat;
        c::Header h; h.kind = c::Kind::Text; h.sender = Id(0); h.nonce = net.clients[0].nonce; h.receiverNonce = 999; h.sequence = 1; h.length = 2;
        CHECK(!rx.Receive(Id(0), h, "hi", net.clients[0].nonce, "队友", net.now).accepted);
        h.receiverNonce = net.clients[1].nonce;
        CHECK(!rx.Receive(Id(5), h, "hi", net.clients[0].nonce, "队友", net.now).accepted);     // transport sender differs
        CHECK(!rx.Receive(Id(0), h, "hi", 77, "队友", net.now).accepted);                      // stale teammate session
        CHECK(Count(rx) == 0);
    }
    {   // a teammate who rebinds (new nonce) starts a fresh sequence; pending lines to the old session fail
        Net net(2);
        CHECK(net.Say(0, "a") == c::SubmitResult::Sent);
        net.clients[1].nonce = 0x2222; net.clients[1].chat.SetSession(net.clients[1].id, 0x2222);
        net.now += 100; net.Tick();
        CHECK(Last(net.clients[0].chat)->failed == 1 && net.clients[0].chat.PendingCount() == 0);
        c::Outgoing o; while (net.clients[0].chat.Pop(o)) {}
        net.now += p::ChatIntervalMs; CHECK(net.Say(0, "b") == c::SubmitResult::Sent); net.Pump();
        CHECK(Count(net.clients[1].chat) == 1 && std::string(Last(net.clients[1].chat)->text) == "b");
        // Our own rebind: the log stays, sequences restart.
        net.clients[0].nonce = 0x3333; net.clients[0].chat.SetSession(net.clients[0].id, 0x3333);
        CHECK(net.clients[0].chat.sequence == 0 && Count(net.clients[0].chat) == 2);
    }
    {   // the log keeps the newest LineCount lines; serials keep growing
        c::Chat chat;
        for (unsigned k = 0; k < c::LineCount + 5; ++k) chat.AddLocal("行", false, "我", 1000 + k);
        CHECK(Count(chat) == c::LineCount && chat.serial == c::LineCount + 5);
        c::U64 first = 0; chat.ForEachLine([&](const c::Line& l) { if (!first) first = l.serial; });
        CHECK(first == 6);
    }
    std::printf("Chat checks: %u, failures: %u\n", checks, failures);
    return failures ? 1 : 0;
}
