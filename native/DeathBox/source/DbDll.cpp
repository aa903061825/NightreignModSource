// 入口：DllMain 起一个后台线程装钩子、刷日志、存池、联网；另有离线自检和本机测试服两个导出口供 Build.ps1 验真。
#include "DbCore.h"

#include <cstdio>

namespace {

HMODULE instance = nullptr;

void ResolveDirectory() noexcept {
    wchar_t path[MAX_PATH]{};
    const DWORD count = GetModuleFileNameW(instance, path, MAX_PATH);
    if (!count || count == MAX_PATH) return;
    if (auto* slash = wcsrchr(path, L'\\')) {
        slash[1] = 0;
        wcscpy_s(db::gDirectory, path);
    }
}

DWORD WINAPI Worker(LPVOID) {
    using namespace db;
    ResolveDirectory();
    InitializeLogging(gDirectory);
    Log("DEATHBOX_START dir=%ls", gDirectory);
    const U64 base = reinterpret_cast<U64>(GetModuleHandleW(nullptr));
    const bool installed = Install(base);
    if (installed) (void)NetConfigure(gDirectory);
    FlushLogging();
    unsigned ticks = 0;
    while (!stopping.load(std::memory_order_acquire)) {
        Sleep(250);
        if (installed) NetTick();
        if (++ticks % 4 == 0 && installed) (void)SavePoolIfDirty();
        FlushLogging();
    }
    if (installed) (void)SavePoolIfDirty();
    NetShutdown();
    Shutdown();
    CloseLogging();
    return 0;
}

db::Record TestRecord(db::U64 id, db::U32 area, db::U32 weaponId) {
    using namespace db;
    Record record{};
    record.id = id;
    record.mapId = 50600;
    record.areaId = area;
    record.position[0] = 1.5f;
    record.hero = 7;
    record.createdUtc = 1700000000ull;
    const wchar_t name[] = L"甲乙";
    std::memcpy(record.name, name, sizeof(name));
    record.weaponCount = 1;
    record.weapons[0].namedId = id ^ 1;
    const U32 fields[7]{weaponId, 1046, 8884300, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
    std::memcpy(record.weapons[0].instance, fields, sizeof(fields));
    record.itemCount = 1;
    record.items[0] = Item{0x40000154u, 2};
    return record;
}

db::ParamSets TestSets() {
    db::ParamSets sets;
    sets.weapons = {4130000, 11130000, 33750000};
    sets.goods = {330, 340, 670};
    sets.affixes = {8884300, 8890000};
    sets.arts = {1046, 1072};
    sets.magic = {4000, 4070};
    std::memcpy(sets.fingerprint, "0123456789abcdef", 17);
    return sets;
}

}  // namespace

extern "C" __declspec(dllexport) unsigned __cdecl DeathBoxRecordVersion() noexcept {
    return db::kRecordVersion;
}

// 只在离线自检里可用（要求 DEATHBOX_OFFLINE_SELFTEST=1），不会改运行中的游戏状态。
extern "C" __declspec(dllexport) int __cdecl DeathBoxSelfTestW(const wchar_t* outputDirectory) {
    using namespace db;
    if (!gSelfTest || !outputDirectory || !*outputDirectory) return -1;
    std::wstring directory = outputDirectory;
    if (directory.back() != L'\\' && directory.back() != L'/') directory += L'\\';
    std::wstring folder = directory;
    folder.pop_back();
    if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return -2;
    InitializeLogging(directory.c_str());
    unsigned pass = 0, fail = 0;
    auto check = [&](bool okay, const char* label) {
        if (okay) ++pass; else ++fail;
        Log("SELFTEST_%s %s", okay ? "PASS" : "FAIL", label);
    };

    // The offline host supplies a clean directory and clears the environment override.
    check(!NetConfigure(directory) && !NetEnabled(), "no_config_offline");
    check(GetFileAttributesW((directory + L"deathbox-identity.txt").c_str()) == INVALID_FILE_ATTRIBUTES,
          "no_config_no_identity");
    std::string offlineReply;
    check(NetPost(L"test", "{}", offlineReply, 1) == -1, "offline_post_rejected");

    // 装到别的模块上必须什么也不挂：镜像时间戳和函数字节都对不上。
    check(!Install(reinterpret_cast<U64>(GetModuleHandleW(nullptr))), "wrong_image_installs_nothing");
    check(Snapshot().hooks == 0, "wrong_image_has_zero_hooks");

    // 随机留一半：6→3、5→3、1→1、0→0，下标不重复、按原顺序；同一 seed 结果相同；600 次里每格都抽得到、
    // 大致各一半（理论 300 次，放宽到 240..360）。
    U8 chosen[kMaxWeapons]{};
    unsigned hits[kMaxSlots]{};
    bool halfOkay = PickHalf(0, 1, chosen) == 0 && PickHalf(1, 1, chosen) == 1 && chosen[0] == 0 &&
                    PickHalf(5, 1, chosen) == 3;
    for (U64 seed = 0; seed < 600; ++seed) {
        if (PickHalf(6, seed * 0x1234567ull, chosen) != 3 || !(chosen[0] < chosen[1] && chosen[1] < chosen[2] && chosen[2] < 6)) {
            halfOkay = false;
            break;
        }
        for (U8 c : chosen) ++hits[c];
    }
    for (unsigned h : hits) halfOkay = halfOkay && h >= 240 && h <= 360;
    U8 again1[kMaxWeapons]{}, again2[kMaxWeapons]{};
    halfOkay = halfOkay && PickHalf(6, 77, again1) == 3 && PickHalf(6, 77, again2) == 3 &&
               std::memcmp(again1, again2, sizeof(again1)) == 0;
    check(halfOkay, "pick_half_rounds_up_unique_ordered_and_even");

    std::vector<Record> records;
    for (unsigned i = 0; i < 3; ++i) {
        Record record{};
        record.id = MakeLocalId(i);
        record.mapId = 100 + i;
        record.areaId = 60000 + i;
        record.position[0] = 12.5f + static_cast<float>(i);
        record.hero = static_cast<U8>(1 + i);
        record.createdUtc = 1700000000ull + i;
        const wchar_t* names[]{L"队员甲", L"队员乙", L"队员丙"};
        for (int c = 0; c < 16 && names[i][c]; ++c) record.name[c] = names[i][c];
        record.weaponCount = static_cast<U8>(1 + i);
        for (unsigned w = 0; w <= i; ++w) {
            record.weapons[w].namedId = MakeLocalId(0x1000 + i * 8 + w);
            const U32 weaponId = 11130000 + w;
            std::memcpy(record.weapons[w].instance, &weaponId, 4);
        }
        record.itemCount = 1;
        record.items[0] = Item{2000 + i, 3};
        Merge(records, record);
    }
    check(records.size() == 3, "merge_appends_new_ids");
    Record again = records[1];
    again.hero = 9;
    Merge(records, again);
    check(records.size() == 3 && records[1].hero == 9, "merge_replaces_same_id");
    check((records[0].id & 0xFF00000000000000ull) == kLocalIdTag, "local_ids_are_tagged");

    auto bytes = Encode(records);
    std::vector<Record> readback;
    U32 readWeapon = 0;
    const bool decoded = Decode(bytes.data(), bytes.size(), readback) && readback.size() == 3;
    if (decoded) std::memcpy(&readWeapon, readback[2].weapons[2].instance, 4);
    check(decoded && readback[2].weaponCount == 3 && readWeapon == 11130002 && std::memcmp(readback[2].name, L"队员丙", sizeof(L"队员丙")) == 0 &&
          readback[1].items[0].id == 2001 && readback[1].weapons[1].namedId == records[1].weapons[1].namedId,
          "dbx_roundtrip_keeps_weapons_items_and_names");
    bytes.push_back(0);
    check(!Decode(bytes.data(), bytes.size(), readback) && readback.empty(),
          "dbx_rejects_trailing_bytes_without_partial_results");

    auto picked = Pick(records, 2);
    check(picked.size() == 2 && picked[0].createdUtc >= picked[1].createdUtc, "pick_takes_newest_within_limit");
    records[2].opened = 1;
    picked = Pick(records, 2);
    check(picked.size() == 2 && picked[0].id != records[2].id, "pick_skips_opened");

    // 有候选区域时只取落在里面的，同一区域 1 具。
    records[2].opened = 0;
    records[0].areaId = records[1].areaId = 70000;
    picked = Pick(records, 6, {70000, 60002});
    check(picked.size() == 2 && picked[0].areaId != picked[1].areaId, "pick_areas_filter_one_per_area");
    records[2].opened = 1;

    // base64：各种长度往返，坏输入整条拒绝。
    bool base64Okay = Base64("", 0).empty() && Base64("f", 1) == "Zg==" && Base64("foob", 4) == "Zm9vYg==";
    std::vector<U8> decoded64;
    for (std::size_t length = 0; length < 9; ++length) {
        U8 raw[9]{};
        for (std::size_t i = 0; i < length; ++i) raw[i] = static_cast<U8>(0xF0 + i * 37);
        const std::string text = Base64(raw, length);
        base64Okay = base64Okay && Unbase64(text.data(), text.size(), decoded64) && decoded64.size() == length &&
                     std::memcmp(decoded64.data(), raw, length) == 0;
    }
    base64Okay = base64Okay && !Unbase64("abc", 3, decoded64) && !Unbase64("ab=c", 4, decoded64) &&
                 !Unbase64("a=bc", 4, decoded64) && !Unbase64("Zg==Zg==", 8, decoded64);
    check(base64Okay, "base64_roundtrip_and_rejects");

    // 抽取回包：好记录取出，长度不对和坏 base64 跳过。
    const Record server1 = TestRecord(kServerIdTag | 0x10, 1009460736u, 11130000);
    const Record server2 = TestRecord(kServerIdTag | 0x20, 1009526576u, 33750000);
    const std::string reply = "{\"records\": [\"" + Base64(&server1, sizeof(server1)) + "\", \"Zg==\", \"!!!!\", \"" +
                              Base64(&server2, sizeof(server2)) + "\"]}";
    std::vector<Record> parsed;
    check(ParseRecords(reply, parsed) && parsed.size() == 2 && parsed[1].areaId == 1009526576u &&
          !ParseRecords("{\"error\":\"x\"}", parsed), "draw_reply_parses_records_only");

    // 下载检查：本机表里没有的武器、战技、词条、道具都丢掉；本机 id 前缀的记录整条不要。
    const ParamSets sets = TestSets();
    Record mixed = TestRecord(kServerIdTag | 0x30, 1u, 11130000);
    mixed.weaponCount = 3;
    mixed.weapons[1] = mixed.weapons[0];
    U32 unknownWeapon = 11139999;
    std::memcpy(mixed.weapons[1].instance, &unknownWeapon, 4);
    mixed.weapons[2] = mixed.weapons[0];
    U32 unknownAffix = 7777777;
    std::memcpy(mixed.weapons[2].instance + 8, &unknownAffix, 4);
    mixed.weapons[0].flag = 0xFF;
    mixed.itemCount = 3;
    mixed.items[1] = Item{0x40000999u, 1};
    mixed.items[2] = Item{0x00000154u, 1};
    U32 lostWeapons = 0, lostItems = 0;
    const bool mixedKept = SanitizeDownloaded(mixed, sets, &lostWeapons, &lostItems);
    Record local = TestRecord(MakeLocalId(5), 1u, 11130000);
    Record empty = TestRecord(kServerIdTag | 0x40, 1u, 11139999);
    empty.items[0].count = 0;
    check(mixedKept && mixed.weaponCount == 1 && mixed.weapons[0].flag == 1 && mixed.itemCount == 1 &&
          mixed.items[0].id == 0x40000154u && lostWeapons == 2 && lostItems == 2 &&
          !SanitizeDownloaded(local, sets) && !SanitizeDownloaded(empty, sets), "download_sanitize_drops_unknown_ids");

    // 永夜局内道具（黄金种子、红色奖励标记）本机表里有也不进尸体。
    ParamSets abyssSets = sets;
    abyssSets.goods = {330, 340, 670, 7500100, 7500101};
    Record seeded = TestRecord(kServerIdTag | 0x50, 1u, 11130000);
    seeded.itemCount = 3;
    seeded.items[0] = Item{kGoodsCategoryBits | 330u, 2};
    seeded.items[1] = Item{kGoodsCategoryBits | 7500100u, 1};
    seeded.items[2] = Item{kGoodsCategoryBits | 7500101u, 1};
    U32 seedLostWeapons = 0, seedLostItems = 0;
    const bool seededKept = SanitizeDownloaded(seeded, abyssSets, &seedLostWeapons, &seedLostItems);
    check(seededKept && seeded.itemCount == 1 && seeded.items[0].id == (kGoodsCategoryBits | 330u) && seedLostItems == 2 &&
          seedLostWeapons == 0 && RunBoundGoods(kGoodsCategoryBits | 7500100u) && !RunBoundGoods(7500100u) &&
          !RunBoundGoods(kGoodsCategoryBits | 7500102u), "download_sanitize_drops_abyss_run_goods");

    // 数据版本指纹：同样的表同样的值，改一个 id 就变。
    const std::vector<U32>* tables[]{&sets.weapons, &sets.goods, &sets.affixes};
    ParamSets other = sets;
    other.goods.back() = 671;
    const std::vector<U32>* changed[]{&other.weapons, &other.goods, &other.affixes};
    check(FingerprintTables(tables, 3) == FingerprintTables(tables, 3) && FingerprintTables(tables, 3) != FingerprintTables(changed, 3),
          "fingerprint_follows_table_ids");

    const std::string draw = DrawBody("0123456789abcdef", 3590, {1009460736u, 7u});
    const std::string upload = UploadBody("0123456789abcdef", server1);
    check(draw == "{\"fp\":\"0123456789abcdef\",\"map\":3590,\"areas\":[1009460736,7]}" &&
          upload.rfind("{\"fp\":\"0123456789abcdef\",\"record\":\"", 0) == 0 && upload.size() == 35 + 428 + 2,
          "request_bodies");
    // 队友只取服务器 id，本机 id（0xDB）不发。
    check(FetchBody("0123456789abcdef", {kServerIdTag | 0x1234u, kLocalIdTag | 5u, kServerIdTag | 0xABCDEFu}) ==
              "{\"fp\":\"0123456789abcdef\",\"ids\":[\"dc00000000001234\",\"dc00000000abcdef\"]}",
          "fetch_body_server_ids_only");

    check(SaveRecords(directory, records), "pool_atomic_save");
    std::vector<Record> fromDisk;
    check(LoadRecords(directory, fromDisk) && fromDisk.size() == records.size() &&
          fromDisk[2].opened == 1, "pool_persistent_readback");

    char report[512]{};
    const int length = std::snprintf(report, sizeof(report),
        "{\n  \"kind\": \"ACTUAL_DLL_OFFLINE_SELFTEST\",\n  \"pass\": %u,\n  \"fail\": %u,\n"
        "  \"hooks\": %llu,\n  \"gameStarted\": false,\n  \"realTwoPcTest\": false\n}\n",
        pass, fail, Snapshot().hooks);
    const bool saved = length > 0 && AtomicWrite(directory + L"actual-dll-selftest.json", report, static_cast<std::size_t>(length));
    Log("ACTUAL_DLL_SELFTEST_RESULT pass=%u fail=%u", pass, fail);
    CloseLogging();
    return saved && fail == 0 ? static_cast<int>(pass) : -3;
}

// 只在离线自检模式下可用：对 ELDENNR_LOBBY_URL 指的本机测试服传两具、重传一具，
// 自己抽应一具都没有（服务器不给自己的）；换一个身份（子目录 teammate 的令牌）再抽：两具同一玩家，
// 服务器同一玩家只发 1 具，所以应抽回 1 具，再按 id 取（fetch）也应取回这 1 具。返回抽回并通过检查的条数，失败返回负数。
extern "C" __declspec(dllexport) int __cdecl DeathBoxNetTestW(const wchar_t* outputDirectory) {
    using namespace db;
    if (!gSelfTest || !outputDirectory || !*outputDirectory) return -1;
    std::wstring directory = outputDirectory;
    if (directory.back() != L'\\' && directory.back() != L'/') directory += L'\\';
    std::wstring folder = directory;
    folder.pop_back();
    if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return -2;
    InitializeLogging(directory.c_str());
    if (!NetConfigure(directory)) { CloseLogging(); return -3; }
    const char* fp = "0123456789abcdef";
    const Record first = TestRecord(MakeLocalId(1), 1009460736u, 11130000);
    Record second = TestRecord(MakeLocalId(2), 1009526576u, 33750000);
    std::string reply;
    int failures = 0;
    for (const Record* record : {&first, static_cast<const Record*>(&second)}) {
        const int status = NetPost(L"records", UploadBody(fp, *record), reply, 5000);
        Log("NETTEST_UPLOAD status=%d reply=%.120s", status, reply.c_str());
        failures += status == 200 ? 0 : 1;
    }
    const std::string secondId = reply;
    second.hero = 3;   // 同一局再死一次：同一个本机 id，服务器沿用它发的 id、覆盖内容
    const int again = NetPost(L"records", UploadBody(fp, second), reply, 5000);
    Log("NETTEST_REUPLOAD status=%d reply=%.120s", again, reply.c_str());
    failures += again == 200 && reply == secondId ? 0 : 1;
    const std::vector<U32> areas{1009460736u, 1009526576u, 5u};
    const int own = NetPost(L"draw", DrawBody(fp, 3590, areas), reply, 5000);
    std::vector<Record> ownRecords;
    failures += own == 200 && ParseRecords(reply, ownRecords) && ownRecords.empty() ? 0 : 1;
    Log("NETTEST_OWN_DRAW status=%d records=%llu", own, static_cast<U64>(ownRecords.size()));
    const std::wstring teammate = directory + L"teammate\\";
    if (!CreateDirectoryW((directory + L"teammate").c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) { CloseLogging(); return -2; }
    if (!NetConfigure(teammate)) { CloseLogging(); return -3; }
    const int drawn = NetPost(L"draw", DrawBody(fp, 3590, areas), reply, 5000);
    std::vector<Record> records;
    const bool parsed = drawn == 200 && ParseRecords(reply, records);
    const ParamSets sets = TestSets();
    int kept = 0;
    bool replaced = true;
    for (auto& record : records) {
        if (!SanitizeDownloaded(record, sets)) continue;
        ++kept;
        replaced = replaced && (record.areaId != 1009526576u || record.hero == 3);
        Log("NETTEST_DRAWN id=0x%llX area=%u hero=%u weapons=%u items=%u name0=%u nwid=0x%llX", record.id, record.areaId,
            unsigned(record.hero), unsigned(record.weaponCount), unsigned(record.itemCount), unsigned(record.name[0]),
            record.weapons[0].namedId);
    }
    std::vector<U64> ids;
    for (const auto& record : records) ids.push_back(record.id);
    const int fetched = NetPost(L"fetch", FetchBody(fp, ids), reply, 5000);
    std::vector<Record> fetchedRecords;
    failures += fetched == 200 && ParseRecords(reply, fetchedRecords) && fetchedRecords.size() == records.size() &&
                !fetchedRecords.empty() && fetchedRecords[0].id == records[0].id ? 0 : 1;
    Log("NETTEST_FETCH status=%d records=%llu", fetched, static_cast<U64>(fetchedRecords.size()));
    const int bad = NetPost(L"draw", "{\"fp\":\"nope\"}", reply, 5000);
    Log("NETTEST_RESULT draw_status=%d parsed=%u kept=%d replaced=%u bad_status=%d failures=%d", drawn, parsed ? 1u : 0u, kept,
        replaced ? 1u : 0u, bad, failures);
    CloseLogging();
    return failures == 0 && parsed && kept == 1 && replaced && bad == 400 ? kept : -4;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        instance = module;
        (void)DisableThreadLibraryCalls(module);
        wchar_t mode[8]{};
        db::gSelfTest = GetEnvironmentVariableW(L"DEATHBOX_OFFLINE_SELFTEST", mode, 8) == 1 && mode[0] == L'1';
        if (db::gSelfTest) {
            ResolveDirectory();
            return TRUE;
        }
        const HANDLE worker = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (!worker) return FALSE;
        CloseHandle(worker);
    } else if (reason == DLL_PROCESS_DETACH) {
        db::stopping.store(true, std::memory_order_release);
    }
    return TRUE;
}
