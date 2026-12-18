#pragma once
#include "AsyncLog.h"
namespace async_log {
inline bool TestFile(const wchar_t* path,const char* text) {
 HANDLE file=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(file==INVALID_HANDLE_VALUE)return false;
 DWORD written{};const auto length=static_cast<DWORD>(strlen(text));
 const bool ok=WriteFile(file,text,length,&written,nullptr)&&written==length;CloseHandle(file);return ok;
}
inline bool TestContents(const wchar_t* path,const char* expected) {
 HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(file==INVALID_HANDLE_VALUE)return false;
 char contents[128]{};DWORD read{};LARGE_INTEGER size{};
 const bool ok=GetFileSizeEx(file,&size)&&size.QuadPart==static_cast<LONGLONG>(strlen(expected))&&
  ReadFile(file,contents,sizeof(contents)-1,&read,nullptr)&&strcmp(contents,expected)==0;
 CloseHandle(file);return ok;
}
struct StressRecord {std::uint32_t producer{},index{},check{};};
struct StressState {
 Queue<128> records{};std::atomic<unsigned> done{},accepted{};
};
struct StressProducer {StressState* state{};unsigned id{};};
inline DWORD WINAPI Stress(void* opaque) {
 auto& producer=*static_cast<StressProducer*>(opaque);
 for(unsigned i=0;i<10000;++i){
  const StressRecord record{producer.id,i,0x5a172300u^producer.id^i};
  if(producer.state->records.Push(reinterpret_cast<const char*>(&record),sizeof(record)))++producer.state->accepted;
 }
 ++producer.state->done;return 0;
}
inline DWORD WINAPI FullProducer(void*) {
 for(unsigned i=0;i<50000;++i)Log("LOG_TEST_FULL|index=%u",i);
 return 0;
}
inline int RunSelfTest() {
 // Model a producer suspended after reservation, followed by a completely full
 // queue. Every operation returns without requiring either owner to progress.
 Queue<8> small{};std::uint64_t position{};auto* reserved=small.Reserve(position);
 if(!reserved)return 701;
 char line[LineBytes]{};std::size_t length{};
 for(unsigned i=0;i<7;++i)if(!small.Push("ok\n",3))return 702;
 if(small.Push("full\n",5)||small.Pop(line,length))return 703;
 small.Publish(*reserved,position,"first\n",6);
 if(!small.Pop(line,length)||length!=6||memcmp(line,"first\n",6))return 704;
 for(unsigned i=0;i<7;++i)if(!small.Pop(line,length)||length!=3||memcmp(line,"ok\n",3))return 705;
 for(unsigned cycle=0;cycle<100;++cycle){
  for(unsigned i=0;i<8;++i)if(!small.Push("wrap\n",5))return 706;
  if(small.Push("full\n",5))return 707;
  for(unsigned i=0;i<8;++i)if(!small.Pop(line,length)||length!=5||memcmp(line,"wrap\n",5))return 708;
 }
 puts("ASYNC_LOG_QUEUE_PASS|capacity=8|suspended_reservation_nonblocking|full_drop|fifo|wraps=100");

 static StressState stress{};StressProducer producers[4]{};HANDLE threads[4]{};
 for(unsigned i=0;i<4;++i){producers[i]={&stress,i};threads[i]=CreateThread(nullptr,0,Stress,&producers[i],0,nullptr);if(!threads[i])return 709;}
 static bool seen[4][10000]{};unsigned received=0;bool invalid=false;
 const auto deadline=GetTickCount64()+5000;
 for(;;){
  if(stress.records.Pop(line,length)){
   StressRecord record{};if(length!=sizeof(record)){invalid=true;continue;}memcpy(&record,line,sizeof(record));
   if(record.producer>=4||record.index>=10000||record.check!=(0x5a172300u^record.producer^record.index)){invalid=true;continue;}
   if(seen[record.producer][record.index])invalid=true;seen[record.producer][record.index]=true;++received;
  }else if(stress.done.load()==4&&received==stress.accepted.load())break;
  if(GetTickCount64()>deadline)return 710;
 }
 if(WaitForMultipleObjects(4,threads,TRUE,1000)!=WAIT_OBJECT_0)return 711;
 for(auto thread:threads)CloseHandle(thread);
 if(invalid||received!=stress.accepted.load()||!received)return 712;
 printf("ASYNC_LOG_MPSC_PASS|producers=4|attempts=40000|accepted=%u|dropped=%u|corruption=0|duplicates=0\n",received,40000-received);

 wchar_t directory[32768]{};
 const auto n=GetModuleFileNameW(nullptr,directory,static_cast<DWORD>(std::size(directory)));
 if(!n||n>=std::size(directory))return 713;
 auto* slash=wcsrchr(directory,L'\\');if(!slash)return 714;slash[1]=L'\0';
 wcscat_s(directory,L"log-selftest");
 if(!CreateDirectoryW(directory,nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return 715;
 wchar_t path[32768]{},previous[32768]{};
 swprintf_s(path,L"%s\\rotation.log",directory);swprintf_s(previous,L"%s.previous",path);
 if(!TestFile(previous,"stale-previous\n")||!TestFile(path,"old-session\n"))return 716;
 Sink rotation{};
 if(!rotation.Open(path))return 717;
 if(!TestContents(previous,"old-session\n")||!TestContents(path,""))return 718;
 if(!rotation.Append("new-session\n",12))return 719;rotation.Close();
 Sink next{};if(!next.Open(path))return 720;next.Close();
 if(!TestContents(previous,"new-session\n")||!TestContents(path,""))return 721;
 puts("ASYNC_LOG_ROTATION_PASS|previous_overwritten|new_session_empty|two_starts");

 swprintf_s(path,L"%s\\cap.log",directory);Sink capped{};
 if(!capped.Open(path))return 722;
 char record[1024];memset(record,'x',sizeof(record));record[sizeof(record)-1]='\n';
 for(unsigned i=0;i<10000&&!capped.capped;++i)if(!capped.Append(record,sizeof(record)))return 723;
 if(!capped.capped||capped.failed||capped.bytes>FileLimit)return 724;
 const auto cappedBytes=capped.bytes;
 for(unsigned i=0;i<100;++i)if(capped.Append("must-not-write\n",15))return 725;
 if(capped.bytes!=cappedBytes)return 726;capped.Close();
 HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(file==INVALID_HANDLE_VALUE)return 727;
 LARGE_INTEGER size{},offset{};offset.QuadPart=-static_cast<LONGLONG>(sizeof(LimitMessage)-1);
 char tail[sizeof(LimitMessage)]{};DWORD read{};
 const bool validCap=GetFileSizeEx(file,&size)&&size.QuadPart==static_cast<LONGLONG>(cappedBytes)&&
  SetFilePointerEx(file,offset,nullptr,FILE_END)&&ReadFile(file,tail,sizeof(LimitMessage)-1,&read,nullptr)&&
  read==sizeof(LimitMessage)-1&&memcmp(tail,LimitMessage,sizeof(LimitMessage)-1)==0;
 CloseHandle(file);if(!validCap)return 728;
 printf("ASYNC_LOG_CAP_PASS|limit=%llu|bytes=%llu|single_final_marker|100_later_writes_rejected\n",FileLimit,cappedBytes);

 const char* protectedEvents[]={"LOTTERY_ROLLED|", "REWARD_DEBIT|", "TALISMAN_SCARAB_REWARD|", "ABYSS_TALISMAN_PACKET|",
  "INSTALL_TRANSACTION|", "INSTALL_REJECT|", "BRIDGE_EXCEPTION|", "FATE_POOL_CONTACT|", "PRIVATE_TRANCE_END|",
  "RESOLVE_DIRECT_HIT_HEAL_FAILED|", "RAIDER_ROCK_QUEUE_FULL|", "ROGUELIKE_CORE|START", "REWARD_TOKEN_DEBIT_UNVERIFIED|"};
 for(const auto* event:protectedEvents)if(Observation(event))return 729;
 if(!Observation("REWARD_ROUTE_TRACE_V1|value=%u")||!Observation("RAIDER_STOMP_BULLET_BIRTH|"))return 730;
 puts("ASYNC_LOG_FILTER_PASS|observation_removed_before_format|startup_failure_transition_lottery_debit_talisman_abyss_retained");

 // Hold the actual writer indefinitely. Calling the public formatting/queue
 // path must still finish with precise drop accounting, without a file handle.
 swprintf_s(path,L"%s\\async.log",directory);
 testWriterGate=CreateEventW(nullptr,TRUE,FALSE,nullptr);testWriterAtGate=CreateEventW(nullptr,TRUE,FALSE,nullptr);
 if(!testWriterGate||!testWriterAtGate||!StartPath(path))return 731;
 if(WaitForSingleObject(testWriterAtGate,2000)!=WAIT_OBJECT_0)return 732;
 for(unsigned i=0;i<QueueCapacity;++i)Log("LOG_TEST_QUEUED|index=%u",i);
 HANDLE full=CreateThread(nullptr,0,FullProducer,nullptr,0,nullptr);if(!full)return 733;
 const auto begin=GetTickCount64();const auto fullResult=WaitForSingleObject(full,2000);const auto elapsed=GetTickCount64()-begin;
 if(fullResult!=WAIT_OBJECT_0)return 734;CloseHandle(full);
 if(dropped.load()!=50000)return 735;
 RequestStop();SetEvent(testWriterGate);
 if(WaitForSingleObject(worker,5000)!=WAIT_OBJECT_0)return 736;
 DWORD exitCode{};if(!GetExitCodeThread(worker,&exitCode)||exitCode)return 737;
 CloseHandle(worker);worker=nullptr;CloseHandle(testWriterGate);CloseHandle(testWriterAtGate);testWriterGate=nullptr;testWriterAtGate=nullptr;
 file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)return 738;
 static char actual[128*1024]{};read=0;const bool readOk=ReadFile(file,actual,sizeof(actual)-1,&read,nullptr)!=0;CloseHandle(file);
 if(!readOk||!strstr(actual,"LOG_TEST_QUEUED|index=0\n")||!strstr(actual,"LOG_TEST_QUEUED|index=1023\n")||
  !strstr(actual,"LOG_QUEUE_DROPPED|since_last=50000|total=50000|")||strstr(actual,"LOG_TEST_FULL"))return 739;
 printf("ASYNC_LOG_WORKER_PASS|held_writer|queued=1024|dropped=50000|full_producer_ms=%llu|shutdown_drained|drop_summary_written\n",elapsed);
 puts("ASYNC_LOG_SELFTEST_PASS|bounded_queue|rotation|8MiB_cap|background_batch|graceful_drain|NOT_GAMEPLAY");return 0;
}
} // namespace async_log
