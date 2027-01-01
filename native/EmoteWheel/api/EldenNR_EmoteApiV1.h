#ifndef ELDENNR_EMOTE_API_V1_H
#define ELDENNR_EMOTE_API_V1_H
#include <stdint.h>
#include <stddef.h>
/* Windows x64。让自己的 MOD 替玩家发一张图片表情，队友没装这个 MOD 也看得到。
   用 GetProcAddress 找 NightreignEmoteWheel.dll 的 ENR_EMOTE_ENTRY。
   同一版只在表尾加函数，旧 DLL 不用重新编译。函数在哪个线程都能调，不会等文件或网络。 */
#define ENR_EMOTE_ENTRY "EldenNR_EmoteApiV1"
#define ENR_EMOTE_REVISION 1u
enum {
    ENR_EMOTE_QUEUED=1,      /* 马上发出 */
    ENR_EMOTE_OFF=0,         /* 玩家关掉了 MOD 自动表情 */
    ENR_EMOTE_INVALID=-1,    /* 编号不对 */
    ENR_EMOTE_TOO_OFTEN=-2,  /* 所有 MOD 合计 10 秒 2 次、一分钟 5 次 */
    ENR_EMOTE_NO_IMAGE=-3,   /* 还没读好（刚登记后 1 秒内），或者图片坏了 */
    ENR_EMOTE_MUTED=-4       /* 玩家正被禁言 */
};
#pragma pack(push,8)
typedef struct ENR_EmoteApi {
    uint32_t size, revision;
    /* module 是本 DLL 的 HMODULE。name 是 MOD 名，UTF-8，超过 32 字节会截断，举报记录里会写明是它发的。
       成功返回编号，重复调用返回同一个，失败返回 0。 */
    uint32_t (__cdecl *open)(void* module,const char* name);
    /* file 是相对本 DLL 的 UTF-8 路径，gif、png 或 jpg，不超过 4 MB。成功返回图片编号，失败返回 0。
       每个 MOD 最多 32 张，全部 MOD 合计 64 张。 */
    uint32_t (__cdecl *image)(uint32_t mod,const char* file);
    int32_t (__cdecl *send)(uint32_t mod,uint32_t image); /* 返回上面的 ENR_EMOTE_ */
} ENR_EmoteApi;
#pragma pack(pop)
/* size 填 ENR_EMOTE_THROUGH(要用的最后一个函数)。没有这么多函数时返回空。 */
typedef const ENR_EmoteApi* (__cdecl *ENR_EmoteOpen)(uint32_t size,uint32_t revision);
#define ENR_EMOTE_THROUGH(field) ((uint32_t)(offsetof(ENR_EmoteApi,field)+sizeof(((ENR_EmoteApi*)0)->field)))
#ifdef __cplusplus
static_assert(sizeof(ENR_EmoteApi)==32 && offsetof(ENR_EmoteApi,open)==8 && offsetof(ENR_EmoteApi,send)==24,"ENR_EmoteApi");
#else
_Static_assert(sizeof(ENR_EmoteApi)==32 && offsetof(ENR_EmoteApi,open)==8 && offsetof(ENR_EmoteApi,send)==24,"ENR_EmoteApi");
#endif
#endif
