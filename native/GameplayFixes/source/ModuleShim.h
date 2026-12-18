#pragma once
#include "ModuleHost.h"
#include "HookOwnership.h"
#ifndef FIX_MODULE_ID
#error FIX_MODULE_ID must identify this translation unit's original module.
#endif
#define MH_Initialize() gameplay_hooks::Initialize(FIX_MODULE_ID)
#define MH_Uninitialize() gameplay_hooks::Uninitialize(FIX_MODULE_ID)
#define MH_CreateHook(target,detour,original) gameplay_hooks::Create(FIX_MODULE_ID,target,detour,original)
#define MH_CreateHookApi(module,name,detour,original) gameplay_hooks::CreateApi(FIX_MODULE_ID,module,name,detour,original,nullptr)
#define MH_CreateHookApiEx(module,name,detour,original,target) gameplay_hooks::CreateApi(FIX_MODULE_ID,module,name,detour,original,target)
#define MH_RemoveHook(target) gameplay_hooks::Remove(FIX_MODULE_ID,target)
#define MH_EnableHook(target) gameplay_hooks::Enable(FIX_MODULE_ID,target,true)
#define MH_DisableHook(target) gameplay_hooks::Enable(FIX_MODULE_ID,target,false)
#define MH_QueueEnableHook(target) gameplay_hooks::Queue(FIX_MODULE_ID,target,true)
#define MH_QueueDisableHook(target) gameplay_hooks::Queue(FIX_MODULE_ID,target,false)
#define MH_ApplyQueued() gameplay_hooks::ApplyQueued(FIX_MODULE_ID)
#define CreateThread(attributes,stackSize,routine,argument,flags,threadId) gameplay_host::CreateModuleThread(FIX_MODULE_ID,attributes,stackSize,routine,argument,flags,threadId)
#if FIX_MODULE_ID == 1
// Preserve the original debugger trace, and make DemonBeast readiness visible
// in the merged host log without adding per-hit logging or a new file name.
#define OutputDebugStringA(message) gameplay_host::DebugTrace(FIX_MODULE_ID,message)
#endif
