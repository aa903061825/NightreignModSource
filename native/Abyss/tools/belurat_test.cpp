// Offline checks for the Belurat port: the hand-built stubs (written to a file for a disassembler), the
// author's tables as rewritten, the terrain draw's pure parts and the nightlord levels.
// usage: AbyssBeluratTests.exe <stubs.bin>   → prints the stub offsets, exits 1 on a failed check
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "abyss_belurat.h"
#include "abyss_lord_repeat.h"
#include "abyss_terrain_draw.h"
#include "abyss_training_more.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    // ---- stubs at a fixed fake address (the image at 0x140000000, the page right past it) ----
    constexpr std::uintptr_t base = 0x140000000ull, pageAt = 0x147C60000ull;
    std::vector<std::uint8_t> page(0x1000, 0);
    // handlers at recognisable addresses
    const auto s = belurat::BuildStubs(page.data(), page.size(), base, 0x7FF000000010ull, 0x7FF000000020ull, 0x7FF000000030ull,
                                       0x7FF000000040ull, 0x7FF000000050ull, 0x7FF000000060ull, 0x7FF000000070ull, 0x7FF000000080ull);
    CHECK(s.ok);
    auto off = [&](std::uintptr_t a) { return unsigned(a - reinterpret_cast<std::uintptr_t>(page.data())); };
    std::printf("STUBS|used=%zu|page=%llx|smallBase=%x|town=%x|livePoint=%x|resultPoint=%x|drawParam=%x|atlas=%x|atlasReload=%x|grace=%x,%x,%x\n", s.used,
                static_cast<unsigned long long>(pageAt), off(s.smallBase), off(s.town), off(s.livePoint), off(s.resultPoint), off(s.drawParam), off(s.atlas),
                off(s.atlasReload), off(s.grace[0]), off(s.grace[1]), off(s.grace[2]));
    if (argc > 1) {
        if (FILE* f = std::fopen(argv[1], "wb")) { std::fwrite(page.data(), 1, s.used, f); std::fclose(f); }
        else { std::printf("FAIL cannot write %s\n", argv[1]); ++failures; }
    }
    // SceneAllocator10's call: its own small stub, written next to the page dump as <stubs.bin>.scene
    std::vector<std::uint8_t> scene(0x40, 0);
    const std::size_t sceneUsed = belurat::BuildSceneHeapStub(scene.data(), scene.size(), base);
    CHECK(sceneUsed == 34);
    std::printf("SCENE_HEAP_STUB|used=%zu\n", sceneUsed);
    if (argc > 1) {
        const std::string path = std::string(argv[1]) + ".scene";
        if (FILE* f = std::fopen(path.c_str(), "wb")) { std::fwrite(scene.data(), 1, sceneUsed, f); std::fclose(f); }
        else { std::printf("FAIL cannot write %s\n", path.c_str()); ++failures; }
    }
    //训练场「更多」: the stub in place of the menu loop's lea, written as <stubs.bin>.training
    std::vector<std::uint8_t> more(0x100, 0);
    const std::size_t moreUsed = training_more::BuildStub(more.data(), more.size(), 0x7FF000000090ull, base + training_more::kLeaRva + 7);
    CHECK(moreUsed == 148);
    std::printf("TRAINING_MORE_STUB|used=%zu\n", moreUsed);
    if (argc > 1) {
        const std::string path = std::string(argv[1]) + ".training";
        if (FILE* f = std::fopen(path.c_str(), "wb")) { std::fwrite(more.data(), 1, moreUsed, f); std::fclose(f); }
        else { std::printf("FAIL cannot write %s\n", path.c_str()); ++failures; }
    }

    // ---- the author's tables ----
    CHECK(belurat::VariantOf(0x3C2A2400) == 0x3C2A2460);
    CHECK(belurat::VariantOf(0x3C2B2700) == 0x3C2B2760);
    CHECK(belurat::VariantOf(0x3C151301) == 0x3C151361);
    CHECK(belurat::VariantOf(0x3C0A0902) == 0x3C0A0962);
    CHECK(belurat::VariantOf(0x3C2A2800) == 0);
    // mutation row layer (0xE72430 + Belurat 16 -> 6)
    CHECK(belurat::RowLayerOf(604237, 16) == 6 && belurat::RowLayerOf(604237, 15) == 5 && belurat::RowLayerOf(604237, 11) == 1);
    CHECK(belurat::RowLayerOf(604237, 0) == 0 && belurat::RowLayerOf(604237, 10) == 0 && belurat::RowLayerOf(604237, 17) == 0);
    CHECK(belurat::RowLayerOf(0, 16) == 0 && belurat::RowLayerOf(0, 15) == 0 && belurat::RowLayerOf(604237, -1) == 0);
    int big = 0;
    for (std::uint32_t x = 0x20; x < 0x30; ++x)
        for (std::uint32_t y = 0x20; y < 0x30; ++y) big += belurat::BigTile60(0x3C000060u | (x << 16) | (y << 8));
    CHECK(big == 8);
    CHECK(belurat::BigTile60(0x3C2A2460) && belurat::BigTile60(0x3C2B2760) && !belurat::BigTile60(0x3C2A2450) && !belurat::BigTile60(0x3D2A2460));
    CHECK(belurat::TownName(L"m60_42_36_00") && belurat::TownName(L"m60_43_37_50") && belurat::TownName(L"m60_42_37_60"));
    CHECK(!belurat::TownName(L"m60_44_36_00") && !belurat::TownName(L"m60_42_38_00") && !belurat::TownName(L"m60_42_36_10") && !belurat::TownName(L"m60_42_36_000"));
    CHECK(belurat::GraceIndex(0x3D2F4BE8) == 0 && belurat::GraceIndex(0x3DC7DE84) == 4 && belurat::GraceIndex(0x3D3E8E2E) == 6 && belurat::GraceIndex(1) == -1);
    belurat::Game g;
    g.ok = true; g.b46 = 5; g.b44 = 2; g.pattern = 5210;
    CHECK(belurat::Loose(g) && !belurat::Strict(g) && belurat::Live(g) && belurat::Result(5, g) && !belurat::Result(4, g));
    g.pattern = 340;
    CHECK(!belurat::Loose(g) && !belurat::Live(g) && belurat::Result(6, g));
    g.b46 = 6; g.b44 = 0;
    CHECK(belurat::Loose(g) && belurat::Strict(g) && !belurat::Live(g));

    // ---- terrain draw ----
    CHECK(terrain_draw::EffectiveLord(8, false) == 0 && terrain_draw::EffectiveLord(8, true) == 8 && terrain_draw::EffectiveLord(3, false) == 3);
    CHECK(terrain_draw::BeluratSet(0) == 6 && terrain_draw::BeluratSet(7) == 76 && terrain_draw::BeluratSet(8) == 1086 && terrain_draw::BeluratSet(9) == 1096);
    const std::uint8_t allBits = 0x3E, no3[2] = {0x3E, 0x36};
    CHECK(terrain_draw::MaskAllows(&allBits, &allBits + 1) == terrain::kAllOn);
    CHECK(terrain_draw::MaskAllows(no3, no3 + 2) == std::uint8_t(terrain::kAllOn & ~terrain::Bit(3)));
    CHECK(terrain_draw::MaskAllows(nullptr, nullptr) == terrain::kAllOn);
    terrain::Settings set;
    CHECK(terrain_draw::Unpack(terrain_draw::Pack(set), set) && set.on == terrain::kDefaultOn && set.on == terrain::kAllOn && set.tier == terrain::Higher && !terrain_draw::Unpack(0, set));
    {
        const terrain::Draw d = terrain::SampleDraw();
        for (int tier = 0; tier < terrain::kTiers; ++tier) {
            double p[terrain::kSlots];
            terrain::Shares(d, terrain::kAllOn, tier, p);
            int hits[terrain::kSlots]{};
            constexpr int n = 200000;
            for (int i = 0; i < n; ++i) ++hits[terrain_draw::Pick(p, terrain_draw::Unit(std::uint32_t(i * 2654435761u), 0))];
            double worst = 0;
            for (int t = 0; t < terrain::kSlots; ++t) worst = std::fmax(worst, std::fabs(double(hits[t]) / n - p[t]));
            std::printf("DRAW|tier=%d|p=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f|worst=%.4f\n", tier, p[0], p[1], p[2], p[3], p[4], p[5], p[6], worst);
            CHECK(worst < 0.006);
        }
        double p[terrain::kSlots];
        terrain::Shares(d, terrain::Bit(6), terrain::Always, p);
        CHECK(p[6] == 1 && terrain_draw::Pick(p, 0.999) == 6 && terrain_draw::Pick(p, 0) == 6);
        terrain::Shares(d, 0, terrain::Always, p);
        CHECK(p[0] == 1 && terrain_draw::Pick(p, 0.5) == 0);
    }

    // ---- nightlord levels ----
    {
        namespace R = abyss_lord_repeat;
        lords::Settings ls;
        CHECK(R::Pack(ls) == R::DefaultLevels);
        CHECK(!R::FactorsFor(R::DefaultLevels, R::Empty, true).any);
        ls.level[3] = lords::Off; ls.level[13] = lords::VeryHigh; ls.level[17] = lords::Lower;
        const auto f = R::FactorsFor(R::Pack(ls), R::Empty, false);
        CHECK(f.any && f.f[3] == 0 && f.f[13] == 4 && f.f[18] == 0.5 && f.f[17] == 1 && f.f[0] == 1 && f.f[19] == 1);
        const R::History h = R::Push(R::Push(R::Empty, 2), 5);   // 5 most recent, then 2
        const auto fr = R::FactorsFor(R::Pack(ls), h, true);
        CHECK(fr.f[5] == 0 && fr.f[15] == 0 && fr.f[2] == 0.5 && fr.f[13] == 4 && fr.f[12] == 0.5);
        CHECK(R::ScaledBy(500, 4) == 2000 && R::ScaledBy(50, 0.5) == 25 && R::ScaledBy(1, 0.5) == 1 && R::ScaledBy(500, 0) == 0 &&
              R::ScaledBy(30000, 4) == 65535 && R::ScaledBy(0, 4) == 0);
    }

    std::printf(failures ? "BELURAT_TESTS_FAIL|%d\n" : "BELURAT_TESTS_OK\n", failures);
    return failures ? 1 : 0;
}
