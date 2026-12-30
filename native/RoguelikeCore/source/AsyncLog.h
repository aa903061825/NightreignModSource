#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cwchar>
#include <iterator>

namespace async_log {
constexpr std::size_t LineBytes=1100, QueueCapacity=1024;
constexpr std::uint64_t FileLimit=8ull*1024*1024;
constexpr char LimitMessage[]="LOG_SIZE_LIMIT|limit_bytes=8388608|logging_stopped=1\n";
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);

// Bounded MPSC FIFO. A suspended producer can delay consumption, but neither
// producers nor the consumer ever wait for it. Four CAS attempts bound contention.
template<std::size_t Capacity> struct Queue {
 struct Slot {std::atomic<std::uint64_t> sequence{};std::size_t length{};char line[LineBytes]{};};
 Slot slots[Capacity]{};
 std::atomic<std::uint64_t> tail{};
 char cacheSeparation[64]{};
 std::uint64_t head{}; // Single consumer only.
 Queue() noexcept {for(std::size_t i=0;i<Capacity;++i)slots[i].sequence.store(i,std::memory_order_relaxed);}
 Slot* Reserve(std::uint64_t& position) noexcept {
  position=tail.load(std::memory_order_relaxed);
  for(unsigned attempt=0;attempt<4;++attempt){
   auto& slot=slots[position%Capacity];
   if(slot.sequence.load(std::memory_order_acquire)!=position)return nullptr;
   if(tail.compare_exchange_weak(position,position+1,std::memory_order_relaxed))return &slot;
  }
  return nullptr;
 }
 void Publish(Slot& slot,std::uint64_t position,const char* line,std::size_t length) noexcept {
  memcpy(slot.line,line,length);slot.length=length;
  slot.sequence.store(position+1,std::memory_order_release);
 }
 bool Push(const char* line,std::size_t length) noexcept {
  std::uint64_t position{};auto* slot=Reserve(position);if(!slot)return false;
  Publish(*slot,position,line,length);return true;
 }
 bool Pop(char* line,std::size_t& length) noexcept {
  auto& slot=slots[head%Capacity];
  if(slot.sequence.load(std::memory_order_acquire)!=head+1)return false;
  length=slot.length;memcpy(line,slot.line,length);
  slot.sequence.store(head+Capacity,std::memory_order_release);++head;return true;
 }
};

// Exact observation event names only. Failure, rejection, installation and
// state transition events are deliberately absent. Check before formatting.
inline bool Observation(const char* format) noexcept {
 constexpr const char* events[]={
  "REWARD_ROUTE_TRACE_V1", "REWARD_ROUTE_TRACE_LIMIT",
  "REWARD_ELIGIBILITY_GENERATE_V2", "REWARD_CHOICE_ELIGIBILITY_V2", "FIA_EXCLUSIVE_REWARD",
  "FATE_SOURCE_BIRTH", "FATE_ENEMY_APPLIED", "FATE_POOL_ROOT", "FATE_POOL_LAYER_BIRTH",
  "RESOLVE_HIT_SOURCE", "RESOLVE_DIRECT_HIT_HEAL",
  "RAIDER_STOMP_BULLET_BIRTH", "RAIDER_STOMP_NATIVE_DISPLAY_RESULT", "RAIDER_STOMP_FRESH_DISPLAY",
  "RAIDER_ULT_BIRTH", "RAIDER_ULT_SETTLED", "RAIDER_ROCK_BIRTH", "RAIDER_ROCK_LOCAL",
  "RAIDER_ROCK_GATE", "RAIDER_ROCK_MATCH", "RAIDER_ROCK_HIT", "RAIDER_REAL_TOTEM_PULSE",
  "RAIDER_TOP_GATE", "RAIDER_RECOVERY_TICK", "RAIDER_TOP_PULSE_DELIVERED", "RAIDER_TOP_RECOVERY_RECEIVER",
  "NATIVE_REWARD_RECORD", "NATIVE_REWARD_RECORDS", "PERSONAL_TIER_PREVIEW",
  "GLINT_PASS_RELEASE", "IRONEYE_CHARGED_NATIVE_ROUTE", "IRONEYE_MARKING_ROUTE",
  "IRONEYE_POISON_NATIVE_ARMED", "IRONEYE_POISON_NATIVE_HP_PULSE", "IRONEYE_POISON_BOLTS_REQUESTED",
  "IRONEYE_TRIPLE_SEQUENTIAL_DAMAGE", "SKILL_PROC_PLAYER_SOURCE", "SKILL_PROC_COOLDOWN", "GLINT_PASS_FALL"
  // F6 rescue/storm events now come from the separate workbench DLL, not the Core.
 };
 const auto* end=strchr(format,'|');const auto length=end?static_cast<std::size_t>(end-format):strlen(format);
 for(const auto* event:events)if(strlen(event)==length&&memcmp(format,event,length)==0)return true;
 return false;
}

// Owned and used exclusively by the writer thread (also exercised directly by
// selftests). Reserve the final line so the file never exceeds its byte limit.
struct Sink {
 HANDLE file{INVALID_HANDLE_VALUE};std::uint64_t bytes{},limit{FileLimit};
 char batch[64*1024]{};std::size_t pending{};bool capped{},failed{};
 bool Open(const wchar_t* path,std::uint64_t maximum=FileLimit) noexcept {
  limit=maximum;wchar_t previous[32768]{};
  if(wcslen(path)+wcslen(L".previous")>=std::size(previous))return false;
  wcscpy_s(previous,path);wcscat_s(previous,L".previous");
  if(!MoveFileExW(path,previous,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
   const auto error=GetLastError();if(error!=ERROR_FILE_NOT_FOUND)return false;
  }
  file=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
  return file!=INVALID_HANDLE_VALUE;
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
  if(capped||failed||file==INVALID_HANDLE_VALUE)return false;
  constexpr auto markerBytes=sizeof(LimitMessage)-1;
  if(bytes+pending+length+markerBytes>limit){
   if(pending+markerBytes>sizeof(batch)&&!Flush())return false;
   memcpy(batch+pending,LimitMessage,markerBytes);pending+=markerBytes;capped=true;
   return Flush();
  }
  if(pending+length>sizeof(batch)&&!Flush())return false;
  memcpy(batch+pending,line,length);pending+=length;return true;
 }
 void Close() noexcept {
  if(file!=INVALID_HANDLE_VALUE){if(!failed)(void)Flush();CloseHandle(file);file=INVALID_HANDLE_VALUE;}
 }
};

inline Queue<QueueCapacity> queue{};
inline std::atomic<std::uint64_t> dropped{};
inline std::atomic<bool> accepting{},stopping{};
inline wchar_t logPath[32768]{};
inline HANDLE worker{}; // Startup/test shutdown only; never read by producers.
#ifdef NATIVE_SELFTEST
inline HANDLE testWriterGate{},testWriterAtGate{};
#endif

inline void VLog(const char* format,va_list args) noexcept {
 if(!accepting.load(std::memory_order_acquire)||Observation(format))return;
 char message[1024]{};vsnprintf_s(message,sizeof(message),_TRUNCATE,format,args);
 char line[LineBytes]{};
 const int count=_snprintf_s(line,sizeof(line),_TRUNCATE,"%llu|%s\n",GetTickCount64(),message);
 if(count>0&&!queue.Push(line,static_cast<std::size_t>(count)))dropped.fetch_add(1,std::memory_order_relaxed);
}
inline void Log(const char* format,...) noexcept {
 va_list args;va_start(args,format);VLog(format,args);va_end(args);
}
// The writer does not use printf/locale/CRT file APIs: a suspended writer
// must not own a formatter lock that a producer could need.
inline char* Decimal(char* out,std::uint64_t value) noexcept {
 char digits[20];unsigned count=0;
 do{digits[count++]=static_cast<char>('0'+value%10);value/=10;}while(value);
 while(count)*out++=digits[--count];return out;
}
inline char* Literal(char* out,const char* value) noexcept {
 while(*value)*out++=*value++;return out;
}
inline DWORD WINAPI Writer(void*) noexcept {
 Sink sink{};
 // two games on one shared Core DLL share this path; the second one used to log nothing. A busy path falls back to
 // <name>.<pid>.log next to it.
 if(!sink.Open(logPath)){
  wchar_t alt[32768]{};const auto n=wcslen(logPath);
  const bool made=n>4&&n<std::size(alt)-32&&!wcsncpy_s(alt,logPath,n-4)&&swprintf_s(alt+(n-4),std::size(alt)-(n-4),L".%lu.log",GetCurrentProcessId())>0;
  if(!made||!sink.Open(alt)){accepting.store(false,std::memory_order_release);OutputDebugStringA("ROGUELIKE_CORE|LOG_OPEN_FAILED\n");return 1;}
  OutputDebugStringA("ROGUELIKE_CORE|LOG_PATH_BUSY|pid_log\n");
 }
#ifdef NATIVE_SELFTEST
 if(testWriterGate){SetEvent(testWriterAtGate);WaitForSingleObject(testWriterGate,INFINITE);}
#endif
 char line[LineBytes]{};std::size_t length{};std::uint64_t reported{};
 for(;;){
  // At most one queue capacity per batch, even while producers keep logging.
  for(std::size_t i=0;i<QueueCapacity&&queue.Pop(line,length);++i)(void)sink.Append(line,length);
  const auto total=dropped.load(std::memory_order_relaxed);
  if(total!=reported){
   auto* end=Decimal(line,GetTickCount64());end=Literal(end,"|LOG_QUEUE_DROPPED|since_last=");
   end=Decimal(end,total-reported);end=Literal(end,"|total=");end=Decimal(end,total);
   end=Literal(end,"|full_or_contended=1\n");
   (void)sink.Append(line,static_cast<std::size_t>(end-line));reported=total;
  }
  (void)sink.Flush();
  if(sink.capped||sink.failed){accepting.store(false,std::memory_order_release);break;}
  if(stopping.load(std::memory_order_acquire)){
   // No waiting for an unpublished slot: its producer may be suspended.
   for(std::size_t i=0;i<QueueCapacity&&queue.Pop(line,length);++i)(void)sink.Append(line,length);
   break;
  }
  Sleep(250);
 }
 sink.Close();return 0;
}
inline bool StartPath(const wchar_t* path) noexcept {
 if(worker||wcscpy_s(logPath,path))return false;
 stopping.store(false,std::memory_order_relaxed);accepting.store(true,std::memory_order_release);
 worker=CreateThread(nullptr,0,Writer,nullptr,0,nullptr);
 if(!worker){accepting.store(false,std::memory_order_release);return false;}return true;
}
inline bool Start(HMODULE module) noexcept {
 wchar_t path[32768]{};const auto n=GetModuleFileNameW(module,path,static_cast<DWORD>(std::size(path)));
 if(n<4||n>=std::size(path))return false;
 if(wcscpy_s(path+n-4,std::size(path)-(n-4),L".log"))return false;
 return StartPath(path);
}
inline void RequestStop() noexcept {
 accepting.store(false,std::memory_order_release);stopping.store(true,std::memory_order_release);
 // DLL_PROCESS_DETACH runs under the loader lock. Never join a thread there.
 // Windows may already have terminated other threads on process exit; the
 // periodic flush bounds ordinary tail loss, but forced exit cannot be drained.
}
} // namespace async_log
