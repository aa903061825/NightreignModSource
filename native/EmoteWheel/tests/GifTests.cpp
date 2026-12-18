// Decodes every GIF under a directory with the production decoder, checks
// invariants, and writes a contact sheet PNG of sampled frames for review.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../source/EmoteGif.h"
#include "WebpSamples.h"
#include <Windows.h>
#include <wincodec.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

static bool WritePng(const std::wstring& path, const std::vector<std::uint8_t>& rgba, unsigned w, unsigned h) {
    IWICImagingFactory* f = nullptr; IWICStream* s = nullptr; IWICBitmapEncoder* e = nullptr; IWICBitmapFrameEncode* fr = nullptr;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) &&
        SUCCEEDED(f->CreateStream(&s)) && SUCCEEDED(s->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e)) && SUCCEEDED(e->Initialize(s, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(e->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) && SUCCEEDED(fr->SetSize(w, h));
    std::vector<std::uint8_t> bgra(rgba);
    for (std::size_t i = 0; i < bgra.size(); i += 4) std::swap(bgra[i], bgra[i + 2]);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    ok = ok && SUCCEEDED(fr->SetPixelFormat(&fmt)) && fmt == GUID_WICPixelFormat32bppBGRA &&
        SUCCEEDED(fr->WritePixels(h, w * 4, static_cast<UINT>(bgra.size()), bgra.data())) &&
        SUCCEEDED(fr->Commit()) && SUCCEEDED(e->Commit());
    if (fr) fr->Release(); if (e) e->Release(); if (s) s->Release(); if (f) f->Release();
    return ok;
}

int wmain(int argc, wchar_t** argv) {
    (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    // Pure-function checks.
    {
        const std::uint32_t d[3] = {100, 50, 200};
        CHECK(ew::gif::FrameAt(d, 3, 350, 0) == 0);
        CHECK(ew::gif::FrameAt(d, 3, 350, 99) == 0);
        CHECK(ew::gif::FrameAt(d, 3, 350, 100) == 1);
        CHECK(ew::gif::FrameAt(d, 3, 350, 160) == 2);
        CHECK(ew::gif::FrameAt(d, 3, 350, 350 + 120) == 1);
        CHECK(ew::gif::FrameAt(d, 1, 0, 999) == 0);
        ew::gif::Hash h{}; const char text[] = "abc";
        CHECK(ew::gif::Sha256(text, 3, h));
        CHECK(ew::gif::HashHex(h) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        ew::gif::Hash back{}; CHECK(ew::gif::ParseHashHex(ew::gif::HashHex(h).c_str(), back) && back == h);
        CHECK(!ew::gif::ParseHashHex("zz", back));
        ew::gif::Animation a; std::string reason;
        const unsigned char junk[64] = {1, 2, 3};
        CHECK(!ew::gif::Decode(junk, sizeof(junk), 192, a, reason) && !reason.empty());
        CHECK(!ew::gif::Decode(nullptr, 0, 192, a, reason));
        // Only the sticker formats reach a decoder: a 1x1 GIF decodes, a 1x1 BMP (which WIC would open) does not.
        const unsigned char gif[] = {'G','I','F','8','9','a',1,0,1,0,0x80,0,0,0xff,0xff,0xff,0,0,0,'!',0xf9,4,1,0,0,0,0,
            ',',0,0,0,0,1,0,1,0,0,2,2,'D',1,0,';'};
        CHECK(ew::gif::Decode(gif, sizeof(gif), 192, a, reason) && a.width == 1 && a.height == 1);
        const unsigned char bmp[58] = {'B','M',58,0,0,0,0,0,0,0,54,0,0,0, 40,0,0,0, 1,0,0,0, 1,0,0,0, 1,0, 24,0, 0,0,0,0, 4,0,0,0,
            0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0xff,0};
        CHECK(!ew::gif::Decode(bmp, sizeof(bmp), 192, a, reason) && reason == "unsupported_format");
        // A GIF signature on something else still fails in the GIF decoder, not elsewhere.
        unsigned char fake[64] = {'G','I','F','8','9','a'};
        CHECK(!ew::gif::Decode(fake, sizeof(fake), 192, a, reason) && reason != "unsupported_format");
        CHECK(!ew::gif::IsWebp(gif, sizeof(gif)));
        std::vector<std::uint8_t> out; const wchar_t* ext = nullptr;
        CHECK(!ew::gif::ConvertWebp(gif, sizeof(gif), out, ext, reason) && reason == "not_webp" && out.empty());
    }
    // WebP: durations come from the container, each frame replaces the canvas, and the player's own WebP is
    // re-encoded (animation -> GIF, still -> PNG) before teammates see it.
    {
        const auto px = [](const ew::gif::Animation& x, std::size_t f, unsigned X, unsigned Y) { return x.Frame(f) + (static_cast<std::size_t>(Y) * x.width + X) * 4; };
        const auto is = [](const std::uint8_t* p, int r, int g, int b, int al) { return p[0] == r && p[1] == g && p[2] == b && p[3] == al; };
        ew::gif::Animation a; std::string reason;
        CHECK(ew::gif::IsWebp(kWebpAnim, sizeof(kWebpAnim)) && ew::gif::IsWebp(kWebpStill, sizeof(kWebpStill)));
        CHECK(ew::gif::Decode(kWebpAnim, sizeof(kWebpAnim), 192, a, reason) && a.FrameCount() == 2 && a.width == 8 && a.height == 8);
        if (a.FrameCount() == 2) {
            CHECK(a.delaysMs[0] == 70 && a.delaysMs[1] == 130);
            CHECK(is(px(a, 0, 1, 1), 255, 0, 0, 255) && px(a, 0, 6, 1)[3] == 0);
            CHECK(px(a, 1, 1, 1)[3] == 0 && is(px(a, 1, 6, 1), 0, 0, 255, 255)); // no red left over from frame 0
        }
        std::vector<std::uint8_t> out, again; const wchar_t* ext = nullptr;
        CHECK(ew::gif::ConvertWebp(kWebpAnim, sizeof(kWebpAnim), out, ext, reason) && ext && std::wstring(ext) == L".gif");
        CHECK(ew::gif::ConvertWebp(kWebpAnim, sizeof(kWebpAnim), again, ext, reason) && again == out); // same pick, same hash
        ew::gif::Animation g;
        CHECK(!out.empty() && !ew::gif::IsWebp(out.data(), out.size()) && ew::gif::Decode(out.data(), out.size(), 192, g, reason) && g.FrameCount() == 2 && g.width == 8);
        if (g.FrameCount() == 2) {
            CHECK(g.delaysMs[0] == 70 && g.delaysMs[1] == 130);
            CHECK(is(px(g, 0, 1, 1), 255, 0, 0, 255) && px(g, 0, 6, 1)[3] == 0);
            CHECK(px(g, 1, 1, 1)[3] == 0 && is(px(g, 1, 6, 1), 0, 0, 255, 255));
        }
        CHECK(ew::gif::ConvertWebp(kWebpStill, sizeof(kWebpStill), out, ext, reason) && ext && std::wstring(ext) == L".png");
        CHECK(!out.empty() && ew::gif::Decode(out.data(), out.size(), 192, g, reason) && g.FrameCount() == 1 && g.width == 8);
        if (g.FrameCount() == 1) CHECK(is(px(g, 0, 1, 1), 0, 200, 0, 255) && px(g, 0, 1, 6)[3] == 0);
    }
    if (argc < 2) { std::printf("GIF_TESTS failures=%d (no sample directory)\n", failures); return failures ? 1 : 0; }
    const fs::path dir = argv[1];
    const fs::path sheetDir = argc > 2 ? fs::path(argv[2]) : fs::path();
    unsigned files = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (!entry.is_regular_file()) continue;
        auto ext = entry.path().extension().wstring(); std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
        if (ext != L".gif" && ext != L".png") continue;
        std::ifstream in(entry.path(), std::ios::binary);
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        ew::gif::Animation a; std::string reason;
        const ULONGLONG t0 = GetTickCount64();
        const bool ok = ew::gif::Decode(bytes.data(), bytes.size(), ew::gif::DefaultCell, a, reason);
        const ULONGLONG t1 = GetTickCount64();
        ++files;
        std::printf("%ls bytes=%zu ok=%d reason=%s source=%ux%u frames=%u -> %ux%u frames=%zu total_ms=%u decode_ms=%llu\n",
            entry.path().filename().c_str(), bytes.size(), ok, reason.c_str(), a.sourceWidth, a.sourceHeight, a.sourceFrames,
            a.width, a.height, a.FrameCount(), a.totalMs, t1 - t0);
        CHECK(ok);
        if (!ok) continue;
        CHECK(a.width <= ew::gif::DefaultCell && a.height <= ew::gif::DefaultCell);
        CHECK(a.FrameCount() <= ew::gif::MaximumFrames);
        CHECK(a.rgba.size() == a.FrameCount() * a.width * a.height * 4);
        std::uint32_t sum = 0; for (auto d : a.delaysMs) sum += d;
        CHECK(sum == a.totalMs);
        bool anyOpaque = false; for (std::size_t i = 3; i < a.rgba.size(); i += 4 * 97) if (a.rgba[i] > 0) { anyOpaque = true; break; }
        CHECK(anyOpaque);
        if (!sheetDir.empty()) {
            const unsigned cols = 6, samples = 12, rows = 2;
            const unsigned cw = a.width, ch = a.height, W = cw * cols, H = ch * rows;
            std::vector<std::uint8_t> sheet(static_cast<std::size_t>(W) * H * 4);
            // Checkerboard reveals transparency handling.
            for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
                const std::uint8_t v = ((x / 12 + y / 12) & 1) ? 200 : 150; auto* p = &sheet[(static_cast<std::size_t>(y) * W + x) * 4];
                p[0] = p[1] = p[2] = v; p[3] = 255;
            }
            for (unsigned s = 0; s < samples; ++s) {
                const std::size_t f = a.FrameCount() * s / samples;
                const std::uint8_t* src = a.Frame(f);
                const unsigned ox = (s % cols) * cw, oy = (s / cols) * ch;
                for (unsigned y = 0; y < ch; ++y) for (unsigned x = 0; x < cw; ++x) {
                    const std::uint8_t* p = src + (static_cast<std::size_t>(y) * cw + x) * 4;
                    auto* q = &sheet[(static_cast<std::size_t>(oy + y) * W + ox + x) * 4];
                    const unsigned al = p[3];
                    for (int c = 0; c < 3; ++c) q[c] = static_cast<std::uint8_t>((p[c] * al + q[c] * (255 - al)) / 255);
                }
            }
            fs::create_directories(sheetDir);
            CHECK(WritePng((sheetDir / (entry.path().stem().wstring() + L".sheet.png")).wstring(), sheet, W, H));
        }
    }
    CHECK(files > 0);
    std::printf("GIF_TESTS files=%u failures=%d\n", files, failures);
    return failures ? 1 : 0;
}
