// Offline Core fixture. Link the same training_ui.cpp, cache and exported function as the DLL.
#include "power_record.h"
#include <iostream>
#include <stdexcept>

namespace R = abyss_record_abi;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
static R::View mine{}, mate{};
static U64 order[]{101, 202, 303};
static int copies = 0;
static bool present = true;
static void Check(bool ok, const char* what) { if (!ok) throw std::runtime_error(what); }
static U32 Copy(R::View* out, U32 known, const R::View& v) {
    if (!out || out->size != sizeof(v)) return 0;
    const auto token = v.version | 0x80000000u;
    if (token != known) { *out = v; ++copies; }
    return token;
}
static U32 __cdecl Local(R::View* out, U32 known) { return Copy(out, known, mine); }
static U32 __cdecl Peer(U64 id, R::View* out, U32 known) {
    return id == 202 && present ? Copy(out, known, mate) : 1;
}
static U32 __cdecl Peers(relic_api::Peer* out, U32 cap) {
    const U32 n = std::min(3u, cap);
    for (U32 i = 0; i < n; ++i) out[i].steam = order[i];
    return n;
}
static void Tick(bool hub = false) { power_record::Refresh(hub, Local, Peers, Peer); }
static void Add(R::View& v, U32 id, unsigned tier, unsigned day, unsigned sec, unsigned count = 1) {
    Check(v.rows < R::kRows, "too many rows");
    v.row[v.rows++] = {(id >> 28) == R::kFavorCategory ? id : (0x40000000u | id), std::uint16_t(count), std::uint16_t(sec), R::KindPower,
                       std::uint8_t(tier), 0, std::uint8_t(day), 0, 0};
    ++v.version;
}
static std::string Read(U32 index, U64 expected) {
    static auto fn = reinterpret_cast<decltype(&EldenNR_PowerRecordV1)>(
        GetProcAddress(GetModuleHandleW(nullptr), "EldenNR_PowerRecordV1"));
    Check(fn != nullptr, "export name");
    U64 steam = 999;
    const auto size = fn(index, &steam, nullptr, 0);
    Check(steam == expected, "steam on query");
    if (!size) return {};
    std::string buf(size, '!');
    Check(fn(index, nullptr, buf.data(), size - 1) == size && buf.front() == '!', "short buffer");
    steam = 999;
    Check(fn(index, &steam, buf.data(), size) == size && steam == expected && !buf.back(), "copy with NUL");
    buf.pop_back();
    return buf;
}
int main(int argc, char** argv) try {
    if (argc == 2 && !std::strcmp(argv[1], "--list")) {
        U32 id, tier, day, sec, count;
        while (std::cin >> id >> tier >> day >> sec >> count) Add(mine, id, tier, day, sec, count);
        Tick();
        std::cout << Read(0, 0);
        return 0;
    }
    Tick();
    Check(Read(0,0).empty() && Read(2,0).empty() && Read(5,0).empty() && Read(6,0).empty(), "empty/missing");
    mine.names = 2;
    strcpy_s(mine.name[0], "Core \"旧名\"\\\n");
    strcpy_s(mine.name[1], "强化闪避");
    Add(mine, 8100000, 1, 0, 431);
    Add(mine, 8200001, 2, 0, 465); mine.row[1].kind = R::KindGear;
    Add(mine, 8200000, 2, 0, 486); mine.row[2].kind = R::KindItem;
    Add(mine, 8010001, 2, 0, 490); mine.row[3].lost = 1;
    Add(mine, 8020001, 2, 0, 500); mine.row[4].item = 8020001; // wrong category
    Add(mine, 8410000, 2, 1, 750, 2);
    Add(mine, 9999998, 255, 2, 1340);
    Add(mine, 9999999, 3, 2, 1341); mine.row[7].name = 1;  // same name as catalog, unknown id
    Add(mine, 8100000, 1, 2, 1350);
    Add(mate, 8500102, 3, 2, 1490);
    Tick();
    const std::string want = R"({"v":1,"list":[{"id":8100000,"n":"提升物理攻击力 +8%","r":1,"d":0,"t":431,"c":1},)"
                             R"({"id":8410000,"n":"强化闪避","e":"延长翻滚、后跃闪避的无敌时间","r":2,"d":1,"t":750,"c":2},)"
                             R"({"id":9999998,"n":"Core \"旧名\"\\\n","r":0,"d":2,"t":1340,"c":1},)"
                             R"({"id":9999999,"n":"强化闪避","r":3,"d":2,"t":1341,"c":1},)"
                             R"({"id":8100000,"n":"提升物理攻击力 +8%","r":1,"d":2,"t":1350,"c":1}]})";
    Check(Read(0,0) == want, "filter, order, rarity, count, escaping, catalog and fallback");
    Check(Read(1,0).empty() && Read(2,202) == R"({"v":1,"list":[{"id":8500102,"n":"强人卢恩","e":"获得３００００卢恩","r":3,"d":2,"t":1490,"c":1}]})", "peer after gap");
    const auto before = copies;
    Tick(); Check(copies == before && Read(0,0) == want, "unchanged token");
    std::swap(order[0], order[1]); Tick();
    Check(!Read(1,202).empty() && Read(2,0).empty(), "peer order changed");
    present = false; Tick();
    Check(Read(1,0).empty(), "peer expired");
    Tick(true); Tick();
    Check(Read(0,0).empty(), "hub and stale token on departure");
    mine.rows = 0; ++mine.serial; ++mine.version; Tick();
    Check(Read(0,0).empty(), "empty next expedition");
    Add(mine, 8100000, 1, 0, 0);
    Add(mine, 1, 0, 0, 1); mine.row[1].item = (R::kFavorCategory << 28) | 1;
    Add(mine, 8410000, 2, 1, 750, 2);
    Add(mine, 5, 0, 2, 1250); mine.row[3].item = (R::kFavorCategory << 28) | 5;
    Add(mine, 808, 0, 2, 1300); mine.row[4].item = (R::kFavorCategory << 28) | 808; mine.row[4].name = 1;
    Add(mine, 3, 0, 2, 1350); mine.row[5].item = (R::kFavorCategory << 28) | 3; mine.row[5].lost = 1;
    Tick();
    Check(Read(0,0) ==
        R"({"v":1,"list":[{"id":8100000,"n":"提升物理攻击力 +8%","r":1,"d":0,"t":0,"c":1},)"
        R"({"k":1,"id":1,"n":"黑夜的恩惠","e":"加快绝招量表的自然累积速度","r":0,"d":0,"t":1,"c":1},)"
        R"({"id":8410000,"n":"强化闪避","e":"延长翻滚、后跃闪避的无敌时间","r":2,"d":1,"t":750,"c":2},)"
        R"({"k":1,"id":5,"n":"受黑夜所伤，永不愈合的伤痕","e":"增加受到的损伤","r":0,"d":2,"t":1250,"c":1},)"
        R"({"k":1,"id":808,"n":"强化闪避","r":0,"d":2,"t":1300,"c":1}]})", "favor order, simplified text, scar, no borrowed info");
    mine.rows = 0; ++mine.serial; ++mine.version;
    for (U32 i = 0; i < 7; ++i) { Add(mine, 8100000, 1, 0, i); mine.row[i].from = std::uint16_t(i); }
    Tick();
    std::string from = "{\"v\":1,\"list\":[";
    for (U32 i = 0; i < 7; ++i)
        from += std::string(i ? "," : "") + R"({"id":8100000,"n":"提升物理攻击力 +8%","r":1,"d":0,"t":)" + std::to_string(i) + ",\"c\":1" +
                (i >= 1 && i <= 5 ? ",\"s\":" + std::to_string(i) : "") + "}";
    Check(Read(0,0) == from + "]}", "where it came from; unknown values left out");
    mine.rows = 0; ++mine.serial; ++mine.version;
    for (U32 i = 0; i < R::kRows; ++i) Add(mine, 9100082, 3, 2, i);
    Tick();
    const auto full = Read(0,0);
    Check(full.size() > 16384 && full.size() <= 256*1024 && std::count(full.begin(), full.end(), '{') == 385, "384 rows");
    power_record::Refresh(false, nullptr, nullptr, nullptr);
    Check(Read(0,0).empty(), "no Core");
    std::cout << "PASS EldenNR_PowerRecordV1 local, peer, hub, mixed favors, scar, 384 rows (" << full.size() << " bytes)\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "FAIL " << e.what() << '\n';
    return 1;
}
