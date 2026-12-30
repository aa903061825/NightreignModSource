#pragma once
// One background writer for the small module logs . Each line used to open, write and close its file on the
// calling thread: 0.2 ms on average, 0.4 ms p99, 106 ms worst; a break in a crowd wrote 69 lines in one frame.
// Callers now copy the line into weapon/DropLog.hpp's lock-free queue; one thread owns the files. The first seconds of
// a launch stay synchronous (install results are on disk whatever happens next), and so does anything Append refuses.
#include <windows.h>
#include <atomic>
#include <cstring>
#include <cwchar>
#include <iterator>
#include "../modules/weapon/DropLog.hpp"
namespace async_files {
enum File:unsigned char {Host,Ailment,Recall,FileCount};
constexpr const wchar_t* names[]={L"NightreignGameplayFixes.log",L"NightreignAilmentLifecycle.log",L"NightreignRevenantRecall.log"};
static_assert(std::size(names)==FileCount);
constexpr ULONGLONG SyncMilliseconds=15000;
constexpr std::uint64_t LaunchLimit=4ull*1024*1024; // per file
inline drop_log::Queue<256> queue{};
inline std::atomic<int> state{0}; // 0 not started, 1 starting, 2 running, 3 off (stays synchronous)
inline std::atomic<std::uint64_t> dropped{0};
inline std::atomic<ULONGLONG> loadedAt{0};
inline HANDLE files[FileCount]{};inline std::uint64_t written[FileCount]{};
inline wchar_t folder[32768]{};
inline void Write(unsigned file,const char* text,std::size_t length) noexcept {
 if(file>=FileCount||written[file]>LaunchLimit)return;
 if(!files[file]){
  static wchar_t path[32768];
  if(wcscpy_s(path,folder)||wcscat_s(path,names[file]))return;
  const HANDLE h=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(h==INVALID_HANDLE_VALUE)return;files[file]=h;
 }
 DWORD done{};if(WriteFile(files[file],text,static_cast<DWORD>(length),&done,nullptr))written[file]+=done;
}
inline bool Drain() noexcept {
 char line[drop_log::LineBytes];std::size_t length{};bool any=false;
 while(queue.Pop(line,length)){any=true;if(length>1)Write(static_cast<unsigned char>(line[0]),line+1,length-1);}
 return any;
}
inline DWORD WINAPI Writer(void*) noexcept {
 std::uint64_t reported{};
 for(;;){
  (void)Drain();
  if(const auto total=dropped.load(std::memory_order_relaxed);total!=reported){
   char line[96];auto* end=drop_log::Decimal(line,GetTickCount64());end=drop_log::Literal(end,"|LOG_QUEUE_DROPPED|total=");end=drop_log::Decimal(end,total);end=drop_log::Literal(end,"\r\n");
   Write(Host,line,static_cast<std::size_t>(end-line));reported=total;
  }
  Sleep(200);
 }
}
inline void SetModule(HMODULE module) noexcept {
 const DWORD n=GetModuleFileNameW(module,folder,static_cast<DWORD>(std::size(folder)));
 wchar_t* slash=n&&n<std::size(folder)?wcsrchr(folder,L'\\'):nullptr;
 if(!slash){folder[0]=0;state.store(3);return;}
 slash[1]=0;loadedAt.store(GetTickCount64());
}
inline bool Start() noexcept {
 int expected=0;if(!state.compare_exchange_strong(expected,1))return expected==2;
 const HANDLE thread=CreateThread(nullptr,0,Writer,nullptr,0,nullptr);
 if(thread)CloseHandle(thread);
 state.store(thread?2:3,std::memory_order_release);return thread!=nullptr;
}
// false: the caller writes the line itself, as before.
inline bool Append(File file,const char* text) noexcept {
 const int current=state.load(std::memory_order_acquire);
 if(current!=2){
  const auto loaded=loadedAt.load(std::memory_order_relaxed);
  if(current||!loaded||GetTickCount64()-loaded<SyncMilliseconds||!Start())return false;
 }
 const std::size_t length=std::strlen(text);if(length+1>drop_log::LineBytes)return false;
 char line[drop_log::LineBytes];line[0]=static_cast<char>(file);std::memcpy(line+1,text,length);
 if(!queue.Push(line,length+1))dropped.fetch_add(1,std::memory_order_relaxed);
 return true;
}
// Process exit: the writer thread is already gone; put what is left on disk and go back to synchronous writes.
inline void Finish() noexcept {if(state.exchange(3)==2)(void)Drain();}
} // namespace async_files
