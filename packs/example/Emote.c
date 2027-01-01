/* 按 F8 发一张表情。图片放在本 DLL 旁边的 emotes 文件夹里。
   编译：cl /std:c11 /utf-8 /LD /I ..\..\native\EmoteWheel\api Emote.c user32.lib */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "EldenNR_EmoteApiV1.h"
static HMODULE self;
static DWORD WINAPI Start(LPVOID unused){
    (void)unused;
    HMODULE wheel=NULL;
    for(int i=0;i<600&&!(wheel=GetModuleHandleW(L"NightreignEmoteWheel.dll"));++i)Sleep(100);
    ENR_EmoteOpen entry=wheel?(ENR_EmoteOpen)(uintptr_t)GetProcAddress(wheel,ENR_EMOTE_ENTRY):NULL;
    const ENR_EmoteApi* api=entry?entry(ENR_EMOTE_THROUGH(send),ENR_EMOTE_REVISION):NULL;
    if(!api)return 0;
    uint32_t mod=api->open(self,"示例表情"),cheer=api->image(mod,"emotes/cheer.gif");
    if(!cheer)return 0;
    for(int was=0;;Sleep(16)){
        DWORD owner=0;GetWindowThreadProcessId(GetForegroundWindow(),&owner);
        int down=owner==GetCurrentProcessId()&&(GetAsyncKeyState(VK_F8)&0x8000)!=0;
        if(down&&!was)api->send(mod,cheer);
        was=down;
    }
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
