#pragma once
#include "EmoteGif.h"
#include "EmoteTransfer.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Sticker files on disk: built-in pack, the player's custom folder and the
// cache of stickers received from teammates. Decoding runs on a private
// background thread; every public call is thread-safe and never blocks on it.
namespace ew::library {
using Hash = gif::Hash;
// Order = who names a picture that is in several places. Mod: registered by a mod (EmoteMods.cpp), never on the wheel.
enum class Origin { Builtin, Custom, Mod, Received };
enum class State { Pending, Ready, Failed };
struct Info {
    Hash hash{}; std::string label; Origin origin = Origin::Builtin; State state = State::Pending;
    std::wstring file; // file name (built-in/custom), used by the wheel layout
    std::uint32_t bytes = 0; std::shared_ptr<const gif::Animation> animation; std::string failure;
};
// Root = directory holding the DLL (or the preview exe).
void Start(const std::wstring& root, unsigned cell = 160);
void Stop();
// Periodic directory rescan (cheap when nothing changed). Returns true if the
// wheel list changed.
bool Scan();
// Stickers shown in the wheel: built-in first, then custom, each by file name.
std::vector<Info> Wheel();
bool Lookup(const Hash& hash, Info& out);
bool Has(const Hash& hash, bool* builtin = nullptr);
// Ensure the sticker is decoded soon (no-op if ready/failed/unknown).
void Request(const Hash& hash);
// Drop decoded pixels once uploaded to the GPU (keeps size/timing metadata).
void ReleasePixels(const Hash& hash);
// Mod pictures: registered by path, read by the next scan. ModFile gives the content hash once it is read and not broken.
void AddModFile(const std::wstring& path);
bool ModFile(const std::wstring& path, Hash& hash);
std::vector<Info> ModStickers();
std::uint64_t Version();
std::wstring CustomDirectory();
// Stickers received from teammates that are not in the player's own folders, newest first.
std::vector<Info> Received();
// Copies a received sticker into the custom folder so it can go on the wheel.
// Returns the new file name (the entry becomes Custom at once), or empty with a reason.
std::wstring KeepReceived(const Hash& hash, std::string& failure);
// Copies picked image files into the custom folder (any thread; the next scan lists them).
struct ImportReport { unsigned added = 0, duplicate = 0, tooLarge = 0, unsupported = 0, full = 0, failed = 0; };
ImportReport Import(const std::vector<std::wstring>& files);
// Set by Import so the owner rescans right away instead of on its 2 s timer.
bool TakeScanRequest();
void RequestScan();
// Moves a custom sticker file to the Recycle Bin (slow: call off the render thread).
bool RecycleCustom(const std::wstring& file);
transfer::Store& Store();
struct Counters { unsigned builtin = 0, custom = 0, mods = 0, received = 0, failed = 0, skippedLarge = 0; };
Counters Count();
}
