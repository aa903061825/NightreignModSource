#include "BundleApi.h"
#define DllMain UnusedStandaloneScholarEntry
#ifdef NATIVE_SELFTEST
#define main ScholarSelfTestMain
#endif
#include "providers/scholar/ScholarLearning.cpp"
#undef DllMain
#ifdef NATIVE_SELFTEST
#undef main
extern "C" int RunScholarSelfTest(){return ScholarSelfTestMain();}
#endif
extern "C" bool InitializeScholarModule(HMODULE module){
 gModule=module;gBase=reinterpret_cast<UP>(GetModuleHandleW(nullptr));
 if(LocalActor()!=0){Trace("BUNDLE_REJECT|late_load_with_active_player");return false;}
 return Apply(gBase);
}
