#pragma once
// Background writer for WeaponDropRepair.log, after Core's source/AsyncLog.h.
// Game-thread callers only format a line and copy it into a bounded lock-free
// queue; one writer thread appends batches with WriteFile every 200 ms.
// Unlike Core the file stays append-only (every launch in one file, which the
// diagnostics export and earlier analyses rely on); one launch adds at most 8 MiB.
// Before Start succeeds the caller keeps its synchronous path (Enqueue=false).
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>

namespace drop_log {
constexpr std::size_t LineBytes=1100,QueueCapacity=256;
constexpr std::uint64_t LaunchLimit=8ull*1024*1024;
constexpr DWORD FlushMilliseconds=200;
constexpr char LimitMessage[]="LOG_SIZE_LIMIT|limit_bytes=8388608|logging_stopped=1\n";
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<int>::is_always_lock_free);

// Bounded MPSC FIFO; producers never wait (four CAS attempts, then drop).
template<std::size_t Capacity> struct Queue {
 struct Slot {std::atomic<std::uint64_t> sequence{};std::size_t length{};char line[LineBytes]{};};
 Slot slots[Capacity]{};
 std::atomic<std::uint64_t> tail{};
 char cacheSeparation[64]{};
 std::uint64_t head{}; // Single consumer only.
 Queue() noexcept {for(std::size_t i=0;i<Capacity;++i)slots[i].sequence.store(i,std::memory_order_relaxed);}
 bool Push(const char* line,std::size_t length) noexcept {
  if(length>LineBytes)return false;
  std::uint64_t position=tail.load(std::memory_order_relaxed);
  for(unsigned attempt=0;attempt<4;++attempt){
   auto& slot=slots[position%Capacity];
   if(slot.sequence.load(std::memory_order_acquire)!=position)return false;
   if(tail.compare_exchange_weak(position,position+1,std::memory_order_relaxed)){
    std::memcpy(slot.line,line,length);slot.length=length;
    slot.sequence.store(position+1,std::memory_order_release);return true;
   }
  }
  return false;
 }
 bool Pop(char* line,std::size_t& length) noexcept {
  auto& slot=slots[head%Capacity];
  if(slot.sequence.load(std::memory_order_acquire)!=head+1)return false;
  length=slot.length;std::memcpy(line,slot.line,length);
  slot.sequence.store(head+Capacity,std::memory_order_release);++head;return true;
 }
};

// Used only by the writer thread after Start (and directly by selftests).
// The final line is reserved so one launch never writes more than its limit.
// All members start at zero so the global lands in .bss (a non-zero default
// would put the 32 KiB batch into the DLL file).
struct Sink {
 HANDLE file{};std::uint64_t bytes{},limit{};
 char batch[32*1024]{};std::size_t pending{};bool capped{},failed{};
 bool Open(const wchar_t* path,std::uint64_t maximum=LaunchLimit) noexcept {
  limit=maximum;bytes=0;pending=0;capped=failed=false;
  // FILE_APPEND_DATA: every write lands at the current end, as fopen("ab") did.
  file=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(file==INVALID_HANDLE_VALUE)file=nullptr;
  return file!=nullptr;
 }
 bool Flush() noexcept {
  std::size_t offset=0;
  while(offset<pending){
   DWORD written{};
   if(!WriteFile(file,batch+offset,static_cast<DWORD>(pending-offset),&written,nullptr)||!written){failed=true;pending=0;return false;}
   offset+=written;bytes+=written;
  }
  pending=0;return true;
 }
 bool Append(const char* line,std::size_t length) noexcept {
  if(capped||failed||!file)return false;
  constexpr auto markerBytes=sizeof(LimitMessage)-1;
  if(bytes+pending+length+markerBytes>limit){
   if(pending+markerBytes>sizeof(batch)&&!Flush())return false;
   std::memcpy(batch+pending,LimitMessage,markerBytes);pending+=markerBytes;capped=true;
   return Flush();
  }
  if(pending+length>sizeof(batch)&&!Flush())return false;
  std::memcpy(batch+pending,line,length);pending+=length;return true;
 }
 void Close() noexcept {
  if(file){if(!failed)(void)Flush();CloseHandle(file);file=nullptr;}
 }
};

enum : int {NotStarted=0,Running=1,Stopped=2};
inline Queue<QueueCapacity> queue{};
inline Sink sink{};
inline std::atomic<int> state{NotStarted};
inline std::atomic<bool> stopping{},starting{};
inline std::atomic<std::uint64_t> dropped{};
inline HANDLE worker{},wake{};

// Producer side (game thread). false = not started: the caller writes synchronously.
inline bool Enqueue(const char* message) noexcept {
 const int current=state.load(std::memory_order_acquire);
 if(current==NotStarted)return false;
 if(current==Stopped)return true;
 char line[LineBytes];
 const int count=_snprintf_s(line,sizeof(line),_TRUNCATE,"%llu|%s\n",GetTickCount64(),message);
 if(count<=0||!queue.Push(line,static_cast<std::size_t>(count)))dropped.fetch_add(1,std::memory_order_relaxed);
 return true;
}
// The writer avoids printf/CRT file APIs: a suspended producer must never hold
// a lock the writer needs.
inline char* Decimal(char* out,std::uint64_t value) noexcept {
 char digits[20];unsigned count=0;
 do{digits[count++]=static_cast<char>('0'+value%10);value/=10;}while(value);
 while(count)*out++=digits[--count];return out;
}
inline char* Literal(char* out,const char* value) noexcept {while(*value)*out++=*value++;return out;}
inline DWORD WINAPI Writer(void*) noexcept {
 char line[LineBytes]{};std::size_t length{};std::uint64_t reported{};
 for(;;){
  for(std::size_t i=0;i<QueueCapacity&&queue.Pop(line,length);++i)(void)sink.Append(line,length);
  const auto total=dropped.load(std::memory_order_relaxed);
  if(total!=reported){
   auto* end=Decimal(line,GetTickCount64());end=Literal(end,"|LOG_QUEUE_DROPPED|since_last=");
   end=Decimal(end,total-reported);end=Literal(end,"|total=");end=Decimal(end,total);end=Literal(end,"|full_or_contended=1\n");
   (void)sink.Append(line,static_cast<std::size_t>(end-line));reported=total;
  }
  (void)sink.Flush();
  if(sink.capped||sink.failed){state.store(Stopped,std::memory_order_release);break;}
  if(stopping.load(std::memory_order_acquire)){
   // No waiting for an unpublished slot: its producer may be suspended.
   for(std::size_t i=0;i<QueueCapacity&&queue.Pop(line,length);++i)(void)sink.Append(line,length);
   (void)sink.Flush();break;
  }
  WaitForSingleObject(wake,FlushMilliseconds);
 }
 sink.Close();return 0;
}
// Opens the file first; on any failure nothing changes and logging stays synchronous.
inline bool StartPath(const wchar_t* path) noexcept {
 if(state.load(std::memory_order_acquire)!=NotStarted||starting.exchange(true))return false;
 bool ok=false;
 if(sink.Open(path)){
  wake=CreateEventW(nullptr,TRUE,FALSE,nullptr);
  if(wake){
   stopping.store(false,std::memory_order_relaxed);
   worker=CreateThread(nullptr,0,Writer,nullptr,CREATE_SUSPENDED,nullptr);
   if(worker){state.store(Running,std::memory_order_release);ResumeThread(worker);ok=true;}
   else{CloseHandle(wake);wake=nullptr;}
  }
  if(!ok)sink.Close();
 }
 starting.store(false);return ok;
}
// Same file as the synchronous path: WeaponDropRepair.log beside the module.
inline bool Start(HMODULE module) noexcept {
 wchar_t path[32768]{};const DWORD n=GetModuleFileNameW(module,path,static_cast<DWORD>(std::size(path)));
 if(!n||n>=std::size(path))return false;
 auto* slash=wcsrchr(path,L'\\');if(!slash)return false;
 if(wcscpy_s(slash+1,std::size(path)-static_cast<std::size_t>(slash+1-path),L"WeaponDropRepair.log"))return false;
 return StartPath(path);
}
// Selftests only (joins the writer; never call under the loader lock).
inline void StopForTests() noexcept {
 if(!worker)return;
 stopping.store(true,std::memory_order_release);SetEvent(wake);
 WaitForSingleObject(worker,10000);CloseHandle(worker);worker=nullptr;CloseHandle(wake);wake=nullptr;
 state.store(NotStarted,std::memory_order_release);dropped.store(0,std::memory_order_relaxed);
}
} // namespace drop_log
