/* Windows x64。DllMain 里只开线程，等 Core 加载好再登记。
   编号只作演示，换成自己的物品、效果和旗标。它们要先写进内容包的参数表。 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "EldenNR_PackApiV1.h"
static HMODULE self;
static volatile LONG frames, hits;
static int32_t __cdecl Frame(void* user,const ENR_Frame* f){
    (void)user;
    if(f->flags&ENR_READY)InterlockedIncrement(&frames);
    return 0;
}
static int32_t __cdecl Hit(void* user,const ENR_Event* e,uint64_t* token){
    (void)user;
    if(e->phase==ENR_BEFORE)*token=e->attacker;
    if(e->phase==ENR_AFTER&&e->completed&&*token)InterlockedIncrement(&hits);
    return 0;
}
static uint32_t __cdecl ExampleStart(void){
    HMODULE core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
    if(!core)return 0;
    ENR_Open open=(ENR_Open)(uintptr_t)GetProcAddress(core,ENR_ENTRY);
    const ENR_Api* api=open?open(ENR_THROUGH(registerPack),1):NULL;
    const uint64_t need=ENR_CARDS|ENR_FRAME|ENR_HIT;
    if(!api||(api->capabilities&need)!=need)return 0;
    ENR_Affix card={0};
    card.size=sizeof card;card.item=8998809;card.effect=8998809;card.flag=19549001;
    card.name="示例";card.info="示例词条";card.category=3;
    ENR_Pack d={0};d.size=sizeof d;d.revision=1;d.key="demo.one";d.content=1;d.module=self;
    d.cards=&card;d.cardCount=1;d.cardStride=sizeof card;d.tick=Frame;d.hit=Hit;
    return api->registerPack(&d);
}
static DWORD WINAPI Start(LPVOID unused){
    (void)unused;
    for(int i=0;i<600&&!GetModuleHandleW(L"NightreignRoguelikeCore.dll");++i)Sleep(100);
    ExampleStart();
    return 0;
}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID reserved){
    (void)reserved;
    if(reason==DLL_PROCESS_ATTACH){
        self=module;
        DisableThreadLibraryCalls(module);
        HANDLE t=CreateThread(NULL,0,Start,NULL,0,NULL);
        if(t)CloseHandle(t);
    }
    return TRUE;
}
