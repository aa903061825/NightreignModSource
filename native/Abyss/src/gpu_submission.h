// Checked D3D12 submission ordering. Used by the live overlay and offline fault fixtures.
#pragma once
#include <cstdint>
namespace abyss_gpu {
enum class Step { Ready, AllocatorReset, ListReset, ListClose, QueueSignal };
struct Result { Step step=Step::Ready; std::int32_t code=0; explicit operator bool() const noexcept {return code>=0;} };
inline const char* Name(Step s) noexcept {
 switch(s){case Step::AllocatorReset:return "allocator-reset";case Step::ListReset:return "list-reset";case Step::ListClose:return "list-close";case Step::QueueSignal:return "queue-signal";default:return "ready";}
}
// A failed Reset/Close must never reach ExecuteCommandLists. In particular,
// successful recording alone does not establish that a command list is closed.
template<class ResetAllocator,class ResetList,class Record,class Close,class Execute,class Signal>
Result Submit(ResetAllocator&& resetAllocator,ResetList&& resetList,Record&& record,Close&& close,Execute&& execute,Signal&& signal){
 auto hr=static_cast<std::int32_t>(resetAllocator());if(hr<0)return {Step::AllocatorReset,hr};
 hr=static_cast<std::int32_t>(resetList());if(hr<0)return {Step::ListReset,hr};
 record();hr=static_cast<std::int32_t>(close());if(hr<0)return {Step::ListClose,hr};
 execute();hr=static_cast<std::int32_t>(signal());if(hr<0)return {Step::QueueSignal,hr};
 return {};
}
// UINT64_MAX means device removal, not completion of every submitted fence.
inline bool Completed(std::uint64_t current,std::uint64_t requested) noexcept {return current!=UINT64_MAX&&current>=requested;}
}
