#pragma once
// "A mod sent this one": goes out right before an emote event that a mod triggered (same reliable lane, so it is there first)
// and only names the mod. The receiver writes it next to the sticker in its log, so a reported picture is not taken for
// one the player chose. An older DLL drops the packet as malformed and shows the emote as always; the event is unchanged.
#include "EmoteChat.h"
#include "EmoteProtocol.h"
#include <cstring>
#include <string>
#include <string_view>

namespace ew::note {
using protocol::U64;
constexpr std::uint32_t Magic = 0x314E5745U; // EWN1
constexpr std::uint16_t Version = 1;
constexpr std::size_t WireBytes = 104, NameAt = 40, NameBytes = 32;
struct Note { U64 sender = 0, nonce = 0, receiverNonce = 0, sequence = 0; char name[NameBytes + 1]{}; };
using Bytes = std::array<std::uint8_t, WireBytes>;

// Cuts at a character boundary.
inline std::string_view Cut(std::string_view text, std::size_t bytes) noexcept {
    if (text.size() <= bytes) return text;
    while (bytes && (static_cast<unsigned char>(text[bytes]) & 0xC0) == 0x80) --bytes;
    return text.substr(0, bytes);
}
// One line, no control characters, at most NameBytes; empty when nothing visible is left.
inline std::string CleanName(std::string_view text) {
    std::string name(Cut(chat::Clean(text.data(), text.size()), NameBytes));
    while (!name.empty() && name.back() == ' ') name.pop_back();
    return name;
}
inline bool Is(const void* data, std::size_t size) noexcept { return data && size == WireBytes && protocol::Get32(static_cast<const std::uint8_t*>(data)) == Magic; }
inline Bytes Encode(const Note& n) noexcept {
    Bytes b{};
    protocol::Put32(b.data(), Magic); protocol::Put16(b.data() + 4, Version);
    const std::size_t length = strnlen(n.name, NameBytes); protocol::Put16(b.data() + 6, static_cast<std::uint16_t>(length));
    protocol::Put64(b.data() + 8, n.sender); protocol::Put64(b.data() + 16, n.nonce); protocol::Put64(b.data() + 24, n.receiverNonce); protocol::Put64(b.data() + 32, n.sequence);
    std::memcpy(b.data() + NameAt, n.name, length);
    return b;
}
inline bool Decode(const void* data, std::size_t size, Note& out) noexcept {
    if (!Is(data, size)) return false;
    const auto* p = static_cast<const std::uint8_t*>(data);
    const std::size_t length = protocol::Get16(p + 6);
    if (protocol::Get16(p + 4) != Version || length > NameBytes || !chat::ValidText(reinterpret_cast<const char*>(p + NameAt), length)) return false;
    Note n; n.sender = protocol::Get64(p + 8); n.nonce = protocol::Get64(p + 16); n.receiverNonce = protocol::Get64(p + 24); n.sequence = protocol::Get64(p + 32);
    if (!protocol::Individual(n.sender) || !n.nonce || !n.receiverNonce || !n.sequence) return false;
    std::memcpy(n.name, p + NameAt, length);
    out = n; return true;
}
// "名字 [MOD: 某某]" within 95 name bytes.
template<std::size_t Size> void Tag(char (&out)[Size], std::string_view player, const char* mod) noexcept {
    static_assert(Size >= 96);
    if (!mod || !*mod) { const auto n = Cut(player, 95); std::memcpy(out, n.data(), n.size()); out[n.size()] = 0; return; }
    const std::size_t name = strnlen(mod, NameBytes);
    const auto front = Cut(player, 95 - name - 8);
    std::size_t at = 0;
    auto put = [&](std::string_view s) { std::memcpy(out + at, s.data(), s.size()); at += s.size(); };
    put(front); put(front.empty() ? "[MOD: " : " [MOD: "); put({mod, name}); put("]"); out[at] = 0;
}
}
