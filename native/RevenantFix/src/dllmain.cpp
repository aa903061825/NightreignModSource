#include "core.hpp"
#include "lan_party.hpp"

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if(reason==DLL_PROCESS_DETACH)revenantfix::internal::StopLanParty();
  return revenantfix::internal::HandleDllProcessEvent(module, reason);
}
