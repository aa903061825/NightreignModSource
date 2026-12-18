#define EMOTE_WORDS_FIXTURE
#include "../source/EmoteWords.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

// Optional parity corpus: repeating UTF-8 triples (text NUL first NUL mask NUL).
namespace w = ew::words;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool value, const char* expression, int line) { ++checks; if (!value) { ++failures; std::printf("FAIL line %d: %s\n", line, expression); } }
#define CHECK(value) Check((value), #value, __LINE__)
const char* const kClean[] = {"开steam联机吧", "蓝天空", "sample", "房间邀请", "换队伍", "原野", "星际飞船"};
const char* const kDirty[] = {"红灯", "红 灯", "雲朵山", "ＢＬＵＥ", "试验项00001", "试验项00002", "雲 朵 山",
    "红·灯", "redBLUE", "紅燈", "紅 灯", "雲.朵-山", "bluE", "ＢＬue", "b_l-uE", "红.灯", "红_灯"};
std::string S(const char* s) { return std::string(s); }
}

int main(int argc, char** argv) {
    const auto t0 = std::chrono::steady_clock::now();
    const w::Matcher& list = w::List();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::printf("words %u, built in %lld ms\n", list.count, static_cast<long long>(ms));
    CHECK(list.count > 10000);
    for (unsigned i = 0; i < 77; ++i) {
        std::string nearMiss = "试验页" + std::to_string(10000 + i);
        CHECK(list.First(nearMiss).empty());
    }
    CHECK(ms < 2000);
    for (const char* t : kClean) { const std::string f = list.First(t); if (!f.empty()) std::printf("clean text hit: %s -> %s\n", t, f.c_str()); CHECK(f.empty()); }
    for (const char* t : kDirty) { const bool hit = w::Blocked(t); if (!hit) std::printf("dirty text missed: %s\n", t); CHECK(hit); }
    CHECK(list.First("雲朵山") == S("云朵山"));
    CHECK(list.First("红 灯") == S("红灯"));

    // mask: one * per source code point, separators inside a word too; never longer than the text
    CHECK(w::Mask("刻苦红 灯狼") == S("刻苦***狼"));
    CHECK(w::Mask("雲朵山的猫") == S("***的猫"));
    CHECK(w::Mask("ＢＬＵＥ") == "****");
    CHECK(w::Mask("开steam联机吧") == S("开steam联机吧"));
    for (const char* t : kDirty) CHECK(w::Mask(t).size() <= std::string(t).size());

    {   // allowed phrases cancel hits inside them
        w::Matcher m;
        m.Add("蓝天", 1); m.Add("门票", 1); m.Add("浅蓝天", 2); m.Add("入门票价", 2); m.Seal();
        CHECK(m.count == 2);
        CHECK(m.Mask("浅蓝天力") == S("浅蓝天力"));
        CHECK(m.Mask("你真蓝天") == S("你真**"));
        CHECK(m.First("入门票价，门票") == S("门票"));
        CHECK(m.Mask("入门票价，门票") == S("入门票价，**"));
    }
    {   // the file format: words, `!` allowed, `=` t2s pairs (applied to words too), `#` comments
        const char* chunks[] = { "# x\n小圆球\n", "!小圆球糕\n=求球\n" };
        w::Matcher m; m.Load(chunks, 2);
        CHECK(m.count == 1);
        CHECK(m.First("小圆求") == S("小圆球"));
        CHECK(m.First("小圆球糕").empty());
        CHECK(m.First("小·圆·球") == S("小圆球"));
    }
    {   // broken UTF-8 doesn't throw or grow
        const std::string bad = std::string("红") + "\xFF" + "灯" + "\xE5\x82";
        CHECK(w::Mask(bad).size() <= bad.size());
        CHECK(w::Mask(std::string_view()).empty());
    }

    if (argc > 1) {   // compare a supplied normalization corpus
        std::ifstream in(argv[1], std::ios::binary);
        const std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::vector<std::string_view> f; std::size_t at = 0;
        while (at < all.size()) { const std::size_t end = all.find('\0', at); if (end == std::string::npos) break; f.emplace_back(all.data() + at, end - at); at = end + 1; }
        unsigned rows = 0, differ = 0;
        const auto p0 = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i + 2 < f.size(); i += 3) {
            ++rows;
            const std::string first = list.First(f[i]), mask = list.Mask(f[i]);
            if (first != f[i + 1] || mask != f[i + 2]) { if (differ++ < 15) std::printf("differ: [%.*s] py=[%.*s|%.*s] cpp=[%s|%s]\n", static_cast<int>(f[i].size()), f[i].data(), static_cast<int>(f[i + 1].size()), f[i + 1].data(), static_cast<int>(f[i + 2].size()), f[i + 2].data(), first.c_str(), mask.c_str()); }
        }
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - p0).count();
        std::printf("parity rows %u, differ %u, %.1f us/row\n", rows, differ, rows ? static_cast<double>(us) / rows : 0.0);
        CHECK(rows > 40000);
        CHECK(differ == 0);
    }
    std::printf("Words checks: %u, failures: %u\n", checks, failures);
    return failures ? 1 : 0;
}
