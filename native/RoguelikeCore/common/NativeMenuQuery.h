#pragma once
bool AnyNativeMenuOpen() noexcept {
 __try{return Fn<bool(__fastcall*)(void*,int)>(abi::menuStatusRva)(nullptr,-1);}
 __except(EXCEPTION_EXECUTE_HANDLER){return true;}
}
