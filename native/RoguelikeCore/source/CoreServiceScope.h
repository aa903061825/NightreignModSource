#pragma once
#include "../api/CoreServicesV1.h"
namespace core_services {
inline thread_local const eldennr_services::ChoiceRequest* activeRequest{};
inline thread_local bool dispatching{};
inline bool ActiveLot(U32 lot) noexcept {return activeRequest&&activeRequest->lot==lot;}
inline U32 PacketLot(U32 lot) noexcept {return ActiveLot(lot)?activeRequest->packetLot:lot%100000000u;}
inline bool ForceSelection() noexcept {return activeRequest&&(activeRequest->flags&eldennr_services::Selectable)!=0;}
inline bool WantRender() noexcept {return activeRequest&&(activeRequest->flags&eldennr_services::Render)!=0;}
inline U32 ExpectedCount() noexcept {return activeRequest?activeRequest->expectedCount:0u;}
__declspec(noinline) inline int Rewrite(UP manager,UP packet) noexcept {
 if(!activeRequest||!activeRequest->rewrite)return 1;
 __try {return activeRequest->rewrite(manager,packet);}
 __except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
void Dispatch() noexcept;
}
