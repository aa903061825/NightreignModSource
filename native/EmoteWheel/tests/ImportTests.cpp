// Adding stickers from the settings panel: picked files (library::Import) and
// stickers kept from teammates (library::KeepReceived), in a scratch root.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../source/EmoteLibrary.h"
#include "WebpSamples.h"
#include <Windows.h>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
namespace fs = std::filesystem;
namespace ew { void Trace(const char*, const char*, ...) noexcept {} }
static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

static std::vector<std::uint8_t> Read(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void Write(const fs::path& p, const std::vector<std::uint8_t>& b) { std::ofstream f(p, std::ios::binary); f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size())); }
static unsigned CountFiles(const fs::path& dir) { unsigned n = 0; for (const auto& e : fs::directory_iterator(dir)) if (e.is_regular_file()) ++n; return n; }

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { std::printf("usage: ImportTests <sticker dir>\n"); return 2; }
    const fs::path stickers = argv[1];
    wchar_t temp[MAX_PATH]{}; GetTempPathW(MAX_PATH, temp);
    const fs::path root = fs::path(temp) / (L"EmoteImportTests-" + std::to_wstring(GetCurrentProcessId()));
    const fs::path picks = root / L"picks", custom = root / L"自定义表情";
    fs::remove_all(root);
    fs::create_directories(root / L"assets" / L"stickers"); fs::create_directories(picks);
    fs::copy_file(stickers / L"01.gif", root / L"assets" / L"stickers" / L"01.gif");
    fs::copy_file(stickers / L"01.gif", picks / L"same-as-builtin.gif");
    fs::copy_file(stickers / L"03.gif", picks / L"笑.gif");
    fs::copy_file(stickers / L"08.jpg", picks / L"图.jpeg");
    Write(picks / L"broken.png", std::vector<std::uint8_t>(64, 0x42));
    Write(picks / L"note.txt", std::vector<std::uint8_t>(16, 0x41));
    Write(picks / L"huge.gif", std::vector<std::uint8_t>(5u * 1024u * 1024u, 0x47));
    ew::library::Start(root.wstring(), 64);

    // Mixed pick: one new GIF, one .jpeg, the same GIF twice, a built-in copy, junk, too large.
    auto r = ew::library::Import({(picks / L"笑.gif").wstring(), (picks / L"图.jpeg").wstring(), (picks / L"笑.gif").wstring(), (picks / L"same-as-builtin.gif").wstring(),
        (picks / L"broken.png").wstring(), (picks / L"note.txt").wstring(), (picks / L"huge.gif").wstring()});
    CHECK(r.added == 2); CHECK(r.duplicate == 2); CHECK(r.unsupported == 2); CHECK(r.tooLarge == 1); CHECK(r.failed == 0);
    CHECK(fs::exists(custom / L"笑.gif")); CHECK(fs::exists(custom / L"图.jpeg")); CHECK(CountFiles(custom) == 2);
    CHECK(ew::library::TakeScanRequest()); CHECK(!ew::library::TakeScanRequest());
    CHECK(ew::library::Scan());
    bool listed = false; for (const auto& s : ew::library::Wheel()) if (s.file == L"笑.gif" && s.origin == ew::library::Origin::Custom) listed = true;
    CHECK(listed);
    // Picking it again after the scan is a duplicate, not "笑 (2).gif".
    r = ew::library::Import({(picks / L"笑.gif").wstring()});
    CHECK(r.added == 0 && r.duplicate == 1); CHECK(CountFiles(custom) == 2);

    // A teammate's sticker arrives, then is kept.
    const auto bytes = Read(stickers / L"05.gif");
    ew::library::Hash hash{}; CHECK(ew::gif::Sha256(bytes.data(), bytes.size(), hash));
    auto copy = bytes; CHECK(ew::library::Store().Complete(hash, std::move(copy), 7));
    auto received = ew::library::Received();
    CHECK(received.size() == 1 && received[0].hash == hash);
    std::string failure;
    const std::wstring name = ew::library::KeepReceived(hash, failure);
    CHECK(name == L"队友的表情.gif"); CHECK(failure.empty());
    CHECK(fs::exists(custom / name) && Read(custom / name) == bytes);
    CHECK(ew::library::Received().empty());
    ew::library::Info info{}; CHECK(ew::library::Lookup(hash, info) && info.origin == ew::library::Origin::Custom && info.file == name);
    // The next scan keeps it as the player's own (the cache copy does not win back).
    (void)ew::library::Scan();
    CHECK(ew::library::Lookup(hash, info) && info.origin == ew::library::Origin::Custom && info.file == name);
    CHECK(ew::library::Received().empty());
    failure.clear(); CHECK(ew::library::KeepReceived(hash, failure) == name && !failure.empty()); // already kept

    // WebP. One dropped into the folder is swapped for a PNG/GIF copy; the original moves to "WebP 原图".
    const std::vector<std::uint8_t> anim(kWebpAnim, kWebpAnim + sizeof(kWebpAnim)), still(kWebpStill, kWebpStill + sizeof(kWebpStill));
    Write(custom / L"拖进来.webp", still);
    (void)ew::library::Scan();
    for (int k = 0; k < 200 && !(fs::exists(custom / L"拖进来.png") && !fs::exists(custom / L"拖进来.webp")); ++k) Sleep(25);
    CHECK(fs::exists(custom / L"拖进来.png")); CHECK(!fs::exists(custom / L"拖进来.webp")); CHECK(Read(custom / L"WebP 原图" / L"拖进来.webp") == still);
    (void)ew::library::Scan();
    bool png = false, webp = false;
    for (const auto& s : ew::library::Wheel()) { png = png || s.file == L"拖进来.png"; webp = webp || s.file.find(L".webp") != std::wstring::npos; }
    CHECK(png); CHECK(!webp);
    // Picked WebP: stored as GIF under its own name; the still one converts to the same bytes as the dropped one (duplicate).
    Write(picks / L"动.webp", anim); Write(picks / L"静.webp", still);
    r = ew::library::Import({(picks / L"动.webp").wstring(), (picks / L"静.webp").wstring()});
    CHECK(r.added == 1 && r.duplicate == 1);
    CHECK(fs::exists(custom / L"动.gif")); CHECK(!fs::exists(custom / L"动.webp")); CHECK(!fs::exists(custom / L"静.png"));
    // A teammate's WebP is refused before it is written; one cached by an older version goes on the next scan.
    ew::library::Hash webpHash{}; CHECK(ew::gif::Sha256(anim.data(), anim.size(), webpHash));
    auto webpCopy = anim; CHECK(!ew::library::Store().Complete(webpHash, std::move(webpCopy), 7));
    CHECK(!ew::library::Has(webpHash)); CHECK(ew::library::Received().empty());
    const fs::path old = root / L"cache" / L"stickers" / (std::wstring(L"0123") + L".sticker");
    Write(old, anim); (void)ew::library::Scan();
    CHECK(!fs::exists(old)); CHECK(ew::library::Received().empty());

    // Cache over 96 MB: oldest files go first, but a sticker fetched this run that a
    // teammate keeps offering stays even when it is the oldest (else it is fetched again).
    {
        const fs::path cache = root / L"cache" / L"stickers";
        const auto now = fs::file_time_type::clock::now();
        const auto offered = Read(stickers / L"06.gif"); ew::library::Hash offeredHash{}; CHECK(ew::gif::Sha256(offered.data(), offered.size(), offeredHash));
        auto offeredCopy = offered; CHECK(ew::library::Store().Complete(offeredHash, std::move(offeredCopy), 7));
        ew::library::Store().Touch(offeredHash);
        const std::string hex = ew::gif::HashHex(offeredHash);
        const fs::path offeredFile = cache / (std::wstring(hex.begin(), hex.end()) + L".sticker");
        CHECK(fs::exists(offeredFile)); fs::last_write_time(offeredFile, now - std::chrono::hours(240));
        const fs::path stale = cache / L"stale.sticker";
        Write(stale, std::vector<std::uint8_t>(1u << 20, 0x5A)); fs::last_write_time(stale, now - std::chrono::hours(200));
        for (int k = 0; k < 10; ++k) {
            const fs::path filler = cache / (L"filler" + std::to_wstring(k) + L".sticker");
            Write(filler, std::vector<std::uint8_t>(10u << 20, static_cast<std::uint8_t>(k))); fs::last_write_time(filler, now - std::chrono::hours(24) + std::chrono::minutes(k));
        }
        const auto trigger = Read(stickers / L"09.gif"); ew::library::Hash triggerHash{}; CHECK(ew::gif::Sha256(trigger.data(), trigger.size(), triggerHash));
        auto triggerCopy = trigger; CHECK(ew::library::Store().Complete(triggerHash, std::move(triggerCopy), 8));
        std::uintmax_t total = 0; unsigned fillers = 0;
        for (const auto& e : fs::directory_iterator(cache)) { total += e.file_size(); if (e.path().filename().wstring().rfind(L"filler", 0) == 0) ++fillers; }
        CHECK(fs::exists(offeredFile)); CHECK(!fs::exists(stale));
        CHECK(!fs::exists(cache / L"filler0.sticker")); CHECK(fs::exists(cache / L"filler9.sticker"));
        CHECK(total <= 72ull * 1024 * 1024 && fillers >= 6);
        for (int k = 0; k < 10; ++k) { std::error_code ec; fs::remove(cache / (L"filler" + std::to_wstring(k) + L".sticker"), ec); }
    }

    // Folder full (48 files): a valid pick is refused.
    for (int k = CountFiles(custom); k < 48; ++k) Write(custom / (L"pad" + std::to_wstring(k) + L".png"), std::vector<std::uint8_t>(8, static_cast<std::uint8_t>(k)));
    r = ew::library::Import({(stickers / L"07.gif").wstring()});
    CHECK(r.added == 0 && r.full == 1);

    ew::library::Stop();
    std::error_code ec; fs::remove_all(root, ec);
    std::printf("Import checks: %d, failures: %d\n", checks, failures);
    return failures ? 1 : 0;
}
