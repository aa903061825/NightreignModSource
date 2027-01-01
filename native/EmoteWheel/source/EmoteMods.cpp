#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "EmoteMods.h"
#include "EmoteConfig.h"
#include "EmoteJson.h"
#include "EmoteLibrary.h"
#include "EmoteModNote.h"
#include "EmoteSilence.h"
#include "../api/EldenNR_EmoteApiV1.h"
#include <array>
#include <atomic>
#include <mutex>
#include <vector>

namespace ew::mods {
namespace {
constexpr std::size_t MaximumMods = 16, ImagesPerMod = 32, MaximumImages = 64, MaximumTriggers = 64;
constexpr U64 WaitMs = 1000;      // how long one waits for its turn before it is dropped
constexpr U64 NewBodyMs = 2000;   // effects the game puts back on a fresh body don't count as new
constexpr U64 GapMs = 500;        // not looked for this long (loading, a borrowed body): start over from what is there

struct Mod { void* module = nullptr; std::wstring folder; std::string name; std::size_t images = 0; };
struct Image { std::uint32_t mod = 0; std::wstring path; };
struct Waiting { bool active = false; Hash sticker{}; U64 until = 0; char name[note::NameBytes + 1]{}; };
std::mutex lock;
std::vector<Mod> mods; std::vector<Image> images;
protocol::ModPace pace; Waiting waiting;
std::atomic<bool> enabled{true}, any{false}; std::atomic<std::uint32_t> duration{protocol::DurationMs};

struct Trigger { int effect = 0; std::uint32_t mod = 0, image = 0; };
// Filled once before `ready`; afterwards only the game thread touches them.
std::array<Trigger, MaximumTriggers> triggers{}; unsigned triggerCount = 0; std::atomic<bool> ready{false};
std::array<bool, MaximumTriggers> present{};
U64 bodyActor = 0, bodyHandle = 0, quietUntil = 0, lookedAt = 0;

std::mutex localLock; Choice local{}; U64 localAt = 0; std::atomic<bool> localWaiting{false};

std::wstring Wide(std::string_view text) {
    if (text.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), w.data(), n);
    return w;
}
std::wstring Parent(const std::wstring& path) {
    const auto end = path.find_last_not_of(L"\\/"); if (end == std::wstring::npos) return {};
    const auto cut = path.find_last_of(L"\\/", end); return cut == std::wstring::npos ? std::wstring() : path.substr(0, cut);
}
// Inside the mod's own folder: relative, no "..", no drive or stream, a picture by name.
std::wstring PicturePath(const std::wstring& folder, std::string_view file) {
    std::wstring w = Wide(file);
    if (w.empty() || w.size() > 200) return {};
    for (wchar_t& c : w) { if (c == L'/') c = L'\\'; if (c < 32 || wcschr(L":*?\"<>|", c)) return {}; }
    for (std::size_t at = 0; at <= w.size();) {
        auto end = w.find(L'\\', at); if (end == std::wstring::npos) end = w.size();
        const auto part = w.substr(at, end - at);
        if (part.empty() || part == L"." || part == L"..") return {};
        at = end + 1;
    }
    const auto dot = w.find_last_of(L'.'); if (dot == std::wstring::npos) return {};
    for (const wchar_t* ext : {L".gif", L".png", L".jpg", L".jpeg"}) if (_wcsicmp(w.c_str() + dot, ext) == 0) return folder + L"\\" + w;
    return {};
}
std::uint32_t AddMod(void* module, const std::wstring& folder, std::string_view shown) {
    const std::string name = note::CleanName(shown);
    if (folder.empty() || name.empty()) return 0;
    std::lock_guard<std::mutex> guard(lock);
    for (std::size_t i = 0; i < mods.size(); ++i) if (mods[i].module == module && _wcsicmp(mods[i].folder.c_str(), folder.c_str()) == 0) return static_cast<std::uint32_t>(i + 1);
    if (mods.size() >= MaximumMods) return 0;
    mods.push_back({module, folder, name, 0}); any = true;
    return static_cast<std::uint32_t>(mods.size());
}
std::uint32_t AddImage(std::uint32_t mod, std::string_view file) {
    std::wstring path; std::uint32_t id = 0;
    {
        std::lock_guard<std::mutex> guard(lock);
        if (!mod || mod > mods.size()) return 0;
        path = PicturePath(mods[mod - 1].folder, file); if (path.empty()) return 0;
        for (std::size_t i = 0; i < images.size(); ++i) if (images[i].mod == mod && _wcsicmp(images[i].path.c_str(), path.c_str()) == 0) return static_cast<std::uint32_t>(i + 1);
        if (images.size() >= MaximumImages || mods[mod - 1].images >= ImagesPerMod) return 0;
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return 0;
        images.push_back({mod, path}); ++mods[mod - 1].images; id = static_cast<std::uint32_t>(images.size());
    }
    library::AddModFile(path);
    return id;
}
std::int32_t Send(std::uint32_t mod, std::uint32_t image) {
    if (!enabled) return ENR_EMOTE_OFF;
    std::lock_guard<std::mutex> guard(lock);
    if (!mod || mod > mods.size() || !image || image > images.size() || images[image - 1].mod != mod) return ENR_EMOTE_INVALID;
    if (silence::Active()) return ENR_EMOTE_MUTED;
    Hash hash{}; if (!library::ModFile(images[image - 1].path, hash)) return ENR_EMOTE_NO_IMAGE;
    const U64 now = GetTickCount64();
    if (waiting.active || !pace.Ready(now)) return ENR_EMOTE_TOO_OFTEN;
    pace.Note(now);
    waiting = {}; waiting.active = true; waiting.sticker = hash; waiting.until = now + WaitMs;
    strncpy_s(waiting.name, mods[mod - 1].name.c_str(), _TRUNCATE);
    return ENR_EMOTE_QUEUED;
}

// ---- Author packs: effect -> picture ---------------------------------------------
std::wstring Environment(const wchar_t* name) {
    std::wstring value(32768, L'\0'); const DWORD n = GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size()));
    value.resize(n < value.size() ? n : 0); return value;
}
bool ReadJson(const std::wstring& path, json::Value& out) { std::string text; return config::ReadText(path, text) && json::Parse(text, out); }
// The launcher writes Runs/<run>/content-packs.json before it starts the game: which packs merged in this time.
std::wstring RunFile() {
    const std::wstring data = Parent(Environment(L"ELDENNR_SKINS_ROOT")), run = Environment(L"ELDENNR_PORTABLE2_LAUNCH");
    if (data.empty() || run.size() != 32) return {};
    for (const wchar_t c : run) if (!iswxdigit(c)) return {};
    return data + L"\\Runs\\" + run + L"\\content-packs.json";
}
void LoadPack(const std::wstring& content, const std::string& id) {
    const std::wstring root = Parent(content), folder = root + L"\\emotes", table = folder + L"\\emotes.json";
    if (root.empty() || GetFileAttributesW(table.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    json::Value list, manifest;
    const json::Value* rows = nullptr;
    if (!ReadJson(table, list) || list.Whole("api", 1, 1) != 1 || !(rows = list.Get("emotes")) || rows->kind != json::Value::Kind::Array) {
        Trace("MOD_EMOTES_REJECTED", "pack=%s|reason=emotes_json", id.c_str()); return;
    }
    std::string name; if (ReadJson(root + L"\\eldennr-mod.json", manifest)) name = manifest.Text("name");
    const std::uint32_t mod = AddMod(nullptr, folder, note::CleanName(name).empty() ? id : name);
    unsigned added = 0;
    for (std::size_t i = 0; i < rows->items.size(); ++i) {
        const auto& row = rows->items[i]; const int effect = row.Whole("effect", 1, 2147483647); const std::string file = row.Text("image");
        const char* problem = !effect ? "effect" : triggerCount >= triggers.size() ? "too_many" : nullptr;
        for (unsigned k = 0; !problem && k < triggerCount; ++k) if (triggers[k].effect == effect) problem = "effect_taken";
        const std::uint32_t image = problem ? 0 : AddImage(mod, file);
        if (!problem && !image) problem = "image";
        if (problem) { Trace("MOD_EMOTES_ROW", "pack=%s|row=%zu|effect=%d|problem=%s", id.c_str(), i, effect, problem); continue; }
        triggers[triggerCount++] = {effect, mod, image}; ++added;
    }
    Trace("MOD_EMOTES", "pack=%s|rows=%u|skipped=%zu", id.c_str(), added, rows->items.size() - added);
}
void LoadPacks() {
    const std::wstring file = RunFile(); json::Value run;
    if (file.empty() || !ReadJson(file, run) || !run.True("installed")) return;
    const json::Value* results = run.Get("results");
    if (results && results->kind == json::Value::Kind::Array)
        for (const auto& pack : results->items) if (pack.True("Applied")) LoadPack(Wide(pack.Text("Source")), note::CleanName(pack.Text("Id")));
    ready.store(triggerCount > 0, std::memory_order_release);
}
// ChrIns+0x190 -> SpecialEffect, +8 first entry; entry +8 id, +0x38 next. Same list and offsets as the game's own check
// 0x509150 (test [rcx+8]; cmp [rcx+8],edx; mov rcx,[rcx+38h]); InitializeGesture has matched the executable by then.
bool Look(U64 actor, std::array<bool, MaximumTriggers>& found) noexcept {
    __try {
        const U64 effects = *reinterpret_cast<const U64*>(actor + 0x190); if (!effects) return false;
        U64 entry = *reinterpret_cast<const U64*>(effects + 8);
        for (unsigned n = 0; entry && n < 2048; ++n, entry = *reinterpret_cast<const U64*>(entry + 0x38)) {
            const int id = *reinterpret_cast<const int*>(entry + 8);
            for (unsigned i = 0; i < triggerCount; ++i) if (triggers[i].effect == id) found[i] = true;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// ---- Exports for mods' DLLs --------------------------------------------------------
std::uint32_t __cdecl ApiOpen(void* module, const char* name) {
    try {
        wchar_t path[32768]{};
        if (!module || !name) return 0;
        const DWORD n = GetModuleFileNameW(static_cast<HMODULE>(module), path, static_cast<DWORD>(std::size(path)));
        if (!n || n >= std::size(path)) return 0;
        const std::uint32_t mod = AddMod(module, Parent(path), {name, strnlen(name, 256)});
        Trace("MOD_EMOTE_OPEN", "mod=%u|name=%s", mod, note::CleanName({name, strnlen(name, 256)}).c_str());
        return mod;
    } catch (...) { return 0; }
}
std::uint32_t __cdecl ApiImage(std::uint32_t mod, const char* file) {
    try {
        const std::uint32_t image = file ? AddImage(mod, {file, strnlen(file, 1024)}) : 0;
        if (!image) Trace("MOD_EMOTE_IMAGE", "mod=%u|image=0", mod);
        return image;
    } catch (...) { return 0; }
}
std::int32_t __cdecl ApiSend(std::uint32_t mod, std::uint32_t image) { try { return Send(mod, image); } catch (...) { return ENR_EMOTE_INVALID; } }
constexpr ENR_EmoteApi Api{sizeof(ENR_EmoteApi), ENR_EMOTE_REVISION, ApiOpen, ApiImage, ApiSend};
}

void Configure(bool on, std::uint32_t durationMs) noexcept { enabled = on; duration = durationMs; }
void Start(const std::wstring& root) noexcept {
    try { const auto s = config::Load(root + L"\\EmoteWheel.ini"); Configure(s.modEmotes, s.durationMs); LoadPacks(); }
    catch (...) { Trace("MOD_EMOTES_REJECTED", "reason=cpp_exception"); }
}
void Tick(U64 now) noexcept {
    Waiting next;
    { std::lock_guard<std::mutex> guard(lock); if (!waiting.active) return; next = waiting; }
    Choice choice; choice.sticker = next.sticker; choice.durationMs = duration;
    const ModSubmit result = enabled ? NetworkSubmitMod(choice, next.name) : ModSubmit::Unavailable;
    if (result == ModSubmit::Wait && now < next.until) return;
    if (result == ModSubmit::NoParty) {
        std::lock_guard<std::mutex> guard(localLock); local = choice; localAt = now; localWaiting = true;
    }
    if (result == ModSubmit::Sent || result == ModSubmit::NoParty) library::Request(choice.sticker);
    else Trace("MOD_EMOTE_DROPPED", "name=%s|reason=%s", next.name, result == ModSubmit::Wait ? "busy" : result == ModSubmit::Muted ? "muted" : "unavailable");
    std::lock_guard<std::mutex> guard(lock); waiting = {};
}
bool WantsEffects() noexcept { return ready.load(std::memory_order_acquire) && enabled; }
void Effects(U64 actor, U64 handle, U64 now) noexcept {
    std::array<bool, MaximumTriggers> found{};
    if (!Look(actor, found)) return;
    if (actor != bodyActor || handle != bodyHandle) { bodyActor = actor; bodyHandle = handle; quietUntil = now + NewBodyMs; }
    const bool learn = now < quietUntil || !lookedAt || now - lookedAt > GapMs;
    lookedAt = now;
    for (unsigned i = 0; i < triggerCount; ++i) {
        const bool fresh = found[i] && !present[i]; present[i] = found[i];
        if (!fresh || learn) continue;
        std::int32_t result = ENR_EMOTE_INVALID; try { result = Send(triggers[i].mod, triggers[i].image); } catch (...) {}
        Trace("MOD_EMOTE_EFFECT", "effect=%d|result=%d", triggers[i].effect, result);
    }
}
bool Any() noexcept { return any; }
bool LocalWaiting() noexcept { return localWaiting.load(std::memory_order_acquire); }
bool TakeLocal(Choice& choice, U64 now) noexcept {
    if (!LocalWaiting()) return false;
    std::lock_guard<std::mutex> guard(localLock); localWaiting = false; choice = local;
    return now < localAt + WaitMs; // the overlay was not drawing back then: too late now
}
}

extern "C" __declspec(dllexport) const ENR_EmoteApi* __cdecl EldenNR_EmoteApiV1(std::uint32_t size, std::uint32_t revision) {
    return revision == ENR_EMOTE_REVISION && size >= ENR_EMOTE_THROUGH(open) && size <= sizeof(ENR_EmoteApi) ? &ew::mods::Api : nullptr;
}
