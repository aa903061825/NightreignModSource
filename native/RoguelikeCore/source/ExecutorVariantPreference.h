#pragma once
// One installation-local preference, partitioned by the active Seamless save lane.
// It is NOT stored in the game's transient event-flag manager or normal save file.
// The existing Core flag hooks expose only virtual ID 19008810. No new hook/DLL.
namespace executor_variant_preference {
inline constexpr U32 Flag=19008810;
class Store {
 SRWLOCK lock_=SRWLOCK_INIT;
 std::atomic<int> cached_{-1};
 bool valid_{};
 wchar_t path_[32768]{};
 static constexpr const char* Header="EldenNR.ExecutorVariantPreference.v1\nmode=";
 bool ReadDisk(int& value,bool& absent) noexcept {
  absent=false;HANDLE h=CreateFileW(path_,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(h==INVALID_HANDLE_VALUE){absent=GetLastError()==ERROR_FILE_NOT_FOUND;return false;}
  char data[96]{};DWORD got=0;const BOOL ok=ReadFile(h,data,sizeof(data)-1,&got,nullptr);CloseHandle(h);
  const auto n=strlen(Header);
  if(!ok||got!=n+2||memcmp(data,Header,n)||data[n+1]!='\n'||(data[n]!='0'&&data[n]!='1'))return false;
  value=data[n]-'0';return true;
 }
 void LoadLocked() noexcept {
  if(cached_.load(std::memory_order_relaxed)>=0)return;
  int value=0;bool absent=false;valid_=path_[0]&&ReadDisk(value,absent);
  cached_.store(valid_?value:0,std::memory_order_release);
  Log("EXECUTOR_PREF|load|mode=%d|disk_valid=%d|absent=%d|world_flags_written=0",value,valid_?1:0,absent?1:0);
 }
public:
 bool SetPath(const wchar_t* p) noexcept {
  if(!p||!*p||wcslen(p)>=32768)return false;
  AcquireSRWLockExclusive(&lock_);const bool ok=cached_.load(std::memory_order_relaxed)<0;
  if(ok)wcscpy_s(path_,p);ReleaseSRWLockExclusive(&lock_);return ok;
 }
 int Read() noexcept {
  const int value=cached_.load(std::memory_order_acquire);if(value>=0)return value;
  AcquireSRWLockExclusive(&lock_);LoadLocked();const int loaded=cached_.load(std::memory_order_relaxed);ReleaseSRWLockExclusive(&lock_);return loaded;
 }
 bool Write(bool enabled) noexcept {
  AcquireSRWLockExclusive(&lock_);LoadLocked();const int value=enabled?1:0;
  if(valid_&&cached_.load(std::memory_order_relaxed)==value){ReleaseSRWLockExclusive(&lock_);return true;}
  bool result=false;wchar_t temporary[32768]{};char data[96]{};
  const int length=sprintf_s(data,"%s%d\n",Header,value);
  if(path_[0]&&swprintf_s(temporary,L"%s.new-%lu-%llu",path_,GetCurrentProcessId(),GetTickCount64())>0){
   HANDLE h=CreateFileW(temporary,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_WRITE_THROUGH,nullptr);
   if(h!=INVALID_HANDLE_VALUE){DWORD written=0;const bool writtenOk=WriteFile(h,data,static_cast<DWORD>(length),&written,nullptr)&&written==static_cast<DWORD>(length)&&FlushFileBuffers(h);CloseHandle(h);
    if(writtenOk&&MoveFileExW(temporary,path_,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
     int readback=-1;bool absent=false;result=ReadDisk(readback,absent)&&readback==value;
     if(result){valid_=true;cached_.store(value,std::memory_order_release);}
    }
    if(!result)DeleteFileW(temporary);
   }
  }
  ReleaseSRWLockExclusive(&lock_);
  Log("EXECUTOR_PREF|commit|mode=%d|verified=%d|world_flags_written=0",value,result?1:0);return result;
 }
};
inline Store store;
inline INIT_ONCE once=INIT_ONCE_STATIC_INIT;
inline BOOL CALLBACK Initialize(PINIT_ONCE,PVOID,PVOID*) noexcept {
 wchar_t dll[32768]{},seamless[32768]{},lane[128]{};
 if(!GetModuleFileNameW(moduleHandle,dll,32768))return TRUE;
 wchar_t* leaf=wcsrchr(dll,L'\\');if(!leaf)return TRUE;leaf[1]=0;
 const auto coop=GetModuleHandleW(L"nrsc.dll");
 if(coop&&GetModuleFileNameW(coop,seamless,32768)){
  wchar_t* q=wcsrchr(seamless,L'\\');if(q){q[1]=0;wcscat_s(seamless,L"nrsc_settings.ini");GetPrivateProfileStringW(L"SAVE",L"save_file_extension",L"",lane,128,seamless);}
 }
 bool safe=lane[0]!=0;
 for(const wchar_t* p=lane;*p;++p)if(!((*p>=L'a'&&*p<=L'z')||(*p>=L'A'&&*p<=L'Z')||(*p>=L'0'&&*p<=L'9')))safe=false;
 if(!safe)wcscpy_s(lane,L"local");
 wchar_t target[32768]{};if(swprintf_s(target,L"%sExecutorVariant-%s.choice",dll,lane)>0)store.SetPath(target);
 return TRUE;
}
inline U32 Read() noexcept {InitOnceExecuteOnce(&once,Initialize,nullptr,nullptr);return static_cast<U32>(store.Read());}
inline bool Write(bool enabled) noexcept {InitOnceExecuteOnce(&once,Initialize,nullptr,nullptr);return store.Write(enabled);}
}
