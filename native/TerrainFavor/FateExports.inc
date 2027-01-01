extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_FateForgeOpenV1(void* state) {return terrain::FateOpen(state);}
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_FateForgeResultV1(fate_forge::View* v) {return v&&v->size==sizeof *v?terrain::FateForged(*v):0u;}
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_FateInspectV1(fate_forge::View* v,std::uint32_t find) {return v&&v->size==sizeof *v?terrain::FateInspect(*v,find!=0):0u;}
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_FatePromoteV1(fate_forge::View* v) {return v&&v->size==sizeof *v?terrain::FatePromote(*v):0u;}
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_FateRerollV1(fate_forge::View* v,std::uint32_t slot) {return v&&v->size==sizeof *v?terrain::FateReroll(*v,slot):0u;}
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_ForgeSwitchPollV1(forge_switch_abi::View* v) {return v&&v->size==sizeof *v?terrain::SwitchPoll(*v):0u;}
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_ForgeSwitchSetV1(std::uint32_t serial,std::uint32_t on) {return terrain::SwitchSet(serial,on!=0);}
