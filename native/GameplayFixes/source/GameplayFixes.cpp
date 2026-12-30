#include "ModuleHost.h"
#include "HookOwnership.h"
#include "AsyncFiles.h"
#include "../modules/teamrole/TeamRoleDraw.h"
#include "../modules/aspectguard/AspectGuard.h"
#include <cwchar>
#include <iterator>
BOOL WINAPI FixEntry_ailment(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_demon(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_mindbridge(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_recall(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_entity(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_weapon(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_effects(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_homing(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_charactericons(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_behavior(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_parry(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_arrowoffset(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_dodge(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_weaponpopup(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_castguard(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_accumdecay(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_ancientstone(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_instantdodge(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_jamaisvu(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_scholarlink(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_downedthrow(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_hudbar(HINSTANCE,DWORD,LPVOID);
BOOL WINAPI FixEntry_heroenchant(HINSTANCE,DWORD,LPVOID);
namespace {
using Entry=BOOL(WINAPI*)(HINSTANCE,DWORD,LPVOID);
struct Module {unsigned owner;const wchar_t* key;Entry entry;};
constexpr Module modules[]={
    {gameplay_hooks::Entity,L"entity",FixEntry_entity},
    {gameplay_hooks::Ailment,L"ailment",FixEntry_ailment},
    {gameplay_hooks::Demon,L"demon",FixEntry_demon},
    {gameplay_hooks::MindBridge,L"mindbridge",FixEntry_mindbridge},
    {gameplay_hooks::Recall,L"recall",FixEntry_recall},
    {gameplay_hooks::Weapon,L"weapon",FixEntry_weapon},
    {gameplay_hooks::Effects,L"effects",FixEntry_effects},
    {gameplay_hooks::Homing,L"homing",FixEntry_homing},
    {gameplay_hooks::CharacterIcons,L"charactericons",FixEntry_charactericons},
    {gameplay_hooks::Behavior,L"behavior",FixEntry_behavior},
    {gameplay_hooks::Parry,L"parry",FixEntry_parry},
    {gameplay_hooks::ArrowOffset,L"arrowoffset",FixEntry_arrowoffset},
    {gameplay_hooks::Dodge,L"dodge",FixEntry_dodge},
    {gameplay_hooks::WeaponPopup,L"weaponpopup",FixEntry_weaponpopup},
    {gameplay_hooks::CastGuard,L"castguard",FixEntry_castguard},
    {gameplay_hooks::TeamRoleDraw,L"teamrole",team_role_draw::Entry},
    {gameplay_hooks::AccumDecay,L"accumdecay",FixEntry_accumdecay},
    {gameplay_hooks::AspectGuard,L"aspectguard",aspect_guard::Entry},
    {gameplay_hooks::AncientStone,L"ancientstone",FixEntry_ancientstone},
    {gameplay_hooks::InstantDodge,L"instantdodge",FixEntry_instantdodge},
    {gameplay_hooks::JamaisVu,L"jamaisvu",FixEntry_jamaisvu},
    {gameplay_hooks::ScholarLink,L"scholarlink",FixEntry_scholarlink},
    {gameplay_hooks::DownedThrow,L"downedthrow",FixEntry_downedthrow},
    {gameplay_hooks::HudBar,L"hudbar",FixEntry_hudbar},
    {gameplay_hooks::HeroEnchant,L"heroenchant",FixEntry_heroenchant}
};
static_assert(std::size(modules)==gameplay_hooks::ModuleCount);
// PROCESS_ATTACH is serialized by the loader. Keep the long-path scratch buffer
// out of DllMain stack frames: tiny game threads receive THREAD_ATTACH too.
wchar_t iniPath[32768]{};
bool attached[gameplay_hooks::ModuleCount]{};
BOOL Invoke(const Module& module,HINSTANCE instance,DWORD reason,LPVOID reserved) noexcept {
    BOOL result=FALSE;
    __try {result=module.entry(instance,reason,reserved);}
    __except(EXCEPTION_EXECUTE_HANDLER){gameplay_host::Log(module.owner,"ENTRY_EXCEPTION_ISOLATED",GetExceptionCode());return FALSE;}
    gameplay_host::Log(module.owner,reason==DLL_PROCESS_ATTACH?"ENTRY_ATTACH_RESULT":"ENTRY_DETACH_RESULT",static_cast<DWORD>(result));
    return result;
}
}
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID reserved) {
    if(reason==DLL_PROCESS_ATTACH){
        gameplay_host::Initialize(instance);
        HMODULE pinned{};
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&DllMain),&pinned)){
            gameplay_host::Log(gameplay_hooks::ModuleCount,"PIN_FAILED",GetLastError());return FALSE;
        }
        gameplay_host::Log(gameplay_hooks::ModuleCount,"ATTACH_PINNED|module_count=23|entity_first=1");
        auto& ini=iniPath;const DWORD n=GetModuleFileNameW(instance,ini,static_cast<DWORD>(std::size(ini)));
        wchar_t* slash=n&&n<std::size(ini)?wcsrchr(ini,L'\\'):nullptr;
        const bool havePath=slash&&wcscpy_s(slash+1,std::size(ini)-static_cast<size_t>(slash+1-ini),L"NightreignGameplayFixes.ini")==0;
        for(const auto& module:modules){
            const bool enabled=!havePath||GetPrivateProfileIntW(L"modules",module.key,1,ini)!=0;
            if(!enabled){gameplay_host::Log(module.owner,"DISABLED_BY_OPTIONAL_INI");continue;}
            gameplay_host::Log(module.owner,"ENTRY_ATTACH_BEGIN");
            attached[module.owner]=Invoke(module,instance,reason,reserved)!=FALSE;
        }
        // A rejected module never prevents unrelated modules from loading.
        gameplay_host::Log(gameplay_hooks::ModuleCount,"ATTACH_COMPLETE|module_count=23");
    }else if(reason==DLL_PROCESS_DETACH){
        async_files::Finish();
        for(const auto& module:modules){
            if(attached[module.owner]&&(module.owner==gameplay_hooks::MindBridge||module.owner==gameplay_hooks::Entity))
                (void)Invoke(module,instance,reason,reserved);
        }
    }
    return TRUE;
}
