#pragma once
// Shared safe local reads and per-module logging; no module discovery.
// The Core defines ELDENNR_ASYNC_LOG and writes through its bounded background log
// (AsyncLog.h); the optional DebugRuntime keeps its own direct per-module file.
void Log(const char* fmt,...) noexcept {
#ifdef NATIVE_SELFTEST
 (void)fmt;
#elif defined(ELDENNR_ASYNC_LOG)
 va_list args;va_start(args,fmt);async_log::VLog(fmt,args);va_end(args);
#else
 char message[1024];va_list args;va_start(args,fmt);vsnprintf_s(message,sizeof(message),_TRUNCATE,fmt,args);va_end(args);
 wchar_t path[32768];if(!GetModuleFileNameW(moduleHandle,path,32768))return;auto n=wcslen(path);if(n<4)return;
 wcscpy_s(path+n-4,32768-(n-4),L".log");AcquireSRWLockExclusive(&logLock);FILE* f=nullptr;
 if(!_wfopen_s(&f,path,L"ab")&&f){fprintf(f,"%llu|%s\n",GetTickCount64(),message);fclose(f);}ReleaseSRWLockExclusive(&logLock);
#endif
}
template<class T>T Read(UP address,T fallback={}) noexcept {__try{return address?*reinterpret_cast<T*>(address):fallback;}__except(EXCEPTION_EXECUTE_HANDLER){return fallback;}}
template<class F>F Fn(UP rva){return reinterpret_cast<F>(imageBase+rva);}
UP LocalData() noexcept{return Read<UP>(Read<UP>(imageBase+0x3C078D0)+8);}
UP LocalPlayer() noexcept{return Read<UP>(Read<UP>(imageBase+0x3C0F0A8)+0x174E8);}
U32 LocalSlot(UP data) noexcept{auto id=Read<int>(data+8,-1);return id>=0&&id<=static_cast<int>(localSlotLimit.load(std::memory_order_relaxed))?static_cast<U32>(std::max(1,id)):0;}
bool HasAbility(UP player,U32 effect) noexcept {
 if(!player||player!=LocalPlayer())return false;
 __try {auto state=Read<UP>(player+0x190);return state&&Fn<bool(__fastcall*)(void*,int)>(selection_abi::hasEffectRva)(reinterpret_cast<void*>(state),static_cast<int>(effect));}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
U32 ReadRewardMap() noexcept {
 U32 value=0xFFFFFFFFu;
 __try {Fn<void(__fastcall*)(U32*)>(0x1FE1D0)(&value);}__except(EXCEPTION_EXECUTE_HANDLER){return 0xFFFFFFFFu;}
 return value;
}
