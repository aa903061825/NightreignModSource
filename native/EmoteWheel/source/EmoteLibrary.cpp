#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "EmoteLibrary.h"
#include "EmoteI18n.h"
#include <Windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#include <algorithm>
#include <atomic>
#include <deque>
#include <map>
#include <mutex>

namespace ew { void Trace(const char* stage, const char* format, ...) noexcept; }

namespace ew::library {
namespace {
constexpr std::uint64_t CacheBudgetBytes = 96ull * 1024 * 1024;
// Teammates re-offer every 15 s; a sticker fetched this run and offered within
// this window is never trimmed (deleting it would only fetch it again).
constexpr std::uint64_t PinMs = 60000;
constexpr unsigned MaximumCustom = 48;
struct Entry {
    Info info; std::wstring path; std::uint64_t writeTime = 0, touchedAt = 0; bool decodeQueued = false, wanted = false, fetchedThisRun = false;
};
std::mutex lock;
std::map<Hash, Entry> entries;
std::wstring rootDir, builtinDir, customDir, cacheDir;
unsigned decodeCell = 160;
std::atomic<std::uint64_t> version{1};
std::deque<Hash> decodeQueue;
HANDLE decodeEvent = nullptr, decodeThread = nullptr;
std::atomic<bool> stopping{false};
Counters counters;
struct Seen { std::uint64_t size = 0, writeTime = 0; Hash hash{}; bool ok = false; };
std::map<std::wstring, Seen> seen; // path -> last scan identity
std::atomic<bool> scanRequested{false};
std::map<std::wstring, Hash> modFiles; // path -> content (all zero: not read yet, or unreadable); under `lock`
std::mutex importLock; // one import or keep at a time (name picking)

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(std::max(0, n)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
bool ReadFileBytes(const std::wstring& path, std::vector<std::uint8_t>& out, std::uint64_t limit) {
    out.clear();
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{}; bool ok = GetFileSizeEx(f, &size) && size.QuadPart > 0 && static_cast<std::uint64_t>(size.QuadPart) <= limit;
    if (ok) {
        out.resize(static_cast<std::size_t>(size.QuadPart)); DWORD read = 0;
        ok = ReadFile(f, out.data(), static_cast<DWORD>(out.size()), &read, nullptr) && read == out.size();
    }
    CloseHandle(f);
    if (!ok) out.clear();
    return ok;
}
bool WriteFileBytes(const std::wstring& path, const std::vector<std::uint8_t>& data) {
    const std::wstring temp = path + L".part";
    HANDLE f = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0; const bool ok = WriteFile(f, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size();
    CloseHandle(f);
    if (!ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(temp.c_str()); return false; }
    return true;
}
bool StickerExtension(const wchar_t* name) {
    const wchar_t* dot = wcsrchr(name, L'.'); if (!dot) return false;
    return _wcsicmp(dot, L".gif") == 0 || _wcsicmp(dot, L".png") == 0 || _wcsicmp(dot, L".webp") == 0 || _wcsicmp(dot, L".jpg") == 0 ||
        _wcsicmp(dot, L".jpeg") == 0 || _wcsicmp(dot, L".sticker") == 0;
}
std::wstring Stem(const std::wstring& name) { const auto dot = name.find_last_of(L'.'); return dot == std::wstring::npos ? name : name.substr(0, dot); }
// A label is shown only for human file names, not hashes or plain numbers.
std::string LabelFor(const std::wstring& stem) {
    bool allHex = !stem.empty();
    for (wchar_t c : stem) if (!iswxdigit(c) && c != L'_' && c != L'-') { allHex = false; break; }
    return allHex ? std::string() : Utf8(stem);
}
bool ReplaceWebp(const std::wstring& path, const std::vector<std::uint8_t>& bytes, std::string& reason);
void QueueDecodeLocked(Entry& e) {
    if (e.info.state != State::Pending || e.decodeQueued) return;
    e.decodeQueued = true; decodeQueue.push_back(e.info.hash);
    if (decodeEvent) SetEvent(decodeEvent);
}
DWORD WINAPI DecodeWorker(void*) {
    (void)SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    while (!stopping.load()) {
        Hash hash{}; std::wstring path; bool have = false; Origin origin = Origin::Received;
        {
            std::lock_guard<std::mutex> guard(lock);
            // Wanted (visible) stickers jump the queue.
            auto it = std::find_if(decodeQueue.begin(), decodeQueue.end(), [](const Hash& h) { auto e = entries.find(h); return e != entries.end() && e->second.wanted; });
            if (it == decodeQueue.end()) it = decodeQueue.begin();
            if (it != decodeQueue.end()) { hash = *it; decodeQueue.erase(it); auto e = entries.find(hash); if (e != entries.end()) { path = e->second.path; origin = e->second.info.origin; have = true; } }
        }
        if (!have) { WaitForSingleObject(decodeEvent, 500); continue; }
        std::vector<std::uint8_t> bytes; std::string reason;
        auto animation = std::make_shared<gif::Animation>();
        bool ok = ReadFileBytes(path, bytes, gif::MaximumFileBytes), converted = false;
        if (!ok) reason = "read_failed";
        Hash actual{};
        if (ok && (!gif::Sha256(bytes.data(), bytes.size(), actual) || actual != hash)) { ok = false; reason = "content_changed"; }
        // A teammate's (or a mod's) WebP never reaches a decoder; one in the custom folder is swapped for a GIF/PNG copy (next scan shows it).
        if (ok && origin != Origin::Builtin && gif::IsWebp(bytes.data(), bytes.size())) {
            ok = false; reason = "webp_from_peer";
            if (origin == Origin::Custom) converted = ReplaceWebp(path, bytes, reason);
        }
        const ULONGLONG t0 = GetTickCount64();
        if (ok) ok = gif::Decode(bytes.data(), bytes.size(), decodeCell, *animation, reason);
        const ULONGLONG t1 = GetTickCount64();
        {
            std::lock_guard<std::mutex> guard(lock);
            auto e = entries.find(hash);
            if (e != entries.end()) {
                e->second.decodeQueued = false;
                if (ok) { e->second.info.state = State::Ready; e->second.info.animation = animation; }
                else { e->second.info.state = State::Failed; e->second.info.failure = reason; if (!converted) ++counters.failed; }
                // A received file that does not decode is not kept.
                if (!ok && e->second.info.origin == Origin::Received) DeleteFileW(e->second.path.c_str());
            }
        }
        version.fetch_add(1);
        Trace(ok ? "STICKER_DECODED" : converted ? "STICKER_WEBP_CONVERTED" : "STICKER_DECODE_FAILED", "hash=%.16s|frames=%zu|size=%ux%u|loop_ms=%u|source=%ux%u|decode_ms=%llu|reason=%s",
            gif::HashHex(hash).c_str(), animation->FrameCount(), animation->width, animation->height, animation->totalMs,
            animation->sourceWidth, animation->sourceHeight, t1 - t0, reason.c_str());
    }
    return 0;
}
// Adds or refreshes one file. Caller holds no lock (hashing reads the file).
void Consider(const std::wstring& path, Origin origin, std::uint64_t size, std::uint64_t writeTime, std::map<std::wstring, Seen>& next) {
    auto old = seen.find(path);
    if (old != seen.end() && old->second.size == size && old->second.writeTime == writeTime) { next[path] = old->second; return; }
    Seen s; s.size = size; s.writeTime = writeTime;
    std::vector<std::uint8_t> bytes;
    if (size > gif::MaximumFileBytes) { ++counters.skippedLarge; Trace("STICKER_SKIPPED", "reason=file_too_large|bytes=%llu|limit=%zu", size, gif::MaximumFileBytes); next[path] = s; return; }
    if (!ReadFileBytes(path, bytes, gif::MaximumFileBytes) || !gif::Sha256(bytes.data(), bytes.size(), s.hash)) { next[path] = s; return; }
    // A teammate's WebP cached before when they were still taken.
    if (origin == Origin::Received && gif::IsWebp(bytes.data(), bytes.size())) { DeleteFileW(path.c_str()); next[path] = s; return; }
    s.ok = true; next[path] = s;
    std::lock_guard<std::mutex> guard(lock);
    auto& e = entries[s.hash];
    const bool fresh = e.path.empty();
    // A built-in or custom copy outranks a received one with the same content.
    if (fresh || static_cast<int>(origin) < static_cast<int>(e.info.origin)) {
        e.path = path; e.info.origin = origin; e.writeTime = writeTime;
        const auto slash = path.find_last_of(L"\\/");
        e.info.file = origin == Origin::Received ? std::wstring() : (slash == std::wstring::npos ? path : path.substr(slash + 1));
        e.info.label = origin == Origin::Received ? std::string() : LabelFor(Stem(slash == std::wstring::npos ? path : path.substr(slash + 1)));
    }
    e.info.hash = s.hash; e.info.bytes = static_cast<std::uint32_t>(bytes.size());
    if (fresh) { e.info.state = State::Pending; if (origin < Origin::Mod) QueueDecodeLocked(e); } // the others when first shown
}
void ScanDirectory(const std::wstring& dir, Origin origin, std::map<std::wstring, Seen>& next, unsigned limit) {
    WIN32_FIND_DATAW data{}; HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return;
    std::vector<std::pair<std::wstring, WIN32_FIND_DATAW>> files;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (!StickerExtension(data.cFileName)) continue;
        files.push_back({data.cFileName, data});
    } while (FindNextFileW(find, &data));
    FindClose(find);
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return _wcsicmp(a.first.c_str(), b.first.c_str()) < 0; });
    unsigned n = 0;
    for (const auto& [name, d] : files) {
        if (++n > limit) break;
        const std::uint64_t size = (static_cast<std::uint64_t>(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
        const std::uint64_t time = (static_cast<std::uint64_t>(d.ftLastWriteTime.dwHighDateTime) << 32) | d.ftLastWriteTime.dwLowDateTime;
        Consider(dir + L"\\" + name, origin, size, time, next);
    }
}
void ScanModFiles(std::map<std::wstring, Seen>& next) {
    std::vector<std::wstring> files;
    { std::lock_guard<std::mutex> guard(lock); for (const auto& [path, hash] : modFiles) files.push_back(path); }
    for (const auto& path : files) {
        WIN32_FILE_ATTRIBUTE_DATA a{}; Hash hash{};
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) && !(a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            Consider(path, Origin::Mod, (static_cast<std::uint64_t>(a.nFileSizeHigh) << 32) | a.nFileSizeLow,
                (static_cast<std::uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime, next);
            if (const auto it = next.find(path); it != next.end() && it->second.ok) hash = it->second.hash;
        }
        std::lock_guard<std::mutex> guard(lock); modFiles[path] = hash;
    }
}
void TrimCache() {
    WIN32_FIND_DATAW data{}; HANDLE find = FindFirstFileW((cacheDir + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return;
    struct F { std::wstring path; std::uint64_t size, time; };
    std::vector<F> files; std::uint64_t total = 0;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::uint64_t size = (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        files.push_back({cacheDir + L"\\" + data.cFileName, size, (static_cast<std::uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime});
        total += size;
    } while (FindNextFileW(find, &data));
    FindClose(find);
    if (total <= CacheBudgetBytes) return;
    std::vector<std::wstring> pinned;
    {
        std::lock_guard<std::mutex> guard(lock); const std::uint64_t now = GetTickCount64();
        for (const auto& [h, e] : entries) if (e.fetchedThisRun && now >= e.touchedAt && now - e.touchedAt < PinMs) pinned.push_back(e.path);
    }
    std::sort(files.begin(), files.end(), [](const F& a, const F& b) { return a.time < b.time; });
    unsigned deleted = 0, kept = 0;
    for (const auto& f : files) {
        if (total <= CacheBudgetBytes * 3 / 4) break;
        if (std::any_of(pinned.begin(), pinned.end(), [&](const std::wstring& p) { return _wcsicmp(p.c_str(), f.path.c_str()) == 0; })) { ++kept; continue; }
        if (DeleteFileW(f.path.c_str())) { total -= f.size; ++deleted; }
    }
    Trace("CACHE_TRIMMED", "deleted=%u|kept_teammates=%u|bytes=%llu", deleted, kept, total);
}

class LibraryStore final : public transfer::Store {
public:
    bool Has(const Hash& hash) override { return library::Has(hash); }
    void Touch(const Hash& hash) override {
        std::lock_guard<std::mutex> guard(lock);
        auto e = entries.find(hash); if (e != entries.end()) e->second.touchedAt = GetTickCount64();
    }
    std::shared_ptr<const std::vector<std::uint8_t>> Bytes(const Hash& hash) override {
        std::wstring path;
        { std::lock_guard<std::mutex> guard(lock); auto e = entries.find(hash); if (e == entries.end()) return nullptr; path = e->second.path; }
        auto bytes = std::make_shared<std::vector<std::uint8_t>>();
        Hash actual{};
        if (!ReadFileBytes(path, *bytes, transfer::MaximumBytes) || !gif::Sha256(bytes->data(), bytes->size(), actual) || actual != hash) return nullptr;
        // Teammates refuse WebP; a custom one is shared once its GIF/PNG copy replaces it.
        if (gif::IsWebp(bytes->data(), bytes->size())) return nullptr;
        return bytes;
    }
    bool Complete(const Hash& hash, std::vector<std::uint8_t>&& bytes, transfer::U64 from) override {
        Hash actual{};
        if (bytes.empty() || bytes.size() > transfer::MaximumBytes || !gif::Sha256(bytes.data(), bytes.size(), actual) || actual != hash) {
            Trace("STICKER_RECEIVE_REJECTED", "hash=%.16s|from=%llu|reason=hash_mismatch|bytes=%zu", gif::HashHex(hash).c_str(), from, bytes.size());
            return false;
        }
        // Not even written to disk (see gif::IsWebp).
        if (gif::IsWebp(bytes.data(), bytes.size())) {
            Trace("STICKER_RECEIVE_REJECTED", "hash=%.16s|from=%llu|reason=webp|bytes=%zu", gif::HashHex(hash).c_str(), from, bytes.size());
            return false;
        }
        CreateDirectoryW((rootDir + L"\\cache").c_str(), nullptr); CreateDirectoryW(cacheDir.c_str(), nullptr);
        const std::string hex = gif::HashHex(hash);
        const std::wstring path = cacheDir + L"\\" + std::wstring(hex.begin(), hex.end()) + L".sticker";
        if (!WriteFileBytes(path, bytes)) { Trace("STICKER_RECEIVE_REJECTED", "hash=%.16s|reason=cache_write", gif::HashHex(hash).c_str()); return false; }
        {
            std::lock_guard<std::mutex> guard(lock);
            auto& e = entries[hash];
            if (e.path.empty()) { e.path = path; e.info.hash = hash; e.info.origin = Origin::Received; e.info.bytes = static_cast<std::uint32_t>(bytes.size()); e.info.state = State::Pending; ++counters.received; }
            if (e.info.origin == Origin::Received) { FILETIME ft{}; GetSystemTimeAsFileTime(&ft); e.writeTime = (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime; }
            else if (e.info.state == State::Failed) { e.path = path; e.info.state = State::Pending; e.info.failure.clear(); }
            e.fetchedThisRun = true; e.touchedAt = GetTickCount64();
            e.wanted = true; QueueDecodeLocked(e);
        }
        version.fetch_add(1);
        Trace("STICKER_RECEIVED", "hash=%.16s|from=%llu|bytes=%zu|verified_sha256=1", gif::HashHex(hash).c_str(), from, bytes.size());
        TrimCache();
        return true;
    }
} store;

bool FileExists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }
// Real image type from the content; received files carry no name.
const wchar_t* SniffExtension(const std::vector<std::uint8_t>& b) {
    if (b.size() >= 4 && b[0] == 'G' && b[1] == 'I' && b[2] == 'F' && b[3] == '8') return L".gif";
    if (b.size() >= 8 && b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G') return L".png";
    if (b.size() >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) return L".jpg";
    if (b.size() >= 12 && b[0] == 'R' && b[1] == 'I' && b[2] == 'F' && b[3] == 'F' && b[8] == 'W' && b[9] == 'E' && b[10] == 'B' && b[11] == 'P') return L".webp";
    return L".sticker";
}
unsigned CustomFileCount() {
    WIN32_FIND_DATAW data{}; HANDLE find = FindFirstFileW((customDir + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return 0;
    unsigned n = 0;
    do { if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && StickerExtension(data.cFileName)) ++n; } while (FindNextFileW(find, &data));
    FindClose(find);
    return n;
}
// "name.ext", then "name (2).ext", ... in the custom folder.
std::wstring FreeName(const std::wstring& stem, const std::wstring& ext) {
    std::wstring name = stem + ext;
    for (int k = 2; FileExists(customDir + L"\\" + name) && k < 1000; ++k) name = stem + L" (" + std::to_wstring(k) + L")" + ext;
    return name;
}
bool OwnCopy(const Hash& hash) {
    std::lock_guard<std::mutex> guard(lock);
    auto e = entries.find(hash); return e != entries.end() && e->second.info.origin < Origin::Mod;
}
// The player's own WebP (dropped into the folder, or imported before ) gets a "<name>.gif/.png" copy, and the
// original moves into "WebP 原图" beside it, out of the scan.
bool ReplaceWebp(const std::wstring& path, const std::vector<std::uint8_t>& bytes, std::string& reason) {
    std::vector<std::uint8_t> out; const wchar_t* ext = nullptr; Hash hash{};
    if (!gif::ConvertWebp(bytes.data(), bytes.size(), out, ext, reason)) return false;
    if (!gif::Sha256(out.data(), out.size(), hash)) { reason = "hash"; return false; }
    std::lock_guard<std::mutex> once(importLock);
    const std::wstring name = path.substr(path.find_last_of(L"\\/") + 1), stem = Stem(name);
    const std::wstring keep = customDir + L"\\WebP 原图"; // i18n-ignore: folder name
    if (!OwnCopy(hash) && !WriteFileBytes(customDir + L"\\" + FreeName(stem, ext), out)) { reason = "write_failed"; return false; }
    CreateDirectoryW(keep.c_str(), nullptr);
    std::wstring target = keep + L"\\" + name;
    for (int k = 2; FileExists(target) && k < 1000; ++k) target = keep + L"\\" + stem + L" (" + std::to_wstring(k) + L")" + name.substr(stem.size());
    if (!MoveFileExW(path.c_str(), target.c_str(), 0)) { reason = "move_failed"; return false; }
    scanRequested = true; reason = "webp_converted";
    return true;
}
}

void Start(const std::wstring& root, unsigned cell) {
    rootDir = root; decodeCell = cell;
    builtinDir = root + L"\\assets\\stickers";
    customDir = root + L"\\自定义表情"; // i18n-ignore: folder name
    cacheDir = root + L"\\cache\\stickers";
    CreateDirectoryW(customDir.c_str(), nullptr);
    stopping = false;
    if (!decodeEvent) decodeEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!decodeThread) decodeThread = CreateThread(nullptr, 0, DecodeWorker, nullptr, 0, nullptr);
    (void)Scan();
}
void Stop() {
    stopping = true; if (decodeEvent) SetEvent(decodeEvent);
    if (decodeThread) { WaitForSingleObject(decodeThread, 3000); CloseHandle(decodeThread); decodeThread = nullptr; }
}
bool Scan() {
    std::map<std::wstring, Seen> next;
    counters.skippedLarge = 0;
    ScanDirectory(builtinDir, Origin::Builtin, next, 64);
    ScanDirectory(customDir, Origin::Custom, next, MaximumCustom);
    ScanModFiles(next);
    ScanDirectory(cacheDir, Origin::Received, next, 512);
    bool changed = next.size() != seen.size();
    if (!changed) for (const auto& [path, s] : next) { auto it = seen.find(path); if (it == seen.end() || it->second.hash != s.hash) { changed = true; break; } }
    if (!changed) return false;
    {
        std::lock_guard<std::mutex> guard(lock);
        // Forget entries whose file vanished (custom deletions).
        for (auto it = entries.begin(); it != entries.end();) {
            bool present = false; for (const auto& [path, s] : next) if (s.ok && s.hash == it->first && path == it->second.path) { present = true; break; }
            if (!present) {
                bool elsewhere = false; std::wstring alt; Origin origin = Origin::Received;
                for (const auto& [path, s] : next) if (s.ok && s.hash == it->first) { elsewhere = true; alt = path; origin = path.rfind(builtinDir, 0) == 0 ? Origin::Builtin : path.rfind(customDir, 0) == 0 ? Origin::Custom : modFiles.contains(path) ? Origin::Mod : Origin::Received; break; }
                if (!elsewhere) { it = entries.erase(it); continue; }
                it->second.path = alt; it->second.info.origin = origin;
                { const auto cut = alt.find_last_of(L"\\/"); it->second.info.file = origin == Origin::Received ? std::wstring() : alt.substr(cut + 1); }
            }
            ++it;
        }
        counters.builtin = counters.custom = counters.mods = counters.received = 0;
        for (const auto& [h, e] : entries) {
            if (e.info.origin == Origin::Builtin) ++counters.builtin; else if (e.info.origin == Origin::Custom) ++counters.custom; else if (e.info.origin == Origin::Mod) ++counters.mods; else ++counters.received;
        }
    }
    seen.swap(next);
    version.fetch_add(1);
    Trace("STICKER_LIBRARY", "builtin=%u|custom=%u|mods=%u|received=%u|skipped_large=%u|custom_dir_ok=%u", counters.builtin, counters.custom, counters.mods, counters.received, counters.skippedLarge,
        GetFileAttributesW(customDir.c_str()) != INVALID_FILE_ATTRIBUTES ? 1U : 0U);
    return true;
}
std::vector<Info> Wheel() {
    std::vector<std::pair<std::wstring, Info>> list;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (const auto& [h, e] : entries) if (e.info.origin < Origin::Mod && e.info.state != State::Failed) list.push_back({e.path, e.info});
    }
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
        if (a.second.origin != b.second.origin) return static_cast<int>(a.second.origin) < static_cast<int>(b.second.origin);
        return _wcsicmp(a.first.c_str(), b.first.c_str()) < 0;
    });
    std::vector<Info> out; out.reserve(list.size());
    for (auto& item : list) out.push_back(std::move(item.second));
    return out;
}
bool Lookup(const Hash& hash, Info& out) {
    std::lock_guard<std::mutex> guard(lock);
    auto e = entries.find(hash); if (e == entries.end()) return false;
    out = e->second.info; return true;
}
bool Has(const Hash& hash, bool* builtin) {
    std::lock_guard<std::mutex> guard(lock);
    auto e = entries.find(hash);
    if (builtin) *builtin = e != entries.end() && e->second.info.origin == Origin::Builtin;
    return e != entries.end() && e->second.info.state != State::Failed;
}
void Request(const Hash& hash) {
    std::lock_guard<std::mutex> guard(lock);
    auto e = entries.find(hash); if (e == entries.end()) return;
    auto& info = e->second.info;
    // Pixels were dropped after a GPU upload that has since been evicted.
    if (info.state == State::Ready && (!info.animation || info.animation->rgba.empty())) info.state = State::Pending;
    e->second.wanted = true; QueueDecodeLocked(e->second);
}
void ReleasePixels(const Hash& hash) {
    std::lock_guard<std::mutex> guard(lock);
    auto e = entries.find(hash); if (e == entries.end() || !e->second.info.animation) return;
    const auto& full = *e->second.info.animation;
    if (full.rgba.empty()) return;
    auto slim = std::make_shared<gif::Animation>();
    slim->width = full.width; slim->height = full.height; slim->sourceWidth = full.sourceWidth; slim->sourceHeight = full.sourceHeight;
    slim->sourceFrames = full.sourceFrames; slim->delaysMs = full.delaysMs; slim->totalMs = full.totalMs;
    e->second.info.animation = slim;
}
void AddModFile(const std::wstring& path) {
    { std::lock_guard<std::mutex> guard(lock); modFiles.try_emplace(path); }
    scanRequested = true;
}
bool ModFile(const std::wstring& path, Hash& hash) {
    std::lock_guard<std::mutex> guard(lock);
    const auto file = modFiles.find(path); if (file == modFiles.end()) return false;
    const auto e = entries.find(file->second); if (e == entries.end() || e->second.info.state == State::Failed) return false;
    hash = file->second; return true;
}
std::vector<Info> ModStickers() {
    std::lock_guard<std::mutex> guard(lock); std::vector<Info> out;
    for (const auto& [h, e] : entries) if (e.info.origin == Origin::Mod && e.info.state != State::Failed) out.push_back(e.info);
    return out;
}
std::uint64_t Version() { return version.load(); }
std::vector<Info> Received() {
    std::vector<std::pair<std::uint64_t, Info>> list;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (const auto& [h, e] : entries) if (e.info.origin == Origin::Received && e.info.state != State::Failed) list.push_back({e.writeTime, e.info});
    }
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<Info> out; out.reserve(list.size());
    for (auto& item : list) out.push_back(std::move(item.second));
    return out;
}
std::wstring KeepReceived(const Hash& hash, std::string& failure) {
    std::lock_guard<std::mutex> once(importLock);
    std::wstring source;
    {
        std::lock_guard<std::mutex> guard(lock);
        auto e = entries.find(hash);
        if (e == entries.end()) { failure = T("这个表情已经不在了"); return {}; }
        if (e->second.info.origin != Origin::Received) { failure = T("已经在我的表情里"); return e->second.info.file; }
        source = e->second.path;
    }
    if (CustomFileCount() >= MaximumCustom) { failure = T("自定义表情已经有 48 个，先删掉几个"); return {}; }
    std::vector<std::uint8_t> bytes; Hash actual{};
    if (!ReadFileBytes(source, bytes, gif::MaximumFileBytes) || !gif::Sha256(bytes.data(), bytes.size(), actual) || actual != hash) { failure = T("读取失败"); return {}; }
    CreateDirectoryW(customDir.c_str(), nullptr);
    const std::wstring name = FreeName(TW(L"队友的表情"), SniffExtension(bytes)); // file name in the UI language
    const std::wstring path = customDir + L"\\" + name;
    if (!WriteFileBytes(path, bytes)) { failure = T("保存失败：文件夹没有写入权限"); return {}; }
    {
        std::lock_guard<std::mutex> guard(lock);
        auto e = entries.find(hash);
        if (e != entries.end() && e->second.info.origin == Origin::Received) {
            e->second.path = path; e->second.info.origin = Origin::Custom; e->second.info.file = name; e->second.info.label = LabelFor(Stem(name));
            if (counters.received) --counters.received;
            ++counters.custom;
            if (e->second.info.state == State::Pending) QueueDecodeLocked(e->second);
        }
    }
    version.fetch_add(1); scanRequested = true;
    Trace("STICKER_KEPT", "hash=%.16s|bytes=%zu", gif::HashHex(hash).c_str(), bytes.size());
    return name;
}
ImportReport Import(const std::vector<std::wstring>& files) {
    std::lock_guard<std::mutex> once(importLock);
    ImportReport r;
    CreateDirectoryW(customDir.c_str(), nullptr);
    unsigned count = CustomFileCount();
    std::vector<Hash> batch; // the same file picked twice in one go
    for (const auto& file : files) {
        const auto slash = file.find_last_of(L"\\/");
        const std::wstring name = slash == std::wstring::npos ? file : file.substr(slash + 1);
        if (!StickerExtension(name.c_str())) { ++r.unsupported; continue; }
        std::vector<std::uint8_t> bytes; Hash hash{};
        WIN32_FILE_ATTRIBUTE_DATA a{};
        if (GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &a) && ((static_cast<std::uint64_t>(a.nFileSizeHigh) << 32) | a.nFileSizeLow) > gif::MaximumFileBytes) { ++r.tooLarge; continue; }
        if (!ReadFileBytes(file, bytes, gif::MaximumFileBytes)) { ++r.failed; continue; }
        const auto dot = name.find_last_of(L'.');
        std::wstring ext = name.substr(dot);
        // Shared as GIF/PNG only (see gif::IsWebp); the copy keeps the picked file's name.
        if (gif::IsWebp(bytes.data(), bytes.size())) {
            std::vector<std::uint8_t> converted; const wchar_t* to = nullptr; std::string reason;
            if (!gif::ConvertWebp(bytes.data(), bytes.size(), converted, to, reason)) { ++r.unsupported; Trace("STICKER_IMPORT_WEBP", "ok=0|reason=%s", reason.c_str()); continue; }
            bytes.swap(converted); ext = to;
        }
        if (!gif::Sha256(bytes.data(), bytes.size(), hash)) { ++r.failed; continue; }
        if (OwnCopy(hash) || std::find(batch.begin(), batch.end(), hash) != batch.end()) { ++r.duplicate; continue; }
        // Reject what the wheel could not show (bad or unsupported image data).
        gif::Animation probe; std::string reason;
        if (!gif::Decode(bytes.data(), bytes.size(), 64, probe, reason)) { ++r.unsupported; continue; }
        if (count >= MaximumCustom) { ++r.full; continue; }
        if (!WriteFileBytes(customDir + L"\\" + FreeName(name.substr(0, dot), ext), bytes)) { ++r.failed; continue; }
        ++r.added; ++count; batch.push_back(hash);
    }
    if (r.added) scanRequested = true;
    Trace("STICKER_IMPORT", "added=%u|duplicate=%u|too_large=%u|unsupported=%u|full=%u|failed=%u", r.added, r.duplicate, r.tooLarge, r.unsupported, r.full, r.failed);
    return r;
}
bool TakeScanRequest() { return scanRequested.exchange(false); }
void RequestScan() { scanRequested = true; }
bool RecycleCustom(const std::wstring& file) {
    if (file.empty() || file.find_first_of(L"\\/:") != std::wstring::npos) return false;
    const std::wstring path = customDir + L"\\" + file;
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) { scanRequested = true; return true; }
    std::wstring from = path; from.push_back(L'\0'); // double-null terminated list
    SHFILEOPSTRUCTW op{}; op.wFunc = FO_DELETE; op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    const bool ok = SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted && GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;
    scanRequested = true;
    Trace("STICKER_RECYCLED", "ok=%u", ok ? 1U : 0U);
    return ok;
}
std::wstring CustomDirectory() { return customDir; }
transfer::Store& Store() { return store; }
Counters Count() { std::lock_guard<std::mutex> guard(lock); return counters; }
}
