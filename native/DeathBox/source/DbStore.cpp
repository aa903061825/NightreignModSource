// 本机尸体池：日志、DBX1 文件、挑选。不碰游戏内存。
#include "DbCore.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace db {

std::atomic_bool stopping{false};
wchar_t gDirectory[MAX_PATH]{};
bool gSelfTest = false;

namespace {

constexpr U32 kMagic = 0x31584244u;  // "DBX1"
CRITICAL_SECTION logLock{};
bool logReady = false;
HANDLE logHandle = INVALID_HANDLE_VALUE;
std::string logPending;

std::wstring Join(const std::wstring& directory, const wchar_t* name) {
    std::wstring path = directory;
    if (!path.empty() && path.back() != L'\\' && path.back() != L'/') path += L'\\';
    path += name;
    return path;
}

}  // namespace

void InitializeLogging(const wchar_t* directory) noexcept {
    if (!logReady) { InitializeCriticalSection(&logLock); logReady = true; }
    EnterCriticalSection(&logLock);
    if (logHandle == INVALID_HANDLE_VALUE && directory && *directory) {
        const std::wstring path = Join(directory, L"NightreignDeathBox.log");
        // 玩家机器上一直开着，超过 1 MiB 就从头写，不让它无限长。
        WIN32_FILE_ATTRIBUTE_DATA info{};
        const bool large = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) &&
                           (info.nFileSizeHigh != 0 || info.nFileSizeLow > (1u << 20));
        logHandle = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                                large ? CREATE_ALWAYS : OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    LeaveCriticalSection(&logLock);
}

void Log(const char* format, ...) noexcept {
    if (!logReady || !format) return;
    char line[1024]{};
    va_list args;
    va_start(args, format);
    const int written = std::vsnprintf(line, sizeof(line) - 2, format, args);
    va_end(args);
    if (written <= 0) return;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char stamped[1152]{};
    const int total = std::snprintf(stamped, sizeof(stamped), "%02u:%02u:%02u.%03u %s\r\n",
                                    now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, line);
    if (total <= 0) return;
    EnterCriticalSection(&logLock);
    if (logPending.size() < 262144) logPending.append(stamped, static_cast<std::size_t>(total));
    LeaveCriticalSection(&logLock);
}

void FlushLogging() noexcept {
    if (!logReady) return;
    std::string batch;
    EnterCriticalSection(&logLock);
    batch.swap(logPending);
    const HANDLE handle = logHandle;
    LeaveCriticalSection(&logLock);
    if (batch.empty() || handle == INVALID_HANDLE_VALUE) return;
    DWORD done = 0;
    (void)WriteFile(handle, batch.data(), static_cast<DWORD>(batch.size()), &done, nullptr);
}

void CloseLogging() noexcept {
    FlushLogging();
    if (!logReady) return;
    EnterCriticalSection(&logLock);
    if (logHandle != INVALID_HANDLE_VALUE) { CloseHandle(logHandle); logHandle = INVALID_HANDLE_VALUE; }
    LeaveCriticalSection(&logLock);
}

bool AtomicWrite(const std::wstring& path, const void* bytes, std::size_t size) noexcept {
    if (path.empty() || (size && !bytes) || size > (64u << 20)) return false;
    const std::wstring temp = path + L".tmp";
    const HANDLE handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr,
                                      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    bool okay = true;
    const auto* cursor = static_cast<const unsigned char*>(bytes);
    std::size_t left = size;
    while (okay && left) {
        const DWORD chunk = static_cast<DWORD>(left > (1u << 20) ? (1u << 20) : left);
        DWORD done = 0;
        okay = WriteFile(handle, cursor, chunk, &done, nullptr) && done == chunk;
        cursor += chunk;
        left -= chunk;
    }
    okay = FlushFileBuffers(handle) && okay;
    CloseHandle(handle);
    if (!okay) { DeleteFileW(temp.c_str()); return false; }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

std::vector<U8> Encode(const std::vector<Record>& records) noexcept {
    const U32 count = static_cast<U32>(records.size() > kMaxStore ? kMaxStore : records.size());
    const U32 stride = static_cast<U32>(sizeof(Record));
    std::vector<U8> bytes(16 + static_cast<std::size_t>(count) * stride);
    std::memcpy(bytes.data() + 0, &kMagic, 4);
    std::memcpy(bytes.data() + 4, &stride, 4);
    std::memcpy(bytes.data() + 8, &count, 4);
    const U32 reserved = kRecordVersion;
    std::memcpy(bytes.data() + 12, &reserved, 4);
    for (U32 i = 0; i < count; ++i) {
        std::memcpy(bytes.data() + 16 + static_cast<std::size_t>(i) * stride, &records[i], stride);
    }
    return bytes;
}

bool Decode(const U8* bytes, std::size_t size, std::vector<Record>& out) noexcept {
    out.clear();
    if (!bytes || size < 16) return false;
    U32 magic = 0, stride = 0, count = 0;
    std::memcpy(&magic, bytes + 0, 4);
    std::memcpy(&stride, bytes + 4, 4);
    std::memcpy(&count, bytes + 8, 4);
    if (magic != kMagic || stride != sizeof(Record) || count > kMaxStore) return false;
    if (size != 16 + static_cast<std::size_t>(count) * stride) return false;
    out.resize(count);
    for (U32 i = 0; i < count; ++i) {
        std::memcpy(&out[i], bytes + 16 + static_cast<std::size_t>(i) * stride, stride);
        Record& record = out[i];
        if (record.version != kRecordVersion || record.weaponCount > kMaxWeapons || record.itemCount > kMaxItems) {
            out.clear();
            return false;
        }
        record.name[16] = 0;
    }
    return true;
}

bool SaveRecords(const std::wstring& directory, const std::vector<Record>& records) noexcept {
    const auto bytes = Encode(records);
    return AtomicWrite(Join(directory, L"deathbox-pool.dbx"), bytes.data(), bytes.size());
}

bool LoadRecords(const std::wstring& directory, std::vector<Record>& out) noexcept {
    out.clear();
    const HANDLE handle = CreateFileW(Join(directory, L"deathbox-pool.dbx").c_str(), GENERIC_READ,
                                      FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(handle, &size) || size.QuadPart <= 0 || size.QuadPart > (64 << 20)) {
        CloseHandle(handle);
        return false;
    }
    std::vector<U8> bytes(static_cast<std::size_t>(size.QuadPart));
    std::size_t at = 0;
    bool okay = true;
    while (okay && at < bytes.size()) {
        DWORD got = 0;
        okay = ReadFile(handle, bytes.data() + at, static_cast<DWORD>(bytes.size() - at), &got, nullptr) && got;
        at += got;
    }
    CloseHandle(handle);
    return okay && Decode(bytes.data(), bytes.size(), out);
}

void Merge(std::vector<Record>& pool, const Record& record) noexcept {
    for (auto& existing : pool) {
        if (existing.id == record.id) { existing = record; return; }
    }
    pool.push_back(record);
    if (pool.size() <= kMaxStore) return;
    std::stable_sort(pool.begin(), pool.end(),
                     [](const Record& a, const Record& b) { return a.createdUtc > b.createdUtc; });
    pool.resize(kMaxStore);
}

std::vector<Record> Pick(const std::vector<Record>& pool, std::size_t limit, const std::vector<U32>& areas) noexcept {
    std::vector<Record> alive;
    for (const auto& record : pool) {
        if (record.opened || !(record.weaponCount || record.itemCount)) continue;
        if (!areas.empty() && std::find(areas.begin(), areas.end(), record.areaId) == areas.end()) continue;
        alive.push_back(record);
    }
    std::stable_sort(alive.begin(), alive.end(),
                     [](const Record& a, const Record& b) { return a.createdUtc > b.createdUtc; });
    if (!areas.empty()) {
        // 和服务器一样同一区域只放 1 具，免得一处堆好几具。
        std::vector<Record> spread;
        for (const auto& record : alive) {
            const bool taken = std::any_of(spread.begin(), spread.end(),
                                           [&](const Record& r) { return r.areaId == record.areaId; });
            if (!taken) spread.push_back(record);
        }
        alive.swap(spread);
    }
    if (alive.size() > limit) alive.resize(limit);
    return alive;
}

std::size_t PickHalf(std::size_t count, U64 seed, U8 (&chosen)[kMaxWeapons]) noexcept {
    if (count > kMaxSlots) count = kMaxSlots;
    const std::size_t keep = (count + 1) / 2;
    U8 order[kMaxSlots]{};
    for (std::size_t i = 0; i < count; ++i) order[i] = static_cast<U8>(i);
    // 部分洗牌：前 keep 个位置各从剩下的里均匀抽一个（splitmix64）。
    U64 state = seed;
    for (std::size_t i = 0; i < keep; ++i) {
        state += 0x9E3779B97F4A7C15ull;
        U64 z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        std::swap(order[i], order[i + static_cast<std::size_t>(z % (count - i))]);
    }
    std::sort(order, order + keep);
    for (std::size_t i = 0; i < keep; ++i) chosen[i] = order[i];
    return keep;
}

U64 MakeLocalId(U64 salt) noexcept {
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    U64 mixed = (static_cast<U64>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    mixed ^= static_cast<U64>(counter.QuadPart) * 0x9E3779B97F4A7C15ull;
    mixed ^= salt * 0xBF58476D1CE4E5B9ull;
    mixed ^= mixed >> 31;
    mixed *= 0x94D049BB133111EBull;
    mixed ^= mixed >> 29;
    return kLocalIdTag | (mixed & 0x00FFFFFFFFFFFFFFull);
}

U64 FingerprintTables(const std::vector<U32>* const* tables, std::size_t count) noexcept {
    U64 hash = 0xCBF29CE484222325ull;
    auto mix = [&](U32 value) {
        for (int i = 0; i < 4; ++i) {
            hash ^= (value >> (i * 8)) & 0xFFu;
            hash *= 0x100000001B3ull;
        }
    };
    for (std::size_t t = 0; t < count; ++t) {
        mix(static_cast<U32>(tables[t]->size()));
        for (const U32 id : *tables[t]) mix(id);
    }
    return hash;
}

namespace {

bool Has(const std::vector<U32>& set, U32 id) noexcept { return std::binary_search(set.begin(), set.end(), id); }
bool NoneOr(const std::vector<U32>& set, U32 id) noexcept { return id == 0xFFFFFFFFu || Has(set, id); }

}  // namespace

bool SanitizeDownloaded(Record& record, const ParamSets& sets, U32* droppedWeapons, U32* droppedItems) noexcept {
    if ((record.id & kIdTagMask) != kServerIdTag || record.version != kRecordVersion ||
        record.weaponCount > kMaxWeapons || record.itemCount > kMaxItems) return false;
    record.name[16] = 0;
    record.opened = 0;
    record.flags = 0;
    U32 lostWeapons = 0, lostItems = 0;
    U8 weapons = 0;
    for (U8 i = 0; i < record.weaponCount; ++i) {
        Weapon weapon = record.weapons[i];
        U32 field[7]{};
        std::memcpy(field, weapon.instance, sizeof(field));
        const bool okay = (weapon.namedId & kIdTagMask) == kServerIdTag && (field[0] & 0xF0000000u) == 0 &&
                          Has(sets.weapons, field[0]) && NoneOr(sets.arts, field[1]) &&
                          NoneOr(sets.affixes, field[2]) && NoneOr(sets.affixes, field[3]) && NoneOr(sets.affixes, field[4]) &&
                          NoneOr(sets.magic, field[5]) && NoneOr(sets.magic, field[6]);
        if (!okay) { ++lostWeapons; continue; }
        weapon.flag &= 1;
        std::memset(weapon.reserved, 0, sizeof(weapon.reserved));
        record.weapons[weapons++] = weapon;
    }
    for (std::size_t i = weapons; i < kMaxWeapons; ++i) record.weapons[i] = Weapon{};
    record.weaponCount = weapons;
    U8 items = 0;
    for (U8 i = 0; i < record.itemCount; ++i) {
        const Item item = record.items[i];
        // 原版尸体里的道具都是道具类（id 高 4 位 = 4）；别的类别不认。
        const bool okay = (item.id >> 28) == 4u && Has(sets.goods, item.id & 0x0FFFFFFFu) && item.count >= 1 && item.count <= 99 &&
                          !RunBoundGoods(item.id);
        if (!okay) { ++lostItems; continue; }
        record.items[items++] = item;
    }
    for (std::size_t i = items; i < kMaxItems; ++i) record.items[i] = Item{};
    record.itemCount = items;
    if (droppedWeapons) *droppedWeapons = lostWeapons;
    if (droppedItems) *droppedItems = lostItems;
    return weapons != 0 || items != 0;
}

}  // namespace db
