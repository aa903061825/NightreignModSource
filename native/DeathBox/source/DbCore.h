#pragma once
// 红灵尸体（DeathBox）共享版：记录格式、日志、SEH 读、网络。
// 官服链路里服务器负责保存尸体和命名武器；MOD 离线，所以这一层由我们自己做：
// 死亡记录存本机池并传到已配置的服务（deathbox 接口），开局从服务器抽一批。
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace db {

using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;

constexpr U32 kRecordVersion = 3;
constexpr std::size_t kMaxSlots = 6;      // 原版上传包最多 6 个武器槽位
constexpr std::size_t kMaxWeapons = 3;    // 随机留一半（向上取整），6 把留 3 把
constexpr std::size_t kMaxItems = 14;     // 游戏本地库每条尸体最多 14 组物品
constexpr std::size_t kMaxStore = 512;    // 本机尸体池上限，超了丢最旧的
constexpr std::size_t kSpawnLimit = 6;    // 一局最多生成几具（原版 0x140b088d0 的上限是 10）
constexpr U64 kLocalIdTag = 0xDB00000000000000ull;  // 本机分配的 id/命名武器 id 带这个前缀，和服务器 id 分开
constexpr U64 kServerIdTag = 0xDC00000000000000ull; // 服务器重发的记录 id／命名武器 id（lobby_server.DEATHBOX_ID_TAG）
constexpr U64 kIdTagMask = 0xFF00000000000000ull;
constexpr std::size_t kMaxAreas = 64;     // 一局的候选区域最多传这么多（服务器同样限 64）

// Record.flags：本机记录的上传状态。重死一次 BuildRecord 会造新记录，flags 归零，于是重新上传。
constexpr U16 kFlagUploaded = 1;
constexpr U16 kFlagRejected = 2;          // 服务器说格式不对（4xx），不再重试

// 规则：武器在死亡记录时随机留一半（向上取整，至少 1 把），道具照原版全掉；
// 「不甘」固定最低档，不随传承升级；捡来的不甘武器原版打包器本来就跳过，不会再掉；
// 一局里死多次只留最后一次。
// 布局写死、没有隐式填充：这两个结构原样写盘，也按它上传。
struct Weapon {
    U64 namedId = 0;
    U8 instance[0x1C]{};  // 武器实例前 0x1c 字节：+0 武器 id，+8/+0xc/+0x10 三个词条
    U8 flag = 0;          // 上传包槽位 +0x1c：原版来自实例 +0x1e 的 bit1
    U8 reserved[3]{};
};
static_assert(sizeof(Weapon) == 40, "Weapon layout is fixed");

struct Item {
    U32 id = 0;
    U32 count = 0;
};

// 永夜（Abyss DLL）自己发、自己记账的局内道具，不进尸体：
// 黄金种子 7500100、红色奖励标记 7500101（号来自 Abyss 源码 src/gen/nr/abyss_golden_seed.h）。
// 种子只认这一局发给自己的那颗，捡到别人的用了没反应、不消耗，也丢不掉。
// 记录时不收，旧记录和服务器下发的在生成尸体前再滤一遍。
constexpr U32 kGoodsCategoryBits = 0x40000000u;
constexpr bool RunBoundGoods(U32 id) noexcept {
    return id == (kGoodsCategoryBits | 7500100u) || id == (kGoodsCategoryBits | 7500101u);
}

struct Record {
    U64 id = 0;
    U64 createdUtc = 0;   // FILETIME/10000000 的秒
    U32 mapId = 0;        // 上传包 +8
    U32 areaId = 0;       // 上传包 +0xc
    float position[3]{};
    U32 extra = 0;        // 上传包 +4
    U32 online = 0;       // 上传包 +0x50
    U32 version = kRecordVersion;
    U8 hero = 0;          // 1..10 对应追踪者..送葬者；不甘词条 = 9990000 + hero*100
    U8 opened = 0;
    U8 weaponCount = 0;
    U8 itemCount = 0;
    wchar_t name[17]{};
    U16 flags = 0;        // kFlag*；只在本机池里有意义，上传前清零
    Weapon weapons[kMaxWeapons];
    Item items[kMaxItems];
};
static_assert(std::is_trivially_copyable_v<Record>, "Record is written to disk verbatim");
static_assert(sizeof(Record) == 320, "Record layout is fixed");

// ---- 日志 ----
void InitializeLogging(const wchar_t* directory) noexcept;
void Log(const char* format, ...) noexcept;
void FlushLogging() noexcept;
void CloseLogging() noexcept;

// ---- 存储 ----
bool AtomicWrite(const std::wstring& path, const void* bytes, std::size_t size) noexcept;
std::vector<U8> Encode(const std::vector<Record>& records) noexcept;
bool Decode(const U8* bytes, std::size_t size, std::vector<Record>& out) noexcept;
bool SaveRecords(const std::wstring& directory, const std::vector<Record>& records) noexcept;
bool LoadRecords(const std::wstring& directory, std::vector<Record>& out) noexcept;

// 池维护：同 id 覆盖，按时间裁剪到 kMaxStore。
void Merge(std::vector<Record>& pool, const Record& record) noexcept;
// 本局要生成哪些：跳过已开的，按新到旧取 limit 条；areas 非空时只取落在这些区域里的，同一区域 1 具。
std::vector<Record> Pick(const std::vector<Record>& pool, std::size_t limit, const std::vector<U32>& areas = {}) noexcept;
// 从 count 个槽位里随机留一半（向上取整）：chosen 按原顺序写下标，返回留了几个。同一 seed 结果相同。
std::size_t PickHalf(std::size_t count, U64 seed, U8 (&chosen)[kMaxWeapons]) noexcept;
U64 MakeLocalId(U64 salt) noexcept;

// ---- 数据版本与下载检查 ----
// 本机参数表的行 id（排好序）。服务器发来的尸体逐项对这几张表查，查不到的武器／道具丢掉，
// 防止别的版本或伪造的记录在本机生成不存在的东西。
struct ParamSets {
    std::vector<U32> weapons;   // EQUIP_PARAM_WEAPON_ST：实例 +0
    std::vector<U32> goods;     // EQUIP_PARAM_GOODS_ST：道具（类别 0x4）
    std::vector<U32> affixes;   // ATTACHEFFECT_PARAM_ST：实例 +8/+0xc/+0x10
    std::vector<U32> arts;      // SWORD_ARTS_PARAM_ST：实例 +4（战技）
    std::vector<U32> magic;     // MAGIC_PARAM_ST：实例 +0x14/+0x18（法杖／圣印记上的法术）
    char fingerprint[17]{};     // 武器、道具、词条三张表的 FNV-1a 64，小写 16 位十六进制
};
U64 FingerprintTables(const std::vector<U32>* const* tables, std::size_t count) noexcept;
// 服务器发来的记录：id 必须带 kServerIdTag，逐项查表，丢掉不认识的武器和道具；什么都不剩就返回 false。
bool SanitizeDownloaded(Record& record, const ParamSets& sets, U32* droppedWeapons = nullptr, U32* droppedItems = nullptr) noexcept;

// ---- 网络（DbNet.cpp，WinHTTP）----
// 环境变量 ELDENNR_LOBBY_URL 优先于 DLL 目录的 deathbox-server.txt。未配置时关闭网络。
// 内容是 off 就不联网。身份：本目录 deathbox-identity.txt（没有就随机生成 32 字节令牌）。
bool NetConfigure(const std::wstring& directory) noexcept;
bool NetEnabled() noexcept;
// POST <base>deathbox/<endpoint>，返回 HTTP 状态码；连不上返回 -1。
int NetPost(const wchar_t* endpoint, const std::string& body, std::string& response, DWORD timeoutMs) noexcept;
void NetShutdown() noexcept;
std::string Base64(const void* bytes, std::size_t size);
bool Unbase64(const char* text, std::size_t size, std::vector<U8>& out);
// draw 的回包 {"records":["<base64>",...]}：取出每条 320 字节的记录，格式不对的跳过。
bool ParseRecords(const std::string& json, std::vector<Record>& out);
std::string UploadBody(const char* fingerprint, const Record& record);
std::string DrawBody(const char* fingerprint, U32 mapId, const std::vector<U32>& areas);
// fetch：队友按房主发来的服务器 id 取记录（只为物品说明的主人名字），{"fp","ids":["dc…"]}，只放带 kServerIdTag 的。
std::string FetchBody(const char* fingerprint, const std::vector<U64>& ids);

// ---- 游戏侧 ----
bool Install(U64 imageBase) noexcept;
void Shutdown() noexcept;
bool SavePoolIfDirty() noexcept;
void NetTick() noexcept;                  // 后台线程每 250 ms 调一次：认参数表、传死亡记录
struct Stats {
    U64 hooks = 0;
    U64 deaths = 0;
    U64 spawned = 0;
    U64 served = 0;
    U64 opened = 0;
    U64 uploaded = 0;
    U64 drawn = 0;
};
Stats Snapshot() noexcept;

extern std::atomic_bool stopping;
extern wchar_t gDirectory[MAX_PATH];
extern bool gSelfTest;

// 只用 SEH 读游戏内存，不调 VirtualQuery（见项目记忆 virtualquery-per-frame-fps）。
inline bool Pointer(U64 p) noexcept { return p >= 0x10000 && p < 0x0000800000000000ull && (p & 7) == 0; }
inline bool Copy(U64 address, void* output, std::size_t size) noexcept {
    if (address < 0x10000 || !output || !size || size > 1048576 || address > 0x0000800000000000ull - size) return false;
    __try { std::memcpy(output, reinterpret_cast<const void*>(address), size); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
template <class T>
bool Read(U64 address, T& out) noexcept { return Copy(address, &out, sizeof(out)); }
template <std::size_t N>
bool Bytes(U64 address, const unsigned char (&expected)[N]) noexcept {
    unsigned char actual[N]{};
    return Copy(address, actual, N) && std::memcmp(actual, expected, N) == 0;
}

}  // namespace db
