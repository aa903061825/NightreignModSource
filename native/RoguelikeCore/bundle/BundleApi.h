#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
extern "C" bool InitializeScholarModule(HMODULE module);
extern "C" bool InitializeRewardModule(HMODULE module);
#ifdef NATIVE_SELFTEST
extern "C" int RunScholarSelfTest();
extern "C" int RunRewardSelfTest();
#endif

#ifdef NATIVE_SELFTEST
extern "C" int RunResolveHitObserverSelfTest();
#endif
