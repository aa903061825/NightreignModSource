#pragma once
#include <windows.h>
inline constexpr int kHookTestCount=9;
inline constexpr const char* kHookTestNames[]={"Present","ResizeBuffers","ExecuteCommandLists","XInputGetState","DirectInput.GetDeviceState","DirectInput.GetDeviceData","GetKeyboardState","XInputGetStateEx","WndProc"};
struct HookTestTargets {void* functions[8]{};WNDPROC previousWindow=nullptr;};
using InstallOfflineFn=bool(*)(const HookTestTargets*);
using SetOfflineModeFn=void(*)(int);
using GetOfflineWndFn=WNDPROC(*)();
using GetOfflineHitsFn=unsigned long long(*)(int);
