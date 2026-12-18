#pragma once
// In-game lobby: the launcher renders its own lobby page offscreen (WebView2 visual hosting) and hands each frame to
// the game through shared D3D11 textures; the game (EmoteWheel, D3D12) draws the newest one and sends input back over
// a named pipe. This header is the shared-memory contract; both sides include it.
//
// Names (session namespace; the game pid in every name, so two games never mix; the launcher's session number in the
// GPU object names, so a restarted launcher never collides with objects the game still holds):
//   Local\EldenNR.InGameLobby.<pid>.map                        this Header
//   Local\EldenNR.InGameLobby.<pid>.<session>.written          fence the launcher signals after writing a texture
//   Local\EldenNR.InGameLobby.<pid>.<session>.read             fence the game signals after its last use of a texture
//   Local\EldenNR.InGameLobby.<pid>.<session>.g<gen>.t<i>      texture i of generation gen (B8G8R8A8, premultiplied)
//
// Handshake (no GPU waits on the game's queue, so a stuck launcher can never stall the game):
//   Launcher: picks a texture that is neither `index` nor `claim` and whose readTicket the read fence has passed,
//             copies the frame in, signals `written`, stores slots[i].written, then sets index = i.
//   Game:     draws texture `claim` (the one on screen). When `index` is newer and its written value has completed
//             (CPU check), it sets claim = index, re-reads index (if it moved, puts claim back), draws it, signals
//             `read` after the frame and stores slots[i].readTicket.
// Generation changes (resize): the launcher sets index = -1, creates new textures, then bumps generation; the game
// reopens the textures and starts with claim = -1. A new session (launcher restarted the capture): everything reopens.
#include <cstdint>

namespace igl {
constexpr std::uint32_t kMagic = 0x4C474945u; // "EIGL"
constexpr std::uint32_t kVersion = 1;
constexpr int kTextures = 3;
constexpr wchar_t kPipeName[] = L"\\\\.\\pipe\\EldenNR.InGameLobby.v1";
constexpr wchar_t kNamePrefix[] = L"Local\\EldenNR.InGameLobby.";

struct Slot {
    volatile std::uint64_t written;    // `written` fence value once this texture holds its frame
    volatile std::uint64_t readTicket; // `read` fence value the game signals after its last frame using this texture
};

struct Header {
    std::uint32_t magic;
    std::uint32_t version;
    volatile long session;             // 0 while the launcher sets up; GPU object names carry it
    volatile long generation;          // 0: no textures yet
    volatile std::uint32_t width;      // of this generation's textures, physical pixels
    volatile std::uint32_t height;
    volatile long index;               // texture holding the newest frame, -1 none
    volatile long claim;               // texture the game has on screen, -1 none (game writes)
    volatile long long frames;         // frames published (launcher writes)
    Slot slots[kTextures];
    volatile std::uint32_t writerPid;
    volatile std::uint32_t reserved[15];
};
static_assert(sizeof(Header) % 8 == 0, "Header layout");
}
