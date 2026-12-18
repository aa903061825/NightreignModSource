// 游戏侧：六个钩子把官服那套尸体链路接到本机池和大厅服务上。
//
// 原版链路：死亡 -> RequestCreateDeathBoxData -> UploadJob；
// 开局 -> SelectStart -> DownloadAndSelect -> 下载 + 抽选 + 取命名武器 -> mgr+0x48 ->
// CSDeathBoxInsManImpl 生成尸体 -> 交互 -> NamedWeapon 查表 -> 掉落带「不甘」。
// 离线时所有网络 Job 直接返回失败，失败回调把 mgr 上的列表全清掉，所以一具尸体都没有。
// 我们不模拟网络 Job，而是：开局自己把记录塞进 mgr+0x48（跳过整个 DownloadAndSelect），
// 命名武器查表落空时自己补上。生成、显示、开箱、掉落、不甘词条全走原版。
// 死亡记录由后台线程传到大厅服务；开局用原版的候选区域（0x140b144c0）向服务器要一批，
// 最多等 kDrawWaitMs，超时后跳过本次抽取。
// 联机时由房主抽取、发给队友，掉落共用。
//   房主：mgr+0x79 置位后，原版 0x140dcdc60 应队友请求（0x51 码 4）用 0x140b12e60 把 mgr+0x48 广播成 0x5c 包。
//   队友：原版收包（0x140e0cc00）后清空自己的列表，再逐具下载命名武器（离线必失败），所以尸体一具也进不了 mgr+0x48。
//   现在队友开局不抽、不注入；收包钩子把房主的列表原样放进 mgr+0x48（和原版下载成功后 0x140b14e50 做的一样），
//   实例表里缺的由 InsMan 自己的每帧更新补生成一次。开箱原版就是联机的：队友交互发 0x66 给房主，
//   房主执行开箱掉落并用 0x67 通知所有人已开，所以掉落是共用的。
//   队友不再向服务器抽，收到列表后按里面的服务器 id 取记录（deathbox/fetch），只用来给捡到的武器查主人名字。
//   只出服务器抽的尸体（服务器不给请求者自己的）；拿不到这局就不出，本机池只存自己的死亡等上传。
//
// 约定：凡是碰游戏内存或调游戏函数的地方都放在不含 C++ 析构对象的小函数里（MSVC 不允许
// __try 和对象展开同处一个函数），钩子本体只做容器和日志。
#include "DbCore.h"
#include "DbContract.generated.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include "MinHook.h"

namespace db {
namespace {

// ---- CS_DEATHBOX_DATA（0xb8）----
constexpr U64 kDataId = 0x00;
constexpr U64 kDataMap = 0x08;
constexpr U64 kDataArea = 0x0C;
constexpr U64 kDataPosition = 0x10;
constexpr U64 kDataName = 0x1C;           // wchar[17]
constexpr U64 kDataOnline = 0x3E;
constexpr U64 kDataWeaponVector = 0x40;   // vector<u64> 命名武器 id
constexpr U64 kDataItemVector = 0x60;     // vector<{u32 id,u32 count}>
constexpr U64 kDataContributor = 0xA0;
constexpr U64 kDataOpened = 0xAD;
constexpr std::size_t kDataSize = 0xB8;

// ---- CSDeathBoxManager ----
constexpr U64 kMgrFinalList = 0x48;       // list<CS_DEATHBOX_DATA>：InsMan 从这里生成尸体
constexpr U64 kMgrWeaponMap = 0x60;       // map<u64, NamedWeaponData>
constexpr U64 kMgrDownloading = 0x78;
constexpr U64 kMgrFinished = 0x79;
constexpr U64 kMgrDownloadedList = 0xA0;
constexpr U64 kMgrSelectedList = 0xB8;
constexpr U64 kManagerSlot = 0x48;        // [ManagerHolder] + 0x48 = CSDeathBoxManager*

// ---- 联机 ----
constexpr U64 kGameManHostOrSolo = 0xB40; // [GameMan]+0xb40：房主或单人为 1（原版 DownloadAndSelect 开局就按它分房主步骤）
constexpr U64 kInsManMap = 0x10;          // CSDeathBoxInsManImpl +0x10：map<u64 id, 实例*> 的哨兵
constexpr std::size_t kListWalkLimit = 64;
// 队友开局清掉上一局残留的列表；但房主的列表如果在这之前就到了，不能把它清掉。
constexpr ULONGLONG kKeepReceivedMs = 60000;

// ---- 上传包（0x98）----
constexpr U64 kReqHero = 0x00;
constexpr U64 kReqExtra = 0x04;
constexpr U64 kReqMap = 0x08;
constexpr U64 kReqArea = 0x0C;
constexpr U64 kReqPosition = 0x10;
constexpr U64 kReqName = 0x20;            // 游戏 wstring：alloc +0、buf +8（16 字节）、size +0x18、cap +0x20
constexpr U64 kReqOnline = 0x50;
constexpr U64 kReqWeaponVector = 0x58;    // vector<槽位 0x20>
constexpr U64 kReqItemVector = 0x78;      // vector<{u32,u32}>
constexpr std::size_t kRequestSize = 0xC0;    // 实际 0x98，留足余量
constexpr U32 kInvalidArea = 0x0C000000u;

// ---- NamedWeaponData ----
constexpr U64 kWeaponId = 0x00;
constexpr U64 kWeaponInstance = 0x08;     // 武器实例 +0..+0x1b
constexpr U64 kWeaponFlag = 0x24;
constexpr U64 kWeaponOwner = 0x28;        // wchar[17]
constexpr U64 kWeaponFirstHero = 0x4A;
// 物品说明的主人名（0x1408bad70）：+0x50 的 16 字节在线 ID 验得过才显示 +0x28，否则显示 +0x60，空就不显示。
// 我们不填在线 ID，所以名字要写进 +0x60。游戏 wstring：alloc +0、buf +8（8 个 wchar 内联或指针）、size +0x18、cap +0x20。
constexpr U64 kWeaponOwnerText = 0x60;
constexpr U64 kWeaponRegret = 0x90;

// ---- 上传包武器槽位（0x20）----
constexpr std::size_t kInstancePayload = 0x1C;   // 槽位 +0..+0x1b = 武器实例 +0..+0x1b
constexpr std::size_t kSlotSize = 0x20;

// 游戏容器：list = {allocator*, head*, size}；vector = {allocator*, begin, end, capacity}。
// 分配器虚表：+0x50 alloc(size, align)、+0x68 free(ptr)。
constexpr U64 kAllocate = 0x50;

constexpr U32 kRegretAffixBase = 9990000u;

constexpr DWORD kDrawWaitMs = 1500;        // 开局在游戏线程里最多等服务器这么久（载入画面中）
constexpr DWORD kDrawTimeoutMs = 4000;     // 抽取请求本身的超时；超过 kDrawWaitMs 的结果就不用了
constexpr DWORD kUploadTimeoutMs = 8000;
constexpr U64 kUploadMaxAgeSeconds = 86400;   // 只传一天内的死亡：服务器按收到的时间算新旧

// ---- 参数表（SoloParamRepository，查表函数 0x140e9e680）----
constexpr U64 kRepoCount = 0x80;           // + i*0x48：u32 个数
constexpr U64 kRepoCaps = 0x88;            // + i*0x48：ParamResCap*[]
constexpr U64 kRepoStride = 0x48;
constexpr U32 kRepoSlots = 0xFE;
constexpr U64 kParamRowCount = 0x0A;       // u16
constexpr U64 kParamTypeInline = 0x0C;
constexpr U64 kParamTypeOffset = 0x10;     // format2D & 0x80 时：u64 偏移
constexpr U64 kParamFormat2D = 0x2D;
constexpr U64 kParamRows = 0x40;           // {u32 id, u32, u64 data, u64 name}
constexpr U64 kParamRowSize = 0x18;

using DeathPackFn = void(__fastcall*)(U64);
using SelectStartFn = void(__fastcall*)(U64, U32);
using NamedWeaponFindFn = char(__fastcall*)(U64, U64, void*);
using BoxOpenFn = void(__fastcall*)(U64);
using RequestInitFn = void*(__fastcall*)(void*);
using RequestPackFn = void(__fastcall*)(void*);
using RequestFreeFn = void(__fastcall*)(void*);
using DataInitFn = void*(__fastcall*)(void*);
using DataFreeFn = void(__fastcall*)(void*);
using ListAddFn = void(__fastcall*)(U64, const void*);
using ListClearFn = void(__fastcall*)(U64);
using MapEraseAllFn = void(__fastcall*)(U64, U64, U64);
using AllocateFn = void*(__fastcall*)(U64, std::size_t, std::size_t);
using FreeFn = void(__fastcall*)(U64, U64);
using AreaListFn = void(__fastcall*)(U64, U32, U64*);
using DefaultAllocatorFn = U64(__fastcall*)();
using ListReceiveFn = char(__fastcall*)(U64, U64);
using InsManUpdateFn = U64(__fastcall*)(U64, U64);
using InsManBuildFn = void(__fastcall*)(U64*);
constexpr U64 kFree = 0x68;

U64 imageBase = 0;
std::atomic_bool ready{false};
std::atomic<U64> hookCount{0};
std::atomic<U64> deathCount{0};
std::atomic<U64> spawnCount{0};
std::atomic<U64> serveCount{0};
std::atomic<U64> openCount{0};
std::atomic<U64> uploadCount{0};
std::atomic<U64> drawCount{0};

DeathPackFn deathPackOriginal = nullptr;
SelectStartFn selectStartOriginal = nullptr;
NamedWeaponFindFn namedWeaponFindOriginal = nullptr;
BoxOpenFn boxOpenOriginal = nullptr;
ListReceiveFn listReceiveOriginal = nullptr;
InsManUpdateFn insManUpdateOriginal = nullptr;

// 队友最近一次收到房主列表的时刻（GetTickCount64），和「下一帧 InsMan 更新时检查要不要补生成」。
std::atomic<ULONGLONG> lastListTick{0};
std::atomic_bool buildPending{false};

std::mutex poolLock;
std::vector<Record> pool;
// 服务器发来的最近两批（当前局和上一局），只为命名武器查表留着，不写盘。
std::vector<Record> drawnCurrent;
std::vector<Record> drawnPrevious;
// 参数表认出来以后才联网：指纹决定和谁同池，id 表用来检查下载的记录。只写一次，之后只读。
std::atomic<const ParamSets*> params{nullptr};
// 命名武器查表有 8 处调用方，好几处在背包／物品说明界面里，菜单开着时可能反复查。
// 我们不往游戏的 map 里插（插入函数没逆清楚），所以每次查都会落到这里：用哈希索引 O(1) 取，
// 每个 id 只记一次日志。索引跟着池子一起改（都在 poolLock 下）。
// 查表要的只有武器本身、死者英雄和名字。
struct Served {
    Weapon weapon;
    U8 hero = 0;
    wchar_t owner[17]{};
};
std::unordered_map<U64, Served> weaponIndex;
std::unordered_set<U64> loggedWeapons;
constexpr std::size_t kLoggedWeaponLimit = 1024;
std::atomic_bool poolDirty{false};
// 本局第一次死亡的记录 id；后面再死沿用它，Merge 按 id 覆盖，所以一局只留最后一次。开局清零。
std::atomic<U64> runDeathId{0};

void IndexRecord(const Record& record) {
    for (U8 i = 0; i < record.weaponCount && i < kMaxWeapons; ++i) {
        if (!record.weapons[i].namedId) continue;
        Served& served = weaponIndex[record.weapons[i].namedId];
        served.weapon = record.weapons[i];
        served.hero = record.hero;
        std::memcpy(served.owner, record.name, sizeof(served.owner));
    }
}

void RebuildIndex() {
    weaponIndex.clear();
    for (const auto& record : pool) IndexRecord(record);
    for (const auto& record : drawnPrevious) IndexRecord(record);
    for (const auto& record : drawnCurrent) IndexRecord(record);
}

U64 UtcSeconds() noexcept {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    return ((static_cast<U64>(now.dwHighDateTime) << 32) | now.dwLowDateTime) / 10000000ull;
}

// 返回 true 表示这个 id 第一次出现，调用方据此决定记不记日志。
bool FirstSighting(U64 namedId) {
    if (loggedWeapons.size() >= kLoggedWeaponLimit) return false;
    return loggedWeapons.insert(namedId).second;
}

template <class T>
T Entry(U64 rva) noexcept { return reinterpret_cast<T>(imageBase + rva); }

void CopyName(void* destination, const wchar_t* source) noexcept {
    wchar_t buffer[17]{};
    for (int i = 0; i < 16 && source[i]; ++i) buffer[i] = source[i];
    std::memcpy(destination, buffer, sizeof(buffer));
}

// ===== 只碰游戏内存的小函数（含 __try，不得出现需要展开的对象）=====

void* GameAllocate(U64 containerField, std::size_t size) noexcept {
    U64 allocator = 0, vtable = 0, entry = 0;
    if (!Read(containerField, allocator) || !Pointer(allocator)) return nullptr;
    if (!Read(allocator, vtable) || !Pointer(vtable)) return nullptr;
    if (!Read(vtable + kAllocate, entry) || !Pointer(entry)) return nullptr;
    __try { return reinterpret_cast<AllocateFn>(entry)(allocator, size, 8); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

bool TryPack(void* request) noexcept {
    __try {
        Entry<RequestInitFn>(contract::RequestInitRva)(request);
        Entry<RequestPackFn>(contract::RequestPackRva)(request);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void TryFreeRequest(void* request) noexcept {
    __try { Entry<RequestFreeFn>(contract::RequestFreeRva)(request); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// 把一条记录装成临时 CS_DEATHBOX_DATA，交给原版 push_back 深拷贝，再销毁临时对象。
bool TryPushRecord(U64 manager, const Record* record) noexcept {
    alignas(16) U8 data[kDataSize + 0x20]{};
    bool okay = false;
    __try {
        Entry<DataInitFn>(contract::DataInitRva)(data);
        std::memcpy(data + kDataId, &record->id, 8);
        std::memcpy(data + kDataMap, &record->mapId, 4);
        std::memcpy(data + kDataArea, &record->areaId, 4);
        std::memcpy(data + kDataPosition, record->position, 12);
        CopyName(data + kDataName, record->name);
        data[kDataOnline] = static_cast<U8>(record->online ? 1 : 0);
        data[kDataOpened] = 0;
        std::memcpy(data + kDataContributor, &record->id, 8);

        const U32 weapons = record->weaponCount > kMaxWeapons ? 0u : record->weaponCount;
        // 旧的本机记录、服务器下发的记录里可能有永夜局内道具，这里统一滤掉。
        Item kept[kMaxItems]{};
        U32 items = 0;
        for (U32 i = 0; record->itemCount <= kMaxItems && i < record->itemCount; ++i)
            if (!RunBoundGoods(record->items[i].id)) kept[items++] = record->items[i];
        bool filled = true;
        if (weapons) {
            auto* ids = static_cast<U64*>(GameAllocate(reinterpret_cast<U64>(data) + kDataWeaponVector,
                                                       weapons * sizeof(U64)));
            if (ids) {
                for (U32 i = 0; i < weapons; ++i) ids[i] = record->weapons[i].namedId;
                const U64 begin = reinterpret_cast<U64>(ids);
                const U64 end = begin + weapons * sizeof(U64);
                std::memcpy(data + kDataWeaponVector + 0x08, &begin, 8);
                std::memcpy(data + kDataWeaponVector + 0x10, &end, 8);
                std::memcpy(data + kDataWeaponVector + 0x18, &end, 8);
            } else {
                filled = false;
            }
        }
        if (filled && items) {
            auto* pairs = static_cast<Item*>(GameAllocate(reinterpret_cast<U64>(data) + kDataItemVector,
                                                          items * sizeof(Item)));
            if (pairs) {
                for (U32 i = 0; i < items; ++i) pairs[i] = kept[i];
                const U64 begin = reinterpret_cast<U64>(pairs);
                const U64 end = begin + items * sizeof(Item);
                std::memcpy(data + kDataItemVector + 0x08, &begin, 8);
                std::memcpy(data + kDataItemVector + 0x10, &end, 8);
                std::memcpy(data + kDataItemVector + 0x18, &end, 8);
            } else {
                filled = false;
            }
        }
        if (filled) {
            Entry<ListAddFn>(contract::ListAddRva)(manager + kMgrFinalList, data);
            okay = true;
        }
        Entry<DataFreeFn>(contract::DataFreeRva)(data);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return okay;
}

bool TryClearManager(U64 manager) noexcept {
    __try {
        auto clear = Entry<ListClearFn>(contract::ListClearRva);
        clear(manager + kMgrFinalList);
        clear(manager + kMgrDownloadedList);
        clear(manager + kMgrSelectedList);
        // 命名武器 map：和原版失败回调 0x140b14b10 一样递归删节点，再把哨兵指回自己。
        U64 head = 0;
        if (Read(manager + kMgrWeaponMap + 8, head) && Pointer(head)) {
            U64 root = 0;
            if (Read(head + 8, root) && Pointer(root)) {
                Entry<MapEraseAllFn>(contract::MapEraseAllRva)(manager + kMgrWeaponMap + 8,
                                                               manager + kMgrWeaponMap, root);
            }
            *reinterpret_cast<U64*>(head + 0x00) = head;
            *reinterpret_cast<U64*>(head + 0x08) = head;
            *reinterpret_cast<U64*>(head + 0x10) = head;
            *reinterpret_cast<U64*>(manager + kMgrWeaponMap + 0x10) = 0;
        }
        *reinterpret_cast<U8*>(manager + kMgrDownloading) = 0;
        *reinterpret_cast<U8*>(manager + kMgrFinished) = 1;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// 调用方都用 0x140b0d400 初始化过 out，+0x60 是空的内联串（cap 7）；不是这个状态就不动。
bool TryWriteOwnerText(U8* text, const wchar_t* name) noexcept {
    std::size_t length = 0;
    while (length < 16 && name[length]) ++length;
    if (!length) return true;
    __try {
        U64 size = 0, capacity = 0;
        std::memcpy(&size, text + 0x18, 8);
        std::memcpy(&capacity, text + 0x20, 8);
        if (size != 0 || capacity != 7) return false;
        if (length <= 7) {
            std::memcpy(text + 0x08, name, length * sizeof(wchar_t));
            reinterpret_cast<wchar_t*>(text + 0x08)[length] = 0;
        } else {
            auto* heap = static_cast<wchar_t*>(GameAllocate(reinterpret_cast<U64>(text), (length + 1) * sizeof(wchar_t)));
            if (!heap) return false;
            std::memcpy(heap, name, length * sizeof(wchar_t));
            heap[length] = 0;
            std::memcpy(text + 0x08, &heap, 8);
            capacity = length;
            std::memcpy(text + 0x20, &capacity, 8);
        }
        size = length;
        std::memcpy(text + 0x18, &size, 8);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// 不甘点数固定 0（最低档），首任英雄 = 死者英雄，主人 = 死者名字。
bool TryWriteNamedWeapon(void* out, const Served* served) noexcept {
    auto* bytes = static_cast<U8*>(out);
    TryWriteOwnerText(bytes + kWeaponOwnerText, served->owner);
    __try {
        std::memcpy(bytes + kWeaponId, &served->weapon.namedId, 8);
        std::memcpy(bytes + kWeaponInstance, served->weapon.instance, kInstancePayload);
        bytes[kWeaponFlag] = served->weapon.flag;
        std::memcpy(bytes + kWeaponOwner, served->owner, sizeof(served->owner));
        bytes[kWeaponFirstHero] = served->hero;
        const U32 regret = 0;
        std::memcpy(bytes + kWeaponRegret, &regret, 4);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// 原版 SelectStart 第一步：0x140b144c0 往一个 vector<u32> 里写这张图的候选区域（和死亡记录 +0xc 同一编码，
// 原版本机抽选 0x140b12ce0 按相等匹配）。vector 用默认分配器，用完按原版的方式还回去。
U32 TryCandidateAreas(U64 manager, U32 mapId, U32* out, U32 capacity) noexcept {
    __try {
        const U64 allocator = Entry<DefaultAllocatorFn>(contract::DefaultAllocatorRva)();
        if (!Pointer(allocator)) return 0;
        U64 vector[4]{allocator, 0, 0, 0};
        Entry<AreaListFn>(contract::AreaListRva)(manager, mapId, vector);
        U32 count = 0;
        if (vector[1] && vector[2] > vector[1] && (vector[2] - vector[1]) % 4 == 0) {
            const U64 total = (vector[2] - vector[1]) / 4;
            count = static_cast<U32>(total < capacity ? total : capacity);
            std::memcpy(out, reinterpret_cast<const void*>(vector[1]), count * 4ull);
        }
        if (vector[1]) {
            const U64 vtable = *reinterpret_cast<const U64*>(allocator);
            reinterpret_cast<FreeFn>(*reinterpret_cast<const U64*>(vtable + kFree))(allocator, vector[1]);
        }
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

char TryOriginalFind(U64 manager, U64 namedId, void* out) noexcept {
    __try { return namedWeaponFindOriginal(manager, namedId, out); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

bool TryOriginalOpen(U64 data) noexcept {
    __try { boxOpenOriginal(data); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// ===== 联机 =====

// 1 房主或单人，0 队友，-1 读不到（调用方按房主处理）。
int TryHostOrSolo() noexcept {
    U64 gameMan = 0;
    U8 flag = 0;
    if (!Read(imageBase + contract::GameManRva, gameMan) || !Pointer(gameMan)) return -1;
    if (!Read(gameMan + kGameManHostOrSolo, flag)) return -1;
    return flag ? 1 : 0;
}

U64 TryManager() noexcept {
    U64 holder = 0, manager = 0;
    if (!Read(imageBase + contract::ManagerHolderRva, holder) || !Pointer(holder)) return 0;
    if (!Read(holder + kManagerSlot, manager) || !Pointer(manager)) return 0;
    return manager;
}

// 房主发来的 list<CS_DEATHBOX_DATA>（节点 +0 next、+0x10 数据）逐条交给原版 push_back 深拷贝进 mgr+0x48。
// 返回放进去的条数，ids 记前 capacity 条的 id。
U32 TryAdoptList(U64 manager, U64 list, U64* ids, U32 capacity) noexcept {
    U32 count = 0;
    __try {
        const U64 head = *reinterpret_cast<const U64*>(list + 8);
        if (!Pointer(head)) return 0;
        const auto add = Entry<ListAddFn>(contract::ListAddRva);
        U64 node = *reinterpret_cast<const U64*>(head);
        for (std::size_t i = 0; i < kListWalkLimit && Pointer(node) && node != head; ++i) {
            add(manager + kMgrFinalList, reinterpret_cast<const void*>(node + 0x10));
            if (count < capacity) ids[count] = *reinterpret_cast<const U64*>(node + 0x10);
            ++count;
            node = *reinterpret_cast<const U64*>(node);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return count;
}

// InsMan 的 map<u64, 实例*>（节点 +0 左、+0x10 右、+0x19 哨兵标志、+0x20 键）里有没有这个 id。
// 由带 __try 的调用方兜住读错。
bool InstanceExists(U64 head, U64 key) noexcept {
    U64 node = *reinterpret_cast<const U64*>(head + 8);
    U64 candidate = head;
    for (int depth = 0; depth < 64 && Pointer(node) && !*reinterpret_cast<const U8*>(node + 0x19); ++depth) {
        if (*reinterpret_cast<const U64*>(node + 0x20) < key) {
            node = *reinterpret_cast<const U64*>(node + 0x10);
        } else {
            candidate = node;
            node = *reinterpret_cast<const U64*>(node);
        }
    }
    return candidate != head && !(key < *reinterpret_cast<const U64*>(candidate + 0x20));
}

// mgr+0x48 里还没有实例的条数；-1 读不到。开过的尸体原版只在实例上打 +0xad 标记、不从表里删，
// 所以同一份列表再收一次不会把开过的生成回来。
int TryCountUnbuilt(U64 insMan, U64 manager, U32& listed) noexcept {
    listed = 0;
    __try {
        const U64 head = *reinterpret_cast<const U64*>(insMan + kInsManMap);
        const U64 listHead = *reinterpret_cast<const U64*>(manager + kMgrFinalList + 8);
        if (!Pointer(head) || !Pointer(listHead)) return -1;
        int missing = 0;
        U64 node = *reinterpret_cast<const U64*>(listHead);
        for (std::size_t i = 0; i < kListWalkLimit && Pointer(node) && node != listHead; ++i) {
            ++listed;
            if (!InstanceExists(head, *reinterpret_cast<const U64*>(node + 0x10))) ++missing;
            node = *reinterpret_cast<const U64*>(node);
        }
        return missing;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// mgr+0x48 里有几条的区域（CS_DEATHBOX_DATA +0xc）在 areas 里；total 返回总条数，读不到返回 -1。
int TryCountInAreas(U64 manager, const U32* areas, U32 areaCount, U32& total) noexcept {
    total = 0;
    __try {
        const U64 listHead = *reinterpret_cast<const U64*>(manager + kMgrFinalList + 8);
        if (!Pointer(listHead)) return -1;
        int inside = 0;
        U64 node = *reinterpret_cast<const U64*>(listHead);
        for (std::size_t i = 0; i < kListWalkLimit && Pointer(node) && node != listHead; ++i) {
            ++total;
            const U32 area = *reinterpret_cast<const U32*>(node + 0x10 + kDataArea);
            for (U32 a = 0; a < areaCount; ++a) {
                if (areas[a] != area) continue;
                ++inside;
                break;
            }
            node = *reinterpret_cast<const U64*>(node);
        }
        return inside;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// 原版生成函数：遍历 mgr+0x48，表里没有的 id 才插入（已有的会先 new 再丢，漏几百字节，所以只在缺的时候调）。
bool TryBuild(U64 insMan) noexcept {
    U64 holder = insMan;
    __try {
        Entry<InsManBuildFn>(contract::InsManBuildRva)(&holder);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// ===== 记录构造（纯内存，不调游戏函数）=====

bool BuildRecord(const U8* request, Record& record, U32& slotCount) noexcept {
    U64 nameSize = 0, nameCapacity = 0;
    std::memcpy(&nameSize, request + kReqName + 0x18, 8);
    std::memcpy(&nameCapacity, request + kReqName + 0x20, 8);
    if (nameSize == 0 || nameSize > 64) return false;
    const wchar_t* name = reinterpret_cast<const wchar_t*>(request + kReqName + 0x08);
    wchar_t heapName[17]{};
    if (nameCapacity > 7) {
        U64 heap = 0;
        std::memcpy(&heap, request + kReqName + 0x08, 8);
        if (!Copy(heap, heapName, sizeof(heapName) - sizeof(wchar_t))) return false;
        name = heapName;
    }
    U32 area = 0;
    std::memcpy(&area, request + kReqArea, 4);
    if (area == kInvalidArea) return false;

    record = Record{};
    record.id = MakeLocalId(area);
    std::memcpy(&record.mapId, request + kReqMap, 4);
    record.areaId = area;
    std::memcpy(record.position, request + kReqPosition, 12);
    std::memcpy(&record.extra, request + kReqExtra, 4);
    std::memcpy(&record.online, request + kReqOnline, 4);
    record.hero = request[kReqHero];
    for (int i = 0; i < 16 && name[i]; ++i) record.name[i] = name[i];
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    record.createdUtc = ((static_cast<U64>(now.dwHighDateTime) << 32) | now.dwLowDateTime) / 10000000ull;

    // 武器：原版打包器只放没带不甘的武器（实例 +0x20 非 0 的跳过），所以捡来的不甘武器不会再掉。
    // 上传前随机留一半。
    U64 begin = 0, end = 0;
    std::memcpy(&begin, request + kReqWeaponVector + 0x08, 8);
    std::memcpy(&end, request + kReqWeaponVector + 0x10, 8);
    if (begin && end > begin && (end - begin) % kSlotSize == 0) {
        U64 count = (end - begin) / kSlotSize;
        if (count > kMaxSlots) count = kMaxSlots;
        U8 slots[kMaxSlots * kSlotSize]{};
        if (Copy(begin, slots, static_cast<std::size_t>(count) * kSlotSize)) {
            U8 chosen[kMaxWeapons]{};
            const std::size_t keep = PickHalf(static_cast<std::size_t>(count), MakeLocalId(record.id), chosen);
            for (std::size_t i = 0; i < keep; ++i) {
                const U8* slot = slots + chosen[i] * kSlotSize;
                Weapon& weapon = record.weapons[record.weaponCount++];
                weapon.namedId = MakeLocalId(record.id ^ (i + 1));
                std::memcpy(weapon.instance, slot, kInstancePayload);
                weapon.flag = static_cast<U8>(slot[0x1C] & 1);
            }
            slotCount = static_cast<U32>(count);
        }
    }
    // 道具照原版全带上。
    std::memcpy(&begin, request + kReqItemVector + 0x08, 8);
    std::memcpy(&end, request + kReqItemVector + 0x10, 8);
    if (begin && end >= begin && (end - begin) % 8 == 0) {
        const U64 count = (end - begin) / 8;
        for (U64 i = 0; i < count && record.itemCount < kMaxItems; ++i) {
            Item item{};
            if (!Copy(begin + i * 8, &item, sizeof(item))) break;
            if (item.id == 0xFFFFFFFFu || item.count == 0 || RunBoundGoods(item.id)) continue;
            record.items[record.itemCount++] = item;
        }
    }
    return record.weaponCount != 0 || record.itemCount != 0;
}

// ===== 参数表 =====

// 参数表类型名：format2D 带 0x80 时在偏移处，否则内联在 +0xc。逐字节读，免得越过表尾。
bool ParamTypeName(U64 file, char (&name)[48]) noexcept {
    U8 format = 0;
    if (!Read(file + kParamFormat2D, format)) return false;
    U64 at = file + kParamTypeInline;
    if (format & 0x80) {
        U64 offset = 0;
        if (!Read(file + kParamTypeOffset, offset) || !offset || offset > 0x4000000) return false;
        at = file + offset;
    }
    for (std::size_t i = 0; i + 1 < sizeof(name); ++i) {
        if (!Read(at + i, name[i])) return false;
        if (!name[i]) return true;
    }
    name[sizeof(name) - 1] = 0;
    return true;
}

bool ReadRowIds(U64 file, std::vector<U32>& ids) {
    U16 rows = 0;
    if (!Read(file + kParamRowCount, rows) || !rows) return false;
    std::vector<U8> raw(static_cast<std::size_t>(rows) * kParamRowSize);
    if (!Copy(file + kParamRows, raw.data(), raw.size())) return false;
    ids.resize(rows);
    for (std::size_t i = 0; i < rows; ++i) std::memcpy(&ids[i], raw.data() + i * kParamRowSize, 4);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return true;
}

// 游戏把参数表载完以后才认得出这五张；任何一张没找到就返回 false，过一秒再试。
bool ReadParamSets(ParamSets& sets) {
    U64 repo = 0;
    if (!Read(imageBase + contract::ParamRepoRva, repo) || !Pointer(repo)) return false;
    struct Want { const char* type; std::vector<U32>* ids; bool found; };
    Want wants[]{
        {"EQUIP_PARAM_WEAPON_ST", &sets.weapons, false},
        {"EQUIP_PARAM_GOODS_ST", &sets.goods, false},
        {"ATTACHEFFECT_PARAM_ST", &sets.affixes, false},
        {"SWORD_ARTS_PARAM_ST", &sets.arts, false},
        {"MAGIC_PARAM_ST", &sets.magic, false},
    };
    for (U32 slot = 0; slot < kRepoSlots; ++slot) {
        U32 count = 0;
        U64 cap = 0, header = 0, file = 0;
        if (!Read(repo + kRepoCount + slot * kRepoStride, count) || !count || count > 16) continue;
        if (!Read(repo + kRepoCaps + slot * kRepoStride, cap) || !Pointer(cap)) continue;
        if (!Read(cap + 0x80, header) || !Pointer(header) || !Read(header + 0x80, file) || !Pointer(file)) continue;
        char name[48]{};
        if (!ParamTypeName(file, name)) continue;
        for (auto& want : wants) {
            if (want.found || std::strcmp(name, want.type) != 0) continue;
            want.found = ReadRowIds(file, *want.ids);
        }
    }
    for (const auto& want : wants) {
        if (!want.found) return false;
    }
    const std::vector<U32>* tables[]{&sets.weapons, &sets.goods, &sets.affixes};
    std::snprintf(sets.fingerprint, sizeof(sets.fingerprint), "%016llx", FingerprintTables(tables, 3));
    return true;
}

// 连续两次读到同样的指纹才算载完（载入过程中表可能还在变）。只在后台线程调用。
void TryLoadParams() {
    static ParamSets last;
    static bool haveLast = false;
    auto* sets = new ParamSets();
    if (!ReadParamSets(*sets)) {
        delete sets;
        haveLast = false;
        return;
    }
    if (!haveLast || std::strcmp(last.fingerprint, sets->fingerprint) != 0 || last.weapons.size() != sets->weapons.size()) {
        last = *sets;
        haveLast = true;
        delete sets;
        return;
    }
    params.store(sets, std::memory_order_release);
    Log("PARAMS_READY fp=%s weapons=%llu goods=%llu affixes=%llu arts=%llu magic=%llu", sets->fingerprint,
        static_cast<U64>(sets->weapons.size()), static_cast<U64>(sets->goods.size()), static_cast<U64>(sets->affixes.size()),
        static_cast<U64>(sets->arts.size()), static_cast<U64>(sets->magic.size()));
}

// ===== 开局抽取 =====

// 请求在临时线程里跑，游戏线程只等 kDrawWaitMs；等不到就走本机池，线程跑完自己收尾。
struct DrawJob {
    std::atomic<int> references{2};
    HANDLE done = nullptr;
    std::string body;
    std::string response;
    int status = -1;
};

void ReleaseJob(DrawJob* job) noexcept {
    if (job->references.fetch_sub(1) != 1) return;
    CloseHandle(job->done);
    delete job;
}

DWORD WINAPI DrawThread(LPVOID parameter) {
    auto* job = static_cast<DrawJob*>(parameter);
    job->status = NetPost(L"draw", job->body, job->response, kDrawTimeoutMs);
    SetEvent(job->done);
    ReleaseJob(job);
    return 0;
}

// 返回 HTTP 状态码（-1 连不上，-2 等超时，-3 没起线程，-4 回包不对）；200 时 out 是检查过的记录。
int DrawFromServer(const ParamSets& sets, U32 mapId, const std::vector<U32>& areas, std::vector<Record>& out,
                   U32& droppedWeapons, U32& droppedItems, U64& waitedMs) {
    out.clear();
    droppedWeapons = droppedItems = 0;
    auto* job = new DrawJob();
    job->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!job->done) { delete job; return -3; }
    job->body = DrawBody(sets.fingerprint, mapId, areas);
    const ULONGLONG started = GetTickCount64();
    const HANDLE thread = CreateThread(nullptr, 0, DrawThread, job, 0, nullptr);
    if (!thread) {
        CloseHandle(job->done);
        delete job;
        return -3;
    }
    CloseHandle(thread);
    const bool finished = WaitForSingleObject(job->done, kDrawWaitMs) == WAIT_OBJECT_0;
    waitedMs = GetTickCount64() - started;
    int status = -2;
    std::vector<Record> parsed;
    if (finished) {
        status = job->status;
        if (status == 200 && !ParseRecords(job->response, parsed)) status = -4;
    }
    ReleaseJob(job);
    for (auto& record : parsed) {
        U32 lostWeapons = 0, lostItems = 0;
        const bool kept = SanitizeDownloaded(record, sets, &lostWeapons, &lostItems);
        droppedWeapons += lostWeapons;
        droppedItems += lostItems;
        if (kept && out.size() < kSpawnLimit) out.push_back(record);
    }
    return status;
}

// 队友：按房主列表里的服务器 id 向服务器取记录，放进命名武器索引，物品说明才查得到死者名字。
// 后台线程跑，游戏线程不等；服务器不把它算成被抽。房主用的不是服务器尸体时没有 id 可取。
struct FetchJob {
    std::string body;
    const ParamSets* sets = nullptr;
};

DWORD WINAPI FetchThread(LPVOID parameter) {
    auto* job = static_cast<FetchJob*>(parameter);
    std::string response;
    const int status = NetPost(L"fetch", job->body, response, kDrawTimeoutMs);
    std::vector<Record> parsed, kept;
    if (status == 200 && ParseRecords(response, parsed)) {
        for (auto& record : parsed) {
            if (SanitizeDownloaded(record, *job->sets) && kept.size() < kSpawnLimit * 2) kept.push_back(record);
        }
        std::lock_guard<std::mutex> guard(poolLock);
        drawnPrevious.swap(drawnCurrent);
        drawnCurrent = kept;
        RebuildIndex();
    }
    Log("GUEST_FETCH status=%d records=%llu kept=%llu", status, static_cast<U64>(parsed.size()), static_cast<U64>(kept.size()));
    delete job;
    return 0;
}

void StartFetch(const std::vector<U64>& ids) {
    const ParamSets* sets = params.load(std::memory_order_acquire);
    if (!sets || !NetEnabled()) return;
    if (std::none_of(ids.begin(), ids.end(), [](U64 id) { return (id & kIdTagMask) == kServerIdTag; })) return;
    auto* job = new FetchJob{FetchBody(sets->fingerprint, ids), sets};
    const HANDLE thread = CreateThread(nullptr, 0, FetchThread, job, 0, nullptr);
    if (thread) CloseHandle(thread);
    else delete job;
}

// ===== 钩子 =====

void __fastcall DeathPackHook(U64 manager) noexcept {
    // 原版这里先看联网状态（0x1401fe1c0()==2），MOD 离线永远不成立，所以不调用原函数，
    // 只复用它的打包器把当局信息收齐，再写进本机池。
    deathCount.fetch_add(1);
    alignas(16) U8 request[kRequestSize]{};
    if (!TryPack(request)) {
        Log("DEATH_PACK_FAILED exception manager=0x%llX", manager);
        return;
    }
    Record record;
    U32 slots = 0;
    const bool built = BuildRecord(request, record, slots);
    TryFreeRequest(request);
    if (!built) {
        Log("DEATH_SKIPPED nothing-to-leave manager=0x%llX", manager);
        return;
    }
    U64 firstId = 0;
    const bool replaced = !runDeathId.compare_exchange_strong(firstId, record.id);
    if (replaced) record.id = firstId;
    U64 size = 0;
    {
        std::lock_guard<std::mutex> guard(poolLock);
        Merge(pool, record);
        IndexRecord(record);
        size = pool.size();
    }
    poolDirty.store(true);
    Log("DEATH_CAPTURED id=0x%llX replaced=%u hero=%u map=%u area=%u slots=%u kept=%u items=%u affix=%u pool=%llu",
        record.id, replaced ? 1u : 0u, unsigned(record.hero), record.mapId, record.areaId, slots,
        unsigned(record.weaponCount), unsigned(record.itemCount), kRegretAffixBase + record.hero * 100u, size);
    for (U8 i = 0; i < record.weaponCount; ++i) {
        U32 weaponId = 0;
        std::memcpy(&weaponId, record.weapons[i].instance, 4);
        Log("DEATH_WEAPON %u nwid=0x%llX weapon=%u", unsigned(i), record.weapons[i].namedId, weaponId & 0x0FFFFFFFu);
    }
}

void __fastcall SelectStartHook(U64 manager, U32 mapId) noexcept {
    // 不调用原函数：离线时它建的 DownloadJob 直接失败，失败回调（0x140b14b10）会把
    // mgr 上所有列表和命名武器 map 清空，我们塞进去的记录会一起没了。
    if (!Pointer(manager)) return;
    runDeathId.store(0);
    U32 candidates[kMaxAreas]{};
    const U32 areaCount = TryCandidateAreas(manager, mapId, candidates, static_cast<U32>(kMaxAreas));
    // 队友不抽、不注入：尸体由房主发（见文件头）。读不到身份时按房主处理。
    const int role = TryHostOrSolo();
    if (role == 0) {
        // 清掉上一局残留；房主的列表如果已经先到了就留着（区域全对不上这张图的就是旧的，照样清）。
        const ULONGLONG received = lastListTick.load();
        bool keep = received && GetTickCount64() - received < kKeepReceivedMs;
        if (keep && areaCount) {
            U32 total = 0;
            if (TryCountInAreas(manager, candidates, areaCount, total) == 0 && total) keep = false;
        }
        const bool cleared = !keep && TryClearManager(manager);
        Log("SELECT_GUEST map=%u areas=%u kept_host_list=%u cleared=%u", mapId, areaCount, keep ? 1u : 0u, cleared ? 1u : 0u);
        return;
    }
    const std::vector<U32> areas(candidates, candidates + areaCount);

    // 只用服务器抽的（服务器不给请求者自己的尸体）。拿不到（没联网、超时、参数表还没认出来）这局就不出尸体：
    // 本机池只记录自己的死亡，不能用来补足远端抽取。
    std::vector<Record> chosen;
    int status = 0;
    U32 droppedWeapons = 0, droppedItems = 0;
    U64 waited = 0;
    const ParamSets* sets = params.load(std::memory_order_acquire);
    if (sets && NetEnabled() && !areas.empty()) {
        status = DrawFromServer(*sets, mapId, areas, chosen, droppedWeapons, droppedItems, waited);
        if (status == 200) drawCount.fetch_add(1);
    }
    if (status == 200) {
        std::lock_guard<std::mutex> guard(poolLock);
        drawnPrevious.swap(drawnCurrent);
        drawnCurrent = chosen;
        RebuildIndex();
    } else {
        chosen.clear();
    }
    if (!TryClearManager(manager)) {
        Log("SELECT_FAILED clear map=%u", mapId);
        return;
    }
    U32 injected = 0;
    for (const auto& record : chosen) injected += TryPushRecord(manager, &record) ? 1u : 0u;
    spawnCount.fetch_add(injected);
    Log("SELECT_INJECTED map=%u areas=%u status=%d wait_ms=%llu picked=%llu injected=%u dropped_weapons=%u dropped_items=%u "
        "role=%s", mapId, areaCount, status, waited, static_cast<U64>(chosen.size()), injected, droppedWeapons, droppedItems,
        role > 0 ? "host_or_solo" : "unknown");
    for (const auto& record : chosen) {
        Log("SELECT_RECORD id=0x%llX area=%u hero=%u weapons=%u items=%u", record.id, record.areaId,
            unsigned(record.hero), unsigned(record.weaponCount), unsigned(record.itemCount));
    }
}

char __fastcall NamedWeaponFindHook(U64 manager, U64 namedId, void* out) noexcept {
    const char found = TryOriginalFind(manager, namedId, out);
    if (found || !out || !namedId) return found;
    Served served{};
    bool known = false, first = false;
    {
        std::lock_guard<std::mutex> guard(poolLock);
        const auto hit = weaponIndex.find(namedId);
        if (hit != weaponIndex.end()) {
            served = hit->second;
            known = true;
        }
        first = FirstSighting(namedId);
    }
    if (!known) {
        if (first) Log("WEAPON_MISS nwid=0x%llX", namedId);
        return 0;
    }
    if (!TryWriteNamedWeapon(out, &served)) return 0;
    serveCount.fetch_add(1);
    if (first) {
        U32 weaponId = 0;
        std::memcpy(&weaponId, served.weapon.instance, 4);
        Log("WEAPON_SERVED nwid=0x%llX weapon=%u hero=%u affix=%u", namedId, weaponId & 0x0FFFFFFFu,
            unsigned(served.hero), kRegretAffixBase + served.hero * 100u);
    }
    return 1;
}

void __fastcall BoxOpenHook(U64 data) noexcept {
    U64 id = 0;
    U8 before = 1;
    const bool readable = Pointer(data) && Read(data + kDataId, id) && Read(data + kDataOpened, before);
    if (!TryOriginalOpen(data)) {
        Log("OPEN_FAILED exception id=0x%llX", id);
        return;
    }
    U8 after = before;
    if (!readable || !Read(data + kDataOpened, after) || before) return;
    if (!after) {
        // 队友这边原版只发 0x66 给房主，由房主开箱掉落、再用 0x67 通知所有人。
        Log("BOX_OPEN_SENT_TO_HOST id=0x%llX", id);
        return;
    }
    openCount.fetch_add(1);
    bool consumed = false;
    {
        std::lock_guard<std::mutex> guard(poolLock);
        for (auto& record : pool) {
            if (record.id != id) continue;
            record.opened = 1;
            consumed = true;
            break;
        }
    }
    if (consumed) poolDirty.store(true);
    Log("BOX_OPENED id=0x%llX consumed=%u source=%s", id, consumed ? 1u : 0u,
        (id & kIdTagMask) == kServerIdTag ? "server" : "local");
}

// 队友收房主的尸体列表（0x5c）。原版收到后会清空 mgr 再逐具下载命名武器，离线必失败；
// 这里把列表原样放进 mgr+0x48，然后返回 0，让 Manager::Update 跳过原版那段（它照常释放临时列表）。
char __fastcall ListReceiveHook(U64 self, U64 list) noexcept {
    const char got = listReceiveOriginal(self, list);
    if (!got || !Pointer(list)) return got;
    const U64 manager = TryManager();
    if (!manager || !TryClearManager(manager)) {
        Log("GUEST_LIST_NATIVE reason=%s", manager ? "clear_failed" : "no_manager");
        return got;
    }
    U64 ids[16]{};
    const U32 count = TryAdoptList(manager, list, ids, 16);
    lastListTick.store(GetTickCount64());
    buildPending.store(true);
    spawnCount.fetch_add(count);
    Log("GUEST_LIST_ADOPTED count=%u", count);
    for (U32 i = 0; i < count && i < 16; ++i) Log("GUEST_LIST_RECORD id=0x%llX", ids[i]);
    StartFetch(std::vector<U64>(ids, ids + (count < 16 ? count : 16)));
    return 0;
}

// InsMan 每帧更新（它拥有实例表）。收到房主列表后的第一帧看一次：列表里有、表里还没有的，调原版生成补上。
// 原版的一次性生成如果在收包之后才跑，这里查到全都有，什么也不做。
U64 __fastcall InsManUpdateHook(U64 insMan, U64 context) noexcept {
    if (buildPending.load(std::memory_order_relaxed) && buildPending.exchange(false) && Pointer(insMan)) {
        const U64 manager = TryManager();
        U32 listed = 0;
        const int missing = manager ? TryCountUnbuilt(insMan, manager, listed) : -1;
        const bool built = missing > 0 && TryBuild(insMan);
        Log("GUEST_BUILD listed=%u missing=%d built=%u", listed, missing, built ? 1u : 0u);
    }
    return insManUpdateOriginal(insMan, context);
}

bool ValidateImage(U64 base) noexcept {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!Read(base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 0x100000) return false;
    if (!Read(base + static_cast<U64>(dos.e_lfanew), nt) || nt.Signature != IMAGE_NT_SIGNATURE) return false;
    if (nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) return false;
    return nt.FileHeader.TimeDateStamp == contract::ImageTimestamp &&
           nt.OptionalHeader.SizeOfImage == contract::ImageSize;
}

bool ValidateFunctions(U64 base) noexcept {
    struct Check { const char* name; U64 rva; const unsigned char* bytes; std::size_t size; };
    const Check checks[]{
        {"DeathPack", contract::DeathPackRva, contract::DeathPackBytes, sizeof contract::DeathPackBytes},
        {"SelectStart", contract::SelectStartRva, contract::SelectStartBytes, sizeof contract::SelectStartBytes},
        {"NamedWeaponFind", contract::NamedWeaponFindRva, contract::NamedWeaponFindBytes, sizeof contract::NamedWeaponFindBytes},
        {"BoxOpen", contract::BoxOpenRva, contract::BoxOpenBytes, sizeof contract::BoxOpenBytes},
        {"RequestInit", contract::RequestInitRva, contract::RequestInitBytes, sizeof contract::RequestInitBytes},
        {"RequestPack", contract::RequestPackRva, contract::RequestPackBytes, sizeof contract::RequestPackBytes},
        {"RequestFree", contract::RequestFreeRva, contract::RequestFreeBytes, sizeof contract::RequestFreeBytes},
        {"DataInit", contract::DataInitRva, contract::DataInitBytes, sizeof contract::DataInitBytes},
        {"DataFree", contract::DataFreeRva, contract::DataFreeBytes, sizeof contract::DataFreeBytes},
        {"ListAdd", contract::ListAddRva, contract::ListAddBytes, sizeof contract::ListAddBytes},
        {"ListClear", contract::ListClearRva, contract::ListClearBytes, sizeof contract::ListClearBytes},
        {"MapEraseAll", contract::MapEraseAllRva, contract::MapEraseAllBytes, sizeof contract::MapEraseAllBytes},
        {"AreaList", contract::AreaListRva, contract::AreaListBytes, sizeof contract::AreaListBytes},
        {"DefaultAllocator", contract::DefaultAllocatorRva, contract::DefaultAllocatorBytes, sizeof contract::DefaultAllocatorBytes},
        {"ListReceive", contract::ListReceiveRva, contract::ListReceiveBytes, sizeof contract::ListReceiveBytes},
        {"InsManUpdate", contract::InsManUpdateRva, contract::InsManUpdateBytes, sizeof contract::InsManUpdateBytes},
        {"InsManBuild", contract::InsManBuildRva, contract::InsManBuildBytes, sizeof contract::InsManBuildBytes},
    };
    bool okay = true;
    for (const auto& check : checks) {
        unsigned char actual[32]{};
        const bool read = Copy(base + check.rva, actual, check.size);
        if (read && std::memcmp(actual, check.bytes, check.size) == 0) continue;
        Log("CONTRACT_MISMATCH which=%s rva=0x%llX readable=%u", check.name, check.rva, read ? 1u : 0u);
        okay = false;
    }
    return okay;
}

}  // namespace

bool Install(U64 base) noexcept {
    imageBase = base;
    if (!ValidateImage(base)) {
        Log("INSTALL_SKIPPED reason=image_mismatch base=0x%llX", base);
        return false;
    }
    if (!ValidateFunctions(base)) {
        Log("INSTALL_SKIPPED reason=contract_mismatch");
        return false;
    }
    {
        std::lock_guard<std::mutex> guard(poolLock);
        const bool loaded = LoadRecords(gDirectory, pool);
        RebuildIndex();
        Log("POOL_LOADED ok=%u records=%llu weapons=%llu", loaded ? 1u : 0u, static_cast<U64>(pool.size()),
            static_cast<U64>(weaponIndex.size()));
    }
    const auto init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        Log("INSTALL_SKIPPED reason=minhook status=%d", static_cast<int>(init));
        return false;
    }
    struct Hook { U64 rva; void* detour; void** original; const char* name; };
    const Hook hooks[]{
        {contract::DeathPackRva, reinterpret_cast<void*>(&DeathPackHook), reinterpret_cast<void**>(&deathPackOriginal), "DeathPack"},
        {contract::SelectStartRva, reinterpret_cast<void*>(&SelectStartHook), reinterpret_cast<void**>(&selectStartOriginal), "SelectStart"},
        {contract::NamedWeaponFindRva, reinterpret_cast<void*>(&NamedWeaponFindHook), reinterpret_cast<void**>(&namedWeaponFindOriginal), "NamedWeaponFind"},
        {contract::BoxOpenRva, reinterpret_cast<void*>(&BoxOpenHook), reinterpret_cast<void**>(&boxOpenOriginal), "BoxOpen"},
        {contract::ListReceiveRva, reinterpret_cast<void*>(&ListReceiveHook), reinterpret_cast<void**>(&listReceiveOriginal), "ListReceive"},
        {contract::InsManUpdateRva, reinterpret_cast<void*>(&InsManUpdateHook), reinterpret_cast<void**>(&insManUpdateOriginal), "InsManUpdate"},
    };
    void* installed[std::size(hooks)]{};
    std::size_t count = 0;
    for (const auto& hook : hooks) {
        auto* address = reinterpret_cast<void*>(base + hook.rva);
        const auto created = MH_CreateHook(address, hook.detour, hook.original);
        const auto enabled = created == MH_OK ? MH_EnableHook(address) : created;
        if (enabled != MH_OK) {
            if (created == MH_OK) (void)MH_RemoveHook(address);
            for (std::size_t i = 0; i < count; ++i) { (void)MH_DisableHook(installed[i]); (void)MH_RemoveHook(installed[i]); }
            Log("INSTALL_SKIPPED reason=hook which=%s status=%d", hook.name, static_cast<int>(enabled));
            return false;
        }
        installed[count++] = address;
    }
    hookCount.store(count);
    ready.store(true, std::memory_order_release);
    Log("DEATHBOX_READY hooks=%llu spawn_limit=%llu record_version=%u", hookCount.load(),
        static_cast<U64>(kSpawnLimit), kRecordVersion);
    return true;
}

void Shutdown() noexcept {
    if (!ready.exchange(false)) return;
    (void)MH_DisableHook(MH_ALL_HOOKS);
}

Stats Snapshot() noexcept {
    Stats stats;
    stats.hooks = hookCount.load();
    stats.deaths = deathCount.load();
    stats.spawned = spawnCount.load();
    stats.served = serveCount.load();
    stats.opened = openCount.load();
    stats.uploaded = uploadCount.load();
    stats.drawn = drawCount.load();
    return stats;
}

bool SavePoolIfDirty() noexcept {
    if (!poolDirty.exchange(false)) return false;
    std::vector<Record> copy;
    {
        std::lock_guard<std::mutex> guard(poolLock);
        copy = pool;
    }
    const bool saved = SaveRecords(gDirectory, copy);
    if (!saved) Log("POOL_SAVE_FAILED records=%llu", static_cast<U64>(copy.size()));
    return saved;
}

void NetTick() noexcept {
    static ULONGLONG nextParams = 0, nextUpload = 0, backoff = 0;
    static bool blocked = false;
    if (!ready.load(std::memory_order_acquire)) return;
    const ULONGLONG now = GetTickCount64();
    const ParamSets* sets = params.load(std::memory_order_acquire);
    if (!sets) {
        if (now >= nextParams) {
            nextParams = now + 1000;
            TryLoadParams();
        }
        return;
    }
    if (blocked || !NetEnabled() || now < nextUpload) return;
    // 一次传一条：本机自己的、没传过、没开过、一天内的。
    Record pending{};
    bool have = false;
    const U64 utc = UtcSeconds();
    {
        std::lock_guard<std::mutex> guard(poolLock);
        for (const auto& record : pool) {
            if ((record.id & kIdTagMask) != kLocalIdTag || (record.flags & (kFlagUploaded | kFlagRejected)) || record.opened) continue;
            if (!(record.weaponCount || record.itemCount) || record.createdUtc + kUploadMaxAgeSeconds < utc) continue;
            pending = record;
            have = true;
            break;
        }
    }
    if (!have) {
        nextUpload = now + 1000;
        return;
    }
    std::string response;
    const int status = NetPost(L"records", UploadBody(sets->fingerprint, pending), response, kUploadTimeoutMs);
    // 400／413 是记录本身不行，不再重试；401／403 是身份被停用，本次不再传；
    // 其余（连不上、404 服务器还没更新、429、5xx）退避重试。
    const bool done = status == 200 || status == 400 || status == 413;
    if (done) {
        {
            std::lock_guard<std::mutex> guard(poolLock);
            for (auto& record : pool) {
                if (record.id != pending.id || record.createdUtc != pending.createdUtc) continue;
                record.flags |= status == 200 ? kFlagUploaded : kFlagRejected;
                break;
            }
        }
        poolDirty.store(true);
        backoff = 0;
        nextUpload = now + 500;
        if (status == 200) uploadCount.fetch_add(1);
        Log("UPLOAD_%s id=0x%llX status=%d reply=%.80s", status == 200 ? "OK" : "REJECTED", pending.id, status, response.c_str());
    } else if (status == 401 || status == 403) {
        blocked = true;
        Log("UPLOAD_BLOCKED status=%d", status);
    } else {
        backoff = backoff ? (backoff * 2 > 600000 ? 600000 : backoff * 2) : 15000;
        nextUpload = now + backoff;
        Log("UPLOAD_RETRY id=0x%llX status=%d wait_ms=%llu", pending.id, status, static_cast<U64>(backoff));
    }
}

}  // namespace db
