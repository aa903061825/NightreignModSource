"""Reproducible, bounded port of the authorized author's DLL shell to phase 1.
Preserves the graphics/HDR/probe/hook bodies; never edits the read-only author input.
"""
from pathlib import Path
import argparse,hashlib,json,re
import cpp_edit

def digest(b):return hashlib.sha256(b).hexdigest()
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--work',type=Path,required=True);p.add_argument('--author',type=Path,required=True);a=p.parse_args()
 root=Path(__file__).resolve().parents[1];author=a.author/'src/dll_main.cpp'
 s=author.read_text(encoding='utf-8-sig');original=s;preserved={}
 for name in ['static bool CreateTargets','static void WaitGpu','static void InstallGraphicsHooks','static void InstallInputHooks','static void InstallFactoryHook','static HRESULT STDMETHODCALLTYPE hkPresent','static HRESULT STDMETHODCALLTYPE hkPresent1','static HRESULT STDMETHODCALLTYPE hkResizeBuffers','static HRESULT STDMETHODCALLTYPE hkResizeBuffers1','static void STDMETHODCALLTYPE hkExec']:
  preserved[name]=digest(cpp_edit.get(s,name).encode())
 s=s.replace('#include "abyss_layout.h"','#include "abyss_tuning.h"\n#include "abyss_session.h"\n#include "nr_readonly.h"\n#include <filesystem>\n#include <cerrno>\n#include <cwchar>')
 s=s.replace('#include "sprite_swap.h"\n','')
 s=s.replace('static UINT gHotkey = VK_F7;','static bool gTestDebug=false,gDebugVisible=false,gForceSecondDay=false,gClient=false;\nstatic std::atomic<int> gWheelDelta{0};\nstatic std::atomic<ULONGLONG> gRawWheelAt{0};\nstatic std::wstring gProgressIni;\nstatic bool LocalAuthority();')
 s=re.sub(r'^static WORD gPadCombo[^\n]*\n','',s,flags=re.M)
 s=re.sub(r'^static std::atomic<bool> gToggleReq[^\n]*\n','',s,flags=re.M)
 s=re.sub(r'^static std::atomic<uint32_t> gCommitOaths[^\n]*','static abyss::Layers gCommitLayers{};',s,flags=re.M)
 s=re.sub(r'^static std::atomic<int> gCommitMode[^\n]*\n','',s,flags=re.M)
 s=re.sub(r'^static uint32_t gArmedOaths[^\n]*','static abyss::Layers gArmedLayers{};',s,flags=re.M)
 s=re.sub(r'^static int gArmedMode[^\n]*\n','',s,flags=re.M)
 # Remove old two-mode rank, chain choice and sprite replacement machinery as one bounded region.
 start=s.index('static FlagReader gFlags;');end=s.index('static DWORD WINAPI FlagThread(',start)
 s=s[:start]+'#include "abyss_runtime.inc"\n\n'+s[end:]
 for line in list(re.finditer(r'^static [^\n]*(?:InstallHeroSelectWatch|InstallHeroWatch|InstallWorldWatch|HeroSelectShown|HeroShown|WorldShown)\([^\n]*\{',s,re.M))[::-1]:
  name=line.group(0).split('(')[0];a0,b0=cpp_edit.span(s,name);s=s[:a0]+s[b0:]
 renderer=cpp_edit.get(s,'static bool InitRenderer').replace('uiFormat, gDir, gIni','uiFormat, gDir, gProgressIni')
 a0=renderer.index('    gCore.ui.onCommit =');b0=renderer.index('    gOrigWndProc =',a0)
 renderer=renderer[:a0]+'''    gCore.ui.onCommit = [](const abyss::Layers& layers) {
        if(gClient||!LocalAuthority()||!abyss::ValidLayers(layers)){Log("commit rejected: authority/layers unavailable");return;}
        gCommitLayers=layers;gCommitted=true;
        if(gSortieVisible)gAutoStartReq=true;
        if(gLocateKick)SetEvent(gLocateKick);
        Log("layers committed: Lv=%d",abyss::DifficultyLevel(layers));
    };
'''+renderer[b0:]
 renderer=re.sub(r'^.*GetEnvironmentVariableW\(L"ABYSS_WALK_OPEN"[^\n]*\n','',renderer,flags=re.M)
 s=cpp_edit.replace(s,'static bool InitRenderer',renderer)
 poll='''static void PollInput(UiInput& in) {
    static bool previous[256]{};static POINT previousMouse{-1,-1};
    const bool foreground=GetForegroundWindow()==gHwnd;
    auto held=[&](int vk){return foreground&&(GetAsyncKeyState(vk)&0x8000)!=0;};
    auto edge=[&](int vk){const bool down=foreground&&(GetAsyncKeyState(vk)&0x8001)!=0;const bool changed=down&&!previous[vk];previous[vk]=down;return changed;};
    const bool debug=edge(VK_F8);
    if(gTestDebug&&debug){if(held(VK_CONTROL)){gForceSecondDay=true;gDebugVisible=true;}else gDebugVisible=!gDebugVisible;}
    const bool up=edge(VK_UP)|edge('W'),down=edge(VK_DOWN)|edge('S');
    const bool left=edge(VK_LEFT)|edge('A'),right=edge(VK_RIGHT)|edge('D');
    const bool confirm=edge(VK_RETURN)|edge(VK_SPACE)|edge('E'),back=edge(VK_ESCAPE)|edge('Q')|edge(VK_BACK);
    const bool commit=edge('F'),reset=edge('R'),click=edge(VK_LBUTTON);
    static int wheelRemainder=0;
    if(gUiVisible||gSortieVisible){
        in.up=up;in.down=down;in.left=left;in.right=right;in.confirm=confirm;in.back=back;in.commit=commit;in.reset=reset;
        in.leftHeld=held(VK_LEFT)||held('A');in.rightHeld=held(VK_RIGHT)||held('D');in.shift=held(VK_SHIFT);
        wheelRemainder+=gWheelDelta.exchange(0);in.wheel=wheelRemainder/WHEEL_DELTA;wheelRemainder%=WHEEL_DELTA;
        POINT p{};RECT rc{};
        if(foreground&&GetCursorPos(&p)&&ScreenToClient(gHwnd,&p)&&GetClientRect(gHwnd,&rc)&&rc.right>0&&rc.bottom>0){
            in.mouse={p.x*float(gBbW)/rc.right,p.y*float(gBbH)/rc.bottom};in.mouseMoved=previousMouse.x>=0&&(p.x!=previousMouse.x||p.y!=previousMouse.y);in.click=click;previousMouse=p;
        }
    }else{previousMouse={-1,-1};gWheelDelta=0;wheelRemainder=0;}
    static WORD prior=0;XINPUT_STATE state{};
    if(!foreground||!oXGetState||oXGetState(0,&state)!=ERROR_SUCCESS){prior=0;return;}
    WORD now=state.Gamepad.wButtons;
    if(state.Gamepad.sThumbLY>16000)now|=XINPUT_GAMEPAD_DPAD_UP;if(state.Gamepad.sThumbLY< -16000)now|=XINPUT_GAMEPAD_DPAD_DOWN;
    if(state.Gamepad.sThumbLX< -16000)now|=XINPUT_GAMEPAD_DPAD_LEFT;if(state.Gamepad.sThumbLX>16000)now|=XINPUT_GAMEPAD_DPAD_RIGHT;
    auto pressed=[&](WORD bit){return (now&bit)&&!(prior&bit);};
    if(gUiVisible||gSortieVisible){
        in.up|=pressed(XINPUT_GAMEPAD_DPAD_UP);in.down|=pressed(XINPUT_GAMEPAD_DPAD_DOWN);in.left|=pressed(XINPUT_GAMEPAD_DPAD_LEFT);in.right|=pressed(XINPUT_GAMEPAD_DPAD_RIGHT);
        in.leftHeld|=(now&XINPUT_GAMEPAD_DPAD_LEFT)!=0;in.rightHeld|=(now&XINPUT_GAMEPAD_DPAD_RIGHT)!=0;
        in.confirm|=pressed(XINPUT_GAMEPAD_A);in.back|=pressed(XINPUT_GAMEPAD_B);in.reset|=pressed(XINPUT_GAMEPAD_Y);in.commit|=pressed(XINPUT_GAMEPAD_START);
        in.coarseLeft|=pressed(XINPUT_GAMEPAD_LEFT_SHOULDER);in.coarseRight|=pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER);
        if(now!=prior&&now)in.padActive=true;
    }
    prior=now;
}'''
 s=cpp_edit.replace(s,'static void PollInput',poll)
 wnd=cpp_edit.get(s,'static LRESULT CALLBACK hkWndProc')
 at=wnd.index('    if (InputBlocked())')
 wnd=wnd[:at]+'''    if(gUiVisible&&msg==WM_INPUT){
        RAWINPUT input{};UINT bytes=sizeof input;
        if(GetRawInputData(reinterpret_cast<HRAWINPUT>(lp),RID_INPUT,&input,&bytes,sizeof(RAWINPUTHEADER))!=UINT(-1)&&input.header.dwType==RIM_TYPEMOUSE&&(input.data.mouse.usButtonFlags&RI_MOUSE_WHEEL)){
            gWheelDelta.fetch_add(static_cast<SHORT>(input.data.mouse.usButtonData));gRawWheelAt=GetTickCount64();
        }
    }else if(gUiVisible&&msg==WM_MOUSEWHEEL&&GetTickCount64()-gRawWheelAt.load()>100){gWheelDelta.fetch_add(GET_WHEEL_DELTA_WPARAM(wp));}
'''+wnd[at:]
 s=cpp_edit.replace(s,'static LRESULT CALLBACK hkWndProc',wnd)
 arming='''static void UpdateArming(const SortieState& st) {
    static bool wasList=false,attempted=false;
    if(st.visible&&!wasList){
        if(gRun.active)RunSettle(false);
        RestoreAbyss("expedition list reopened",!gClient);attempted=false;gAutoStartReq=false;
    }
    if(st.visible&&!gClient){
        if(!st.nighterReady||!st.deepNightConfirmed){
            if(gPatcher.Applied()||gCommitted)RestoreAbyss("native DeepNight target not confirmed");
            gCommitted=false;gAutoStartReq=false;attempted=false;
        }else if(gCommitted){
            if(st.nativeSel!=st.nativeCount-1&&gAuto.phase==0){RestoreAbyss("another native target selected");attempted=false;}
            else if(!attempted&&gPatcher.Located()&&LocalAuthority()){
                gArmedLayers=gCommitLayers;gRuntimeLayers=gArmedLayers;
                const bool applied=gPatcher.Apply(gArmedLayers,false);
                const bool published=applied&&gFlags.SetLocal(true,gArmedLayers);
                attempted=true;gArmingFailed=!published;gAppliedLater=false;
                if(!published){gPatcher.Restore();Log("arming refused: parameter or local-packet guard");}
                else Log("armed day1: %s",gPatcher.Report().c_str());
            }
        }
    }
    if(wasList&&!st.visible&&gPatcher.Applied()&&!gRun.active&&!gClient)RunBegin();
    wasList=st.visible;
}'''
 s=cpp_edit.replace(s,'static void UpdateArming',arming)
 sortie=cpp_edit.get(s,'static SortieState ReadSortie')
 # Type identity has not yet been established for the current executable; do not guess from row count.
 at=sortie.rfind('    return st;');assert at>=0
 sortie=sortie[:at]+'''    st.nighterReady=GetModuleHandleW(L"nighter.dll")!=nullptr;
    // BLOCKED: existing evidence identifies the dialog and cursor/count only,
    // not the last row's native target identity. Fail closed until a readback
    // contract establishes that this row is actually DeepNight. No INI override.
    st.deepNightConfirmed=false;
'''+sortie[at:]
 s=cpp_edit.replace(s,'static SortieState ReadSortie',sortie)
 auto=cpp_edit.get(s,'static bool AutoStartStep')
 at=auto.index('{')+1
 auto=auto[:at]+'''
    if(gAutoStartReq.load()&&(!st.nighterReady||!st.deepNightConfirmed||gClient)){gAutoStartReq=false;AutoAbort("native target/authority guard");return false;}
'''+auto[at:]
 s=cpp_edit.replace(s,'static bool AutoStartStep',auto)
 present=cpp_edit.get(s,'static void OnPresent');gpu=present.index('    gFrameStage = 10;')
 start='''static void OnPresent(IDXGISwapChain3* sc) {
    FrameScope frame;std::lock_guard<std::recursive_mutex> lock(gRenderMx);gFrameStage=1;
    if(!gQueue&&!tLastDirect)return;if(gCoreFailed)return;
    if(!gCore.ready&&!InitRenderer(sc)){gCoreFailed=true;return;}
    if(gFrames.empty()&&!CreateTargets(sc)){Log("CreateTargets after resize failed");gCoreFailed=true;return;}
    gFrameStage=2;UiInput in{};PollInput(in);
    gFrameStage=3;++gFrameNo;SortieState sortie=ReadSortie();
    gFrameStage=4;const bool autoRunning=AutoStartStep(sortie);if(autoRunning){UiInput quiet{};quiet.mouse=in.mouse;in=quiet;}
    gFrameStage=5;RunPoll(false);gFrameStage=6;
    const bool ratePage=RatePageShown();
    const bool ended=(ResultScreenSeen()&&(gRun.win||gRun.defeat))||(ratePage&&gRun.active&&gRun.confirmed);
    if(ended)RunSettle(true);
    // Gameplay fields remain until the post-reward progress page or hub/list return.
    if(gAwaitRestore&&ratePage)RestoreAbyss("post-reward progress page",!gClient);
    gFrameStage=7;UpdateArming(sortie);gFrameStage=9;
    gCore.ui.points[0]=gPoints[0];gCore.ui.walker[0]=gWalker[0];gCore.ui.client=gClient;gCore.ui.murkConnected=false;
    gCore.ui.baseline=gPatcher.Baseline();if(gClient)gCore.ui.layers=gRuntimeLayers;
    if(gBannerPending&&sortie.visible){gBannerPending=false;gCore.ui.ShowResult(gBanner);}
    sortie.effectsReady=gPatcher.Located()&&LocalAuthority();sortie.effectsArmed=gPatcher.Applied();sortie.effectsFailed=gArmingFailed;sortie.depart=AutoDepartState();
    if(sortie.visible!=gSortieVisible)Log("expedition list %s rows=%d sel=%d native-target=%s",sortie.visible?"shown":"hidden",sortie.nativeCount,sortie.nativeSel,sortie.deepNightConfirmed?"DeepNight":"unconfirmed");
    gSortieVisible=sortie.visible;const bool wasBlocking=gUiVisible||gSortieFocused;
    HudState hud{};hud.rankPage=ratePage&&gLastRunAbyss;hud.client=gClient;hud.layers=gRuntimeLayers;
    hud.gameplay=gRun.active&&gPatcher.Applied()&&!sortie.visible&&!gCore.ui.Visible();hud.show=hud.gameplay||gDebugVisible;hud.debug=gDebugVisible;
    if(gDebugVisible)hud.debugText=DebugText(sortie);
    const bool drew=gCore.BuildFrame(in,gCore.ui.Visible(),{float(gBbW),float(gBbH)},&sortie,&hud);
    gUiVisible=gCore.ui.Visible();gSortieFocused=gCore.ui.SortieFocused();
    if(wasBlocking&&!gUiVisible&&!gSortieFocused)gBlockUntil=GetTickCount64()+300;
    if(!drew)return;
'''
 s=cpp_edit.replace(s,'static void OnPresent',start+present[gpu:])
 config='''static void LoadConfig() {
    gHdrSetting=GetPrivateProfileIntW(L"Display",L"hdr",-1,gIni.c_str());
    gUiNits=float(GetPrivateProfileIntW(L"Display",L"ui_nits",200,gIni.c_str()));
    gTestDebug=GetPrivateProfileIntW(L"Debug",L"test_debug",0,gIni.c_str())!=0;
    gDebugVisible=gTestDebug&&GetPrivateProfileIntW(L"Debug",L"show_on_start",0,gIni.c_str())!=0;
}'''
 s=cpp_edit.replace(s,'static void LoadConfig',config)
 init=cpp_edit.get(s,'static DWORD WINAPI InitThread')
 init=init.replace('abyss_walk.ini','EldenNR-Abyss.ini').replace('abyss_walk.log','EldenNR-Abyss.log')
 init=re.sub(r'^.*(?:InstallHeroSelectWatch|InstallHeroWatch|InstallWorldWatch|CreateThread\([^\n]*(?:IconSwapThread|SpriteProbeThread))[^\n]*\n','',init,flags=re.M)
 init=re.sub(r'^.*gHotkey[^\n]*\n','',init,flags=re.M)
 s=cpp_edit.replace(s,'static DWORD WINAPI InitThread',init)
 s=s.replace('abyss_walk.dll','EldenNR-Abyss.dll').replace('ABYSS_WALK_','ELDENNR_ABYSS_')
 # No hidden F7/pad hotkey entrance; the only public entry remains the guarded author sortie row.
 s=re.sub(r'^//   open/close:[^\n]*','//   native sortie entry only; F8 test diagnostics, Ctrl+F8 test day2 transition.',s,flags=re.M)
 for token in ['gCommitOaths','gCommitMode','gArmedOaths','gArmedMode','gHotkey','gPadCombo','gToggleReq','kModeAscetic','DepthIconSwap','SpriteProbeThread','IconSwapThread','RestoreGameplay','RewardsHeld','chainRule']:
  if token in s:raise ValueError('Old integration residue: '+token)
 after={name:digest(cpp_edit.get(s,name).encode()) for name in preserved};assert after==preserved,'Preserved renderer/hook body changed'
 output=root/'src/dll_main.cpp';output.write_text(s,encoding='utf-8')
 report={'authorSource':str(author),'authorSourceSha256':digest(author.read_bytes()),'outputSha256':digest(s.encode()),'preservedFunctionHashes':preserved,'nativeEntryIdentity':'BLOCKED_FAIL_CLOSED','murk':'NOT_CONNECTED','gameLaunched':False,'changedLines':len(s.splitlines())}
 (a.work/'dll-port-provenance.json').write_text(json.dumps(report,indent=2),encoding='utf-8');print('DLL_PORT_WRITTEN',len(s),'nativeTargetIdentity=BLOCKED_FAIL_CLOSED')
if __name__=='__main__':main()
