#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// CPU-only animated sticker decoding shared by the game DLL, the preview and
// tests. Frames are fully composited (GIF disposal/offset/transparency) and
// downscaled so GPU memory per sticker stays bounded.
namespace ew::gif {
constexpr std::size_t MaximumFileBytes = 4u * 1024u * 1024u;
constexpr unsigned MaximumSourceDimension = 2048, MaximumSourceFrames = 1500;
constexpr unsigned MaximumFrames = 240;      // after merging, for GPU budget
constexpr unsigned DefaultCell = 192;        // longest edge of a decoded frame

struct Animation {
    unsigned width = 0, height = 0;          // decoded (downscaled) frame size
    unsigned sourceWidth = 0, sourceHeight = 0, sourceFrames = 0;
    std::vector<std::uint32_t> delaysMs;     // one per frame
    std::vector<std::uint8_t> rgba;          // frames * width * height * 4, straight alpha
    std::uint32_t totalMs = 0;
    std::size_t FrameCount() const noexcept { return delaysMs.size(); }
    const std::uint8_t* Frame(std::size_t i) const noexcept { return rgba.data() + i * width * height * 4; }
};
using Hash = std::array<std::uint8_t, 32>;

// Decodes GIF/PNG/JPG/WebP still or animated images. Returns false with a short
// reason for corrupt, oversized or unsupported data. Thread: any (initializes
// COM for itself when needed).
bool Decode(const void* data, std::size_t size, unsigned cell, Animation& out, std::string& reason);
// WebP is opened only from the player's own files: Windows' WebP codec is a Store add-on with a history of
// exploitable bugs (CVE-2023-4863), so teammates' WebP stickers are refused and the player's own are re-encoded before
// they are shared. ConvertWebp: one frame -> PNG, several -> looping GIF (256 colours, on/off transparency), shrunk until
// it fits MaximumFileBytes; `extension` is L".png" or L".gif".
bool IsWebp(const void* data, std::size_t size) noexcept;
bool ConvertWebp(const void* data, std::size_t size, std::vector<std::uint8_t>& out, const wchar_t*& extension, std::string& reason);
bool Sha256(const void* data, std::size_t size, Hash& out) noexcept;
std::string HashHex(const Hash& hash);
bool ParseHashHex(const char* text, Hash& out) noexcept;
// Frame index for a looping animation at the given elapsed milliseconds.
std::size_t FrameAt(const Animation& a, std::uint64_t elapsedMs) noexcept;
std::size_t FrameAt(const std::uint32_t* delays, std::size_t count, std::uint32_t totalMs, std::uint64_t elapsedMs) noexcept;
}
