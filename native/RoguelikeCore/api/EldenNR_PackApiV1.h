#ifndef ELDENNR_PACK_API_V1_H
#define ELDENNR_PACK_API_V1_H
#include <stdint.h>
#include <stddef.h>
/* Windows x64。用 GetProcAddress 找 NightreignRoguelikeCore.dll 的 ENR_ENTRY。
   同一版只在表尾加函数。传所需长度，先查能力位。所有结构清零后填 size。
   回调按登记顺序同步调用，返回负数或抛异常会停用整包。不要阻塞或保存借来的指针。 */
#define ENR_ENTRY "EldenNR_PackApiV1"
#define ENR_REVISION 1u
#define ENR_CARDS    0x001u
#define ENR_FRAME    0x002u
#define ENR_CHOICE   0x004u
#define ENR_HIT      0x008u
#define ENR_EFFECT   0x010u
#define ENR_REROLL   0x020u
#define ENR_QUESTS   0x040u
#define ENR_HP       0x080u
#define ENR_FONTS    0x100u
#define ENR_PEERS    0x200u
#define ENR_BULLET_TAG 0x400u /* 预留，未开放 */
#pragma pack(push,8)
enum { ENR_REPEAT=1, ENR_NEGATIVE=2, ENR_AUTO_ONLY=4, ENR_HIDE_TRAINING=8 };
typedef struct ENR_Affix {
    uint32_t size, item, effect, flag; /* 物品 8000000..9999999、拥有效果、ItemTable 出现旗标。自动获得可填旗标 0 */
    uint32_t heroes, flags, group, tier; /* 1u<<角色号，0 不限。组号 1..65535，每组最多 9 级，0 独立。品质 0..3 */
    const char *name, *info, *groupName, *level; /* UTF-8，组内按登记顺序排等级 */
    uint32_t category, sub; /* 训练场 0 能力值、1 角色、2 加护、3 其他。角色子类从 0 开始 */
    const uint32_t *also; /* 可空。身上有其中任一效果也算已持有，最多 4 个 */
    uint32_t alsoCount, reserved;
} ENR_Affix;
typedef struct ENR_Font {
    uint32_t size, bold, i18nOnly, reserved;
    const char *path; /* 相对作者 DLL 的 UTF-8 TTF 文件名。在界面加载前登记 */
} ENR_Font;

enum { ENR_INSTALLED=1, ENR_READY=2, ENR_BUSY=4, ENR_FAULTED=8,
       ENR_IN_RUN=16, ENR_HUB=32, ENR_TRAINING=64 };
typedef struct ENR_Frame {
    uint32_t size, flags, hero, map; /* 角色 1..10，未知 0。地图为当前地块 */
    uint32_t run, slot, rewardMap, freeLeft; /* rewardMap 用于发球。次数未定为 UINT32_MAX */
    uint64_t tick;
    uintptr_t image, player, data; /* 游戏映像与本机角色，只在本帧使用 */
} ENR_Frame;
typedef int32_t (__cdecl *ENR_TickFn)(void*,const ENR_Frame*);
enum { ENR_SELECTABLE=1, ENR_RENDER=2 };
typedef int32_t (__cdecl *ENR_RewriteFn)(uintptr_t manager,uintptr_t packet);
typedef struct ENR_Choice {
    uint32_t size, flags, lot, packetLot, expectedCount, reserved;
    ENR_RewriteFn rewrite; /* 可空。只在本包的帧回调里发球，packetLot = lot % 100000000 */
} ENR_Choice;
typedef struct ENR_Receipt {
    uint32_t size, completed, created, rejected, rendered, reserved;
    uintptr_t root, manager;
} ENR_Receipt;
enum { ENR_BEFORE=1, ENR_AFTER=2 };
typedef struct ENR_Event {
    uint32_t size, phase, completed, effect;
    uintptr_t target, attacker, hit; /* 结算时 target 为伤害模块，挂效果时为接收者 */
    uint32_t a4, a5, a6, option;
} ENR_Event;
/* token 每次从 0 开始，同一包的前后回调共用。完成标记只在后回调有效。 */
typedef int32_t (__cdecl *ENR_EventFn)(void*,const ENR_Event*,uint64_t* token);

enum { ENR_OPEN=1, ENR_CHECK=2, ENR_PLAN=3, ENR_COMMIT=4, ENR_SPEND=5 };
typedef struct ENR_Orb {
    uint32_t size, phase, dialog, run;
    uint32_t lot, count, freeLeft, paid;
    uint64_t source;
    uintptr_t menu, nodes[3];
    uint32_t ids[3], items[3], next[3], seed; /* 物品号不带类别。非能力格看 mask */
    uint32_t mask, standard, price, left;
} ENR_Orb;
enum { ENR_PASS=0, ENR_TAKE=1, ENR_DENY=2 };
typedef struct ENR_Rule {
    uint32_t size, left, price, ownBudget; /* 先免费后付费，卢恩由 Core 扣。自管次数填 1 */
    uint32_t replace, next[3]; /* 自选填 replace=1 和每格物品号。只能换成本包词条 */
} ENR_Rule;
/* OPEN 通知。CHECK 第一个 TAKE 的包接管，DENY 禁刷。PLAN 选卡，COMMIT 复核。
   自管次数在 SPEND 落盘。后三步成功都返回 TAKE。失败回滚物品与卢恩。 */
typedef int32_t (__cdecl *ENR_RollFn)(void*,const ENR_Orb*,ENR_Rule*);
typedef struct ENR_Group {
    uint32_t size, count, lot, localLot;
    uintptr_t nodes[3];
    uint64_t source;
} ENR_Group;

enum { ENR_TAG_COST=1, ENR_LEVEL=2, ENR_CLOCK=4, ENR_STAGED=8, ENR_COMPACT=16, ENR_BANK=32 };
typedef struct ENR_Tier {
    uint32_t size, goal, look, plain, dropped; /* 0 道具、1 蓝、2 紫、3 金、4 强化 */
    char reward[160], brief[96];
} ENR_Tier;
typedef struct ENR_Quest {
    uint32_t size, id, flags, count, done, tiers, fails, lost, paid;
    char name[96], measure[96], rule[384], cost[192], tag[128], state[128], hint[192];
    ENR_Tier tier[32];
} ENR_Quest;
/* 按已登记的任务号逐行查询。填好返回 1，隐藏返回 0。所有文本用以零结尾的 UTF-8。 */
typedef int32_t (__cdecl *ENR_QuestFn)(void*,uint32_t,ENR_Quest*);
typedef struct ENR_Enemy {
    uint32_t size, group, laterDay, total, push, strength;
    float hpRate;
    uint32_t abyss; /* 1 深渊，0 永夜 */
} ENR_Enemy;
/* 在原有生命倍率上依次乘。保持原值填 1。 */
typedef int32_t (__cdecl *ENR_HpFn)(void*,const ENR_Enemy*,double* factor);

typedef struct ENR_Pack {
    uint32_t size, revision;
    const char *key; /* 全局唯一，最多 63 字节，英数字及 ._- */
    uint64_t content; /* 非零，联机内容变动时更新 */
    void *module, *user; /* 本 DLL 的 HMODULE 和回调上下文，成功后模块常驻 */
    const ENR_Affix *cards;
    uint32_t cardCount, cardStride;
    const ENR_Font *fonts;
    uint32_t fontCount, fontStride;
    const uint32_t *questIds;
    uint32_t questCount, reserved;
    ENR_TickFn tick;
    ENR_EventFn hit, effect;
    ENR_RollFn reroll;
    ENR_QuestFn quest;
    ENR_HpFn hp;
} ENR_Pack;

typedef struct ENR_Api {
    uint32_t size, revision;
    uint64_t capabilities;
    uint32_t (__cdecl *registerPack)(const ENR_Pack*); /* 复制整包，失败返回 0，成功返回包号 */
    uint32_t (__cdecl *hero)(void); /* 最近一帧 */
    uint32_t (__cdecl *createChoice)(uint32_t pack,const ENR_Choice*,ENR_Receipt*);
    const void *hostReserved;
    uint32_t (__cdecl *readGroup)(uintptr_t manager,uintptr_t record,ENR_Group*); /* 帧回调内校验本机奖励 */
    uint32_t (__cdecl *localLot)(uint32_t lot);
    uint32_t (__cdecl *enabled)(uint32_t pack);
} ENR_Api;
typedef const ENR_Api* (__cdecl *ENR_Open)(uint32_t size,uint32_t revision);
#define ENR_THROUGH(field) ((uint32_t)(offsetof(ENR_Api,field)+sizeof(((ENR_Api*)0)->field)))
#pragma pack(pop)

#ifdef __cplusplus
#define ENR_ASSERT(x) static_assert((x),#x)
#else
#define ENR_ASSERT(x) _Static_assert((x),#x)
#endif
ENR_ASSERT(sizeof(void*)==8);
/* 已发布的长度。旧 DLL 会一直按这些长度传，加字段只能放末尾，Core 收短的、缺的补 0。 */
#define ENR_LAYOUT(T,N,F,O) ENR_ASSERT(offsetof(T,size)==0 && sizeof(T)==N && offsetof(T,F)==O)
ENR_LAYOUT(ENR_Affix,88,also,72);
ENR_LAYOUT(ENR_Font,24,path,16);
ENR_LAYOUT(ENR_Frame,64,image,40);
ENR_LAYOUT(ENR_Choice,32,rewrite,24);
ENR_LAYOUT(ENR_Receipt,40,root,24);
ENR_LAYOUT(ENR_Event,56,target,16);
ENR_LAYOUT(ENR_Orb,128,mask,112);
ENR_LAYOUT(ENR_Rule,32,next,20);
ENR_LAYOUT(ENR_Group,48,source,40);
ENR_LAYOUT(ENR_Tier,276,reward,20);
ENR_LAYOUT(ENR_Quest,10084,tier,1252);
ENR_LAYOUT(ENR_Enemy,32,hpRate,24);
ENR_LAYOUT(ENR_Pack,136,tick,88);
ENR_LAYOUT(ENR_Api,72,registerPack,16);
ENR_ASSERT(offsetof(ENR_Api,hero)==24 && offsetof(ENR_Api,createChoice)==32 && offsetof(ENR_Api,hostReserved)==40);
ENR_ASSERT(offsetof(ENR_Api,readGroup)==48 && offsetof(ENR_Api,localLot)==56 && offsetof(ENR_Api,enabled)==64);
#undef ENR_LAYOUT
#undef ENR_ASSERT
#endif
