// The actual WndProc -> PollInput -> UI Frame -> production commit boundary.
// Windows is substituted above; no HWND, game process or OS input is created.
static DWORD WINAPI InputPad(DWORD,XINPUT_STATE* state){*state={};return ERROR_DEVICE_NOT_CONNECTED;}
// the game's xinput1_4 under MuteGameXInput's patch, and a reader that calls that patched export (xinput9_1_0, newer xinput1_3).
static WORD padNativeButtons=0;
static DWORD WINAPI PadNative(DWORD index,XINPUT_STATE* state){if(index)return ERROR_DEVICE_NOT_CONNECTED;*state={};state->dwPacketNumber=7;state->Gamepad.wButtons=padNativeButtons;return ERROR_SUCCESS;}
static DWORD WINAPI PadShim(DWORD index,XINPUT_STATE* state){return hkXGetState(index,state);}
static void RawMouse(USHORT flags,SHORT wheel=0){
    RAWINPUT raw{};raw.header.dwType=RIM_TYPEMOUSE;raw.header.dwSize=sizeof raw;
    raw.data.mouse.usButtonFlags=flags;raw.data.mouse.usButtonData=static_cast<USHORT>(wheel);
    hkWndProc(inputWindow,WM_INPUT,RIM_INPUT,reinterpret_cast<LPARAM>(&raw));
}
static void RawKey(USHORT vk,bool down){
    RAWINPUT raw{};raw.header.dwType=RIM_TYPEKEYBOARD;raw.header.dwSize=sizeof raw;
    raw.data.keyboard.VKey=vk;raw.data.keyboard.Flags=down?0:RI_KEY_BREAK;
    hkWndProc(inputWindow,WM_INPUT,RIM_INPUT,reinterpret_cast<LPARAM>(&raw));
}
static void TestWindowInput(){
    ResetDeparture();gHwnd=inputWindow;gOrigWndProc=OfflineGameWindow;gPadRead=InputPad;
    oGetAsyncKeyState=oGetKeyState=OfflineAsync;oGetRawInputData=OfflineRaw;oGetRawInputBuffer=OfflineRawBuffer;
    oGetKeyboardState=OfflineKeyboardState;rawApiFailure=false;bufferedRaw.clear();
    inputForeground=inputWindow;asyncKeys={};gWindowInput.Reset();
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.LogFilename=nullptr;io.DeltaTime=1.f/60;
    auto* font=io.Fonts->AddFontDefault();unsigned char* pixels=nullptr;int w=0,h=0;
    io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);io.Fonts->SetTexID(1);
    SpriteBank empty;NativeFlagsFixture flags;NativeMenuFixture menu;
    Check(LocalAuthority()&&abyss_departure::runtime.Enabled(),"input fixture has no native owner/adapter");
    for(const auto size:{POINT{1920,1080},POINT{1600,900},POINT{2560,1440},POINT{2560,1080}}){
        gWindowInput.Reset();gUiVisible=true;gBbW=size.x;gBbH=size.y;
        inputClient={0,0,size.x/2,size.y/2};io.DisplaySize={float(size.x),float(size.y)};
        AbyssUI ui;ui.Init(&empty,font,font,L"");ui.Open();ui.DebugSkipIntro();
        unsigned commits=0;ui.onCommit=[&](const auto& layers){++commits;return CommitFromUi(layers);};
        auto clientPoint=[&](float x,float y){const float scale=std::min(size.x/1920.f,size.y/1080.f);
            return POINT{LONG(std::lround(((size.x-1920*scale)/2+x*scale)*inputClient.right/size.x)),
                         LONG(std::lround(((size.y-1080*scale)/2+y*scale)*inputClient.bottom/size.y))};};
        auto frame=[&](){UiInput in{};PollInput(in);ImGui::NewFrame();ui.Frame(in,1.f/60,ImGui::GetForegroundDrawList(),io.DisplaySize);ImGui::Render();return in;};
        auto rawClick=[&](float x,float y){inputCursor=clientPoint(x,y);RawMouse(RI_MOUSE_LEFT_BUTTON_DOWN);RawMouse(RI_MOUSE_LEFT_BUTTON_UP);return frame();};
        const auto before=forwardedMessages;
        auto in=rawClick(978,273);Check(in.click&&ui.layers[0]==1,"raw short click did not reach the layer arrow");++windowInputCases;
        in=frame();Check(!in.click&&ui.layers[0]==1,"raw click replayed on another frame");++windowInputCases;
        // Raw + legacy copies of the same physical click cannot activate twice.
        const auto p=inputCursor;hkWndProc(inputWindow,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));
        hkWndProc(inputWindow,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
        in=frame();Check(!in.click&&ui.layers[0]==1,"legacy duplicate replayed a raw click");++windowInputCases;
        rawClick(630,200);in=rawClick(500,950);Check(in.click&&commits==0&&!gAutoStartReq,"departure button bypassed our confirmation");++windowInputCases;
        in=rawClick(820,635);Check(in.click&&commits==1&&gCommitted&&gAutoStartReq&&gCommitLayers[0]==1,"mouse confirmation did not reach the production departure request");++windowInputCases;
        frame();Check(commits==1,"commit repeated after its click was consumed");
        Check(forwardedMessages==before&&rawCleanups>0,"owned clicks leaked into the native game menu");++windowInputCases;
        gAutoStartReq=false;gCommitted=false;
    }
    // The ordinary window path preserves the original down position even if the
    // cursor moves before the next frame; polling observes no button held here.
    testNow+=200;gWindowInput.Reset();gBbW=1920;gBbH=1080;inputClient={0,0,960,540};
    const POINT point{250,475};hkWndProc(inputWindow,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(point.x,point.y));
    hkWndProc(inputWindow,WM_LBUTTONUP,0,MAKELPARAM(point.x,point.y));inputCursor={700,20};
    UiInput in{};PollInput(in);Check(in.click&&in.mouse.x==500&&in.mouse.y==950,"legacy click position was replaced by a later cursor location");++windowInputCases;
    gWindowInput.Reset();RawKey(VK_RETURN,true);RawKey(VK_RETURN,false);PollInput(in={});
    Check(in.confirm,"short raw keyboard confirmation was lost");PollInput(in={});Check(!in.confirm,"raw confirmation repeated");++windowInputCases;
    gWindowInput.Reset();RawMouse(RI_MOUSE_WHEEL,WHEEL_DELTA);
    hkWndProc(inputWindow,WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA),0);PollInput(in={});
    Check(in.wheel==1,"raw/legacy wheel duplicate applied twice");++windowInputCases;
    RawMouse(RI_MOUSE_LEFT_BUTTON_DOWN);RawMouse(RI_MOUSE_LEFT_BUTTON_UP);inputForeground=nullptr;PollInput(in={});
    Check(!in.click,"background screen consumed a queued click");inputForeground=inputWindow;PollInput(in={});Check(!in.click,"focus return replayed an old click");++windowInputCases;
    gUiVisible=false;const auto before=forwardedMessages;
    hkWndProc(inputWindow,WM_LBUTTONDOWN,MK_LBUTTON,0);Check(forwardedMessages==before+1,"native game input remained blocked after settings closed");++windowInputCases;
    // Exercise the actual exported hook bodies, not just InputBlocked(): the
    // settings owns the first frame, raw/legacy paths and direct native polling.
    testNow+=500;gWindowInput.Reset();asyncKeys={};gUiVisible=true;gSortieFocused=false;
    gBbW=1920;gBbH=1080;inputClient={0,0,960,540};io.DisplaySize={1920,1080};
    AbyssUI modal;modal.Init(&empty,font,font,L"");modal.Open();
    auto modalFrame=[&](){UiInput next{};PollInput(next);ImGui::NewFrame();
        auto* dl=ImGui::GetForegroundDrawList();modal.Frame(next,1.f/60,dl,io.DisplaySize);ImGui::Render();
        gUiVisible=modal.Visible();testNow+=17;return next;};
    modalFrame();
    auto* first=ImGui::GetDrawData()->CmdLists[0];
    Check(first->VtxBuffer.Size>=4&&first->VtxBuffer[0].pos.x==0&&first->VtxBuffer[0].pos.y==0&&
          first->VtxBuffer[2].pos.x==1920&&first->VtxBuffer[2].pos.y==1080&&
          (first->VtxBuffer[0].col>>24)>=230,"first opening frame did not cover the complete screen with the modal backdrop");++windowInputCases;
    const auto nativeBefore=forwardedMessages;
    // that press is still held while the settings take the input, so the sync at the edge leaves it to its own release.
    asyncKeys[VK_LBUTTON]=SHORT(0x8000);
    for(UINT message:{WM_MOUSEMOVE,WM_LBUTTONDOWN,WM_LBUTTONDBLCLK,WM_RBUTTONDOWN,WM_RBUTTONUP,WM_RBUTTONDBLCLK,
        WM_MBUTTONDOWN,WM_MBUTTONUP,WM_MBUTTONDBLCLK,WM_XBUTTONDOWN,WM_XBUTTONUP,WM_XBUTTONDBLCLK,WM_MOUSEWHEEL,WM_MOUSEHWHEEL}){
        Check(hkWndProc(inputWindow,message,0,0)==0,"modal client mouse message was forwarded");++windowInputCases;
    }
    Check(forwardedMessages==nativeBefore,"native menu received a modal mouse message");
    // The left press forwarded after the settings closed reached the game: its release still does, once.
    hkWndProc(inputWindow,WM_LBUTTONUP,0,0);Check(forwardedMessages==nativeBefore+1,"modal ate the release of a press the game already had");++windowInputCases;
    asyncKeys[VK_LBUTTON]=0;
    hkWndProc(inputWindow,WM_LBUTTONUP,0,0);Check(forwardedMessages==nativeBefore+1,"a second release leaked through the modal");++windowInputCases;
    hkWndProc(inputWindow,WM_KEYDOWN,'E',0);hkWndProc(inputWindow,WM_KEYUP,'E',0);
    Check(forwardedMessages==nativeBefore+1,"a key pressed inside the modal reached the game");++windowInputCases;gWindowInput.Reset();
    RAWINPUT packet{};packet.header.dwType=RIM_TYPEMOUSE;packet.header.dwSize=sizeof packet;packet.data.mouse.usButtonFlags=RI_MOUSE_LEFT_BUTTON_DOWN;
    RAWINPUT packetOut{};UINT packetSize=sizeof packetOut;
    Check(hkGetRawInputData(reinterpret_cast<HRAWINPUT>(&packet),RID_INPUT,&packetOut,&packetSize,sizeof(RAWINPUTHEADER))==0&&packetSize==0&&packetOut.header.dwSize==0,
          "native direct raw data call received the modal mouse packet");++windowInputCases;
    // a size query is answered as it is (DirectInput asks first, then reads); the read itself decides.
    packetSize=0;Check(hkGetRawInputData(reinterpret_cast<HRAWINPUT>(&packet),RID_INPUT,nullptr,&packetSize,sizeof(RAWINPUTHEADER))==0&&packetSize==sizeof packet,
          "native raw size query was not answered");++windowInputCases;
    {   // Q's press reached DirectInput (dinput8 reads the keyboard through GetRawInputData) before the modal: its release does too, once.
        release_guard::g_rawKeys.Set(0x10,true);
        RAWINPUT q{};q.header.dwType=RIM_TYPEKEYBOARD;q.header.dwSize=sizeof q;q.data.keyboard.MakeCode=0x10;q.data.keyboard.Flags=RI_KEY_BREAK;q.data.keyboard.VKey='Q';
        RAWINPUT qOut{};UINT qSize=sizeof qOut;
        Check(hkGetRawInputData(reinterpret_cast<HRAWINPUT>(&q),RID_INPUT,&qOut,&qSize,sizeof(RAWINPUTHEADER))==sizeof q&&qOut.data.keyboard.MakeCode==0x10&&(qOut.data.keyboard.Flags&RI_KEY_BREAK),
              "modal ate the raw release of a key DirectInput had down");++windowInputCases;
        qOut={};qSize=sizeof qOut;
        Check(hkGetRawInputData(reinterpret_cast<HRAWINPUT>(&q),RID_INPUT,&qOut,&qSize,sizeof(RAWINPUTHEADER))==0&&qSize==0&&qOut.header.dwSize==0,
              "a second raw release leaked through the modal");++windowInputCases;
        RAWINPUT w=q;w.data.keyboard.MakeCode=0x11;w.data.keyboard.Flags=RI_KEY_MAKE;qOut={};qSize=sizeof qOut;
        Check(hkGetRawInputData(reinterpret_cast<HRAWINPUT>(&w),RID_INPUT,&qOut,&qSize,sizeof(RAWINPUTHEADER))==0&&qSize==0,
              "a raw key press inside the modal reached DirectInput");++windowInputCases;
    }
    RAWINPUT release=packet;release.data.mouse.usButtonFlags=RI_MOUSE_LEFT_BUTTON_UP;
    bufferedRaw={packet,release};std::array<RAWINPUT,2> rawBatch{};UINT batchBytes=sizeof rawBatch;
    inputCursor={489,137};
    Check(hkGetRawInputBuffer(rawBatch.data(),&batchBytes,sizeof(RAWINPUTHEADER))==0&&batchBytes==0&&bufferedRaw.empty()&&rawBatch[0].header.dwSize==0,
          "buffered raw packets were not drained and hidden from the native caller");++windowInputCases;
    auto bufferedInput=modalFrame();Check(bufferedInput.click&&modal.layers[0]==1,"buffered raw short click was eaten with the native input");++windowInputCases;
    bufferedInput=modalFrame();Check(!bufferedInput.click&&modal.layers[0]==1,"buffered raw click replayed");++windowInputCases;
    gWindowInput.Reset();testNow+=500;asyncKeys[VK_LBUTTON]=SHORT(0x8001);
    Check(hkGetAsyncKeyState(VK_LBUTTON)==0&&hkGetKeyState(VK_LBUTTON)==0,"native polling saw the modal button state");++windowInputCases;
    std::array<BYTE,256> keyboard{};Check(hkGetKeyboardState(keyboard.data())&&keyboard[VK_LBUTTON]==0,"native keyboard-state mouse query escaped the modal");++windowInputCases;
    auto polledInput=modalFrame();Check(polledInput.click,"production PollInput called the muted async-key export");++windowInputCases;
    asyncKeys[VK_LBUTTON]=0;modalFrame();
    for(int n=0;n<25;++n)modalFrame();
    Check(modal.Visible()&&InputBlocked()&&hkGetKeyState(VK_LBUTTON)==0,"fully expanded settings lost native input ownership");++windowInputCases;
    rawApiFailure=true;packetSize=sizeof packetOut;
    Check(hkGetRawInputData(reinterpret_cast<HRAWINPUT>(&packet),RID_INPUT,&packetOut,&packetSize,sizeof(RAWINPUTHEADER))==UINT(-1)&&packetSize==sizeof packetOut,
          "raw-data hook hid an original API error");++windowInputCases;
    batchBytes=sizeof rawBatch;Check(hkGetRawInputBuffer(rawBatch.data(),&batchBytes,sizeof(RAWINPUTHEADER))==UINT(-1),"raw-buffer hook hid an original API error");++windowInputCases;rawApiFailure=false;
    RawKey(VK_ESCAPE,true);RawKey(VK_ESCAPE,false);auto cancelInput=modalFrame();
    Check(cancelInput.back&&modal.Visible()&&InputBlocked(),"return did not reach UI or released ownership before its closing fade");++windowInputCases;
    for(int n=0;n<18;++n)modalFrame();
    Check(!modal.Visible()&&!InputBlocked()&&ImGui::GetDrawData()->TotalVtxCount==0,"closed settings retained the backdrop or input ownership");++windowInputCases;
    asyncKeys[VK_LBUTTON]=SHORT(0x8001);Check(hkGetAsyncKeyState(VK_LBUTTON)==asyncKeys[VK_LBUTTON]&&hkGetKeyState(VK_LBUTTON)==asyncKeys[VK_LBUTTON],"native polling did not recover after closing");++windowInputCases;
    const auto closedBefore=forwardedMessages;hkWndProc(inputWindow,WM_LBUTTONDBLCLK,MK_LBUTTON,0);
    Check(forwardedMessages==closedBefore+1,"native double click did not recover after closing");++windowInputCases;
    packetSize=sizeof packetOut;Check(hkGetRawInputData(reinterpret_cast<HRAWINPUT>(&packet),RID_INPUT,&packetOut,&packetSize,sizeof(RAWINPUTHEADER))==sizeof packet&&packetOut.data.mouse.usButtonFlags==RI_MOUSE_LEFT_BUTTON_DOWN,"raw-data output did not recover after closing");++windowInputCases;
    bufferedRaw={packet,release};batchBytes=sizeof rawBatch;
    Check(hkGetRawInputBuffer(rawBatch.data(),&batchBytes,sizeof(RAWINPUTHEADER))==2&&rawBatch[1].data.mouse.usButtonFlags==RI_MOUSE_LEFT_BUTTON_UP,"raw-buffer output did not recover after closing");++windowInputCases;
    Check(hkGetKeyboardState(keyboard.data())&&keyboard[VK_LBUTTON]==0x80,"keyboard-state mouse query did not recover after closing");++windowInputCases;
    // the game still holds that double-click press, but the button went up outside the window (no release
    // message). When one of our screens takes the input the game gets the release, once; the late real release stays ours.
    asyncKeys={};gUiVisible=true;const auto staleBefore=forwardedMessages;
    hkWndProc(inputWindow,WM_MOUSEMOVE,0,0);
    Check(forwardedMessages==staleBefore+1&&!release_guard::PassWhileBlocked(WM_LBUTTONUP,0),"stale press was not released to the game when the input was taken");++windowInputCases;
    hkWndProc(inputWindow,WM_LBUTTONUP,0,0);Check(forwardedMessages==staleBefore+1,"a stale press was released twice");++windowInputCases;
    // Focus loss: a button the game holds gets its release before the focus loss itself.
    gUiVisible=false;hkWndProc(inputWindow,WM_MBUTTONDOWN,MK_MBUTTON,0);const auto focusBefore=forwardedMessages;
    hkWndProc(inputWindow,WM_KILLFOCUS,0,0);Check(forwardedMessages==focusBefore+2&&!release_guard::g_messages.Test(VK_MBUTTON),"focus loss did not release the held middle button first");++windowInputCases;
    // with the game's xinput1_4 patched, our screen still reads the pad through a reader that calls that export,
    // while the game's own read of it stays muted.
    {const auto oldRead=gPadRead;const auto oldNative=oXGetState;inputForeground=inputWindow;
     oXGetState=PadNative;gPadRead=PadShim;gUiVisible=true;padNativeButtons=0;UiInput pin{};PollInput(pin);
     padNativeButtons=XINPUT_GAMEPAD_A;XINPUT_STATE game{};
     Check(InputBlocked()&&hkXGetState(0,&game)==ERROR_SUCCESS&&game.Gamepad.wButtons==0&&game.dwPacketNumber==7,"the game read the pad through our screen");++windowInputCases;
     PollInput(pin={});Check(pin.confirm&&!tOwnPadRead,"our screen lost the pad behind the patched xinput1_4");++windowInputCases;
     padNativeButtons=0;PollInput(pin={});gPadRead=oldRead;oXGetState=oldNative;}
    //another MOD's page waits for a key (F7「按键」, key_capture.h): J there doesn't open 任务 too, nor once the
    // wait ends with J still held; after that J works again.
    // before Core has the save's relics (title, naming a new save) J is a letter for the game; after, it opens 任务.
    {inputForeground=inputWindow;gUiVisible=false;gWindowInput.Reset();asyncKeys={};UiInput kin{};
     gCore.rl.DebugCoreLoaded(false);asyncKeys[gQuestVk]=SHORT(-32768);PollInput(kin);Check(!kin.questPanel,"任务 opened before the save's relics were read");
     asyncKeys={};PollInput(kin={});gCore.rl.DebugCoreLoaded(true);
     asyncKeys[gQuestVk]=SHORT(-32768);PollInput(kin={});Check(kin.questPanel,"the 任务 key did not open 任务");
     asyncKeys={};PollInput(kin={});
     const HANDLE other=key_capture::Event();Check(other!=nullptr&&!key_capture::Active(),"key capture event missing");SetEvent(other);
     asyncKeys[gQuestVk]=SHORT(-32768);PollInput(kin={});Check(!kin.questPanel,"任务 opened while another MOD's page waited for a key");
     ResetEvent(other);PollInput(kin={});Check(!kin.questPanel,"任务 opened after the wait with J still held");
     asyncKeys={};PollInput(kin={});asyncKeys[gQuestVk]=SHORT(-32768);PollInput(kin={});Check(kin.questPanel,"任务 stayed blocked after the wait");
     asyncKeys={};PollInput(kin={});gCore.rl.DebugCoreLoaded(false);++windowInputCases;}
    asyncKeys={};bufferedRaw.clear();gUiVisible=false;release_guard::g_messages.Clear();
    ImGui::DestroyContext();gWindowInput.Reset();ResetDeparture();
}
