#include "log.hpp"
#include "transport_diag.hpp"

namespace revenantfix::internal {

namespace {

bool IsHighFrequencyDiagnostic(const char* format) {
  if (format == nullptr) return false;
  // Keep actionable reconnect results even when high-frequency traces are off.
  if (std::strstr(format, "edge=member_status") || std::strstr(format, "timed_out") ||
      std::strstr(format, "outcome=failed") || std::strstr(format, "outcome=rejected") ||
      std::strstr(format, "outcome=confirmed") || std::strstr(format, "edge=promoted")) return false;
  // : logging is on by default, so the rejoin steps themselves
  // (title preflight/search, expedition probe, friend admission, return
  // trace, branch trees) are no longer hidden; the per-format throttle in
  // VLog bounds them.  Only the per-frame state/identity traces stay off.
  constexpr const char* kPrefixes[] = {
      "BHRC_STATE_TRACE", "BHRC_EFFECT_TRACE", "BHRC_RUNE_TRACE",
      "BHRC_NAME_TRACE", "BHRC_PGD_", "BHRC record_roster_",
      "BHRC transport_identity_", "record_cache_",
      "identity_", "BHRC full_pgd_"};
  for (const char* prefix : kPrefixes) {
    const char* unprefixed = std::strncmp(format, "BHRC ", 5) == 0 ? format + 5 : format;
    if (std::strncmp(format, prefix, std::strlen(prefix)) == 0 ||
        std::strncmp(unprefixed, prefix, std::strlen(prefix)) == 0) {
      return true;
    }
  }
  return false;
}

// Async writer (reconnect logs on by default).  Game threads
// only format a line and copy it into the pending buffer; one writer thread
// does every WriteFile, rotation and FlushFileBuffers.  Bytes already handed
// to WriteFile sit in the OS cache and reach the file even if the game then
// crashes, so a crash loses at most the last kLogWriterIntervalMs.
constexpr size_t kLogPendingBytes = 1u << 20;
constexpr DWORD kLogWriterIntervalMs = 200;
constexpr ULONGLONG kLogDiskFlushIntervalMs = 10000;
constexpr LONGLONG kMaxLogBytes = 8 * 1024 * 1024;

SRWLOCK g_log_pending_lock = SRWLOCK_INIT;  // memcpy only
SRWLOCK g_log_drain_lock = SRWLOCK_INIT;    // one drainer at a time
char* g_log_pending = nullptr;
char* g_log_spare = nullptr;
size_t g_log_pending_used = 0;
uint64_t g_log_pending_dropped_lines = 0;
bool g_log_pending_disk_flush = false;
HANDLE g_log_writer_wake = nullptr;
HANDLE g_log_writer_thread = nullptr;
volatile LONG g_log_writer_stop = 0;
LONGLONG g_log_size = 0;                    // guarded by g_log_lock
ULONGLONG g_log_last_disk_flush_ms = 0;     // guarded by g_log_lock

// Caller holds g_log_lock.
void RotateLogLocked() {
  CloseHandle(g_log);
  g_log = INVALID_HANDLE_VALUE;
  OpenLog();  // The log lock is already held; OpenLog never acquires it.
}

// Caller holds g_log_lock.  A batch that fits in one file starts a fresh
// file instead of splitting a line; only an oversized write is cut at 8 MiB.
void WriteLogBytesLocked(const char* data, size_t size) {
  if (data == nullptr || size == 0 || g_log == INVALID_HANDLE_VALUE) return;
  if (g_log_size > 0 && size <= static_cast<size_t>(kMaxLogBytes) &&
      g_log_size + static_cast<LONGLONG>(size) > kMaxLogBytes) {
    RotateLogLocked();
    if (g_log == INVALID_HANDLE_VALUE) return;
  }
  while (size > 0) {
    if (g_log_size >= kMaxLogBytes) {
      RotateLogLocked();
      if (g_log == INVALID_HANDLE_VALUE) return;
    }
    const size_t room = static_cast<size_t>(kMaxLogBytes - g_log_size);
    const DWORD chunk = static_cast<DWORD>(size < room ? size : room);
    DWORD written = 0;
    if (!WriteFile(g_log, data, chunk, &written, nullptr) || written == 0) return;
    data += written;
    size -= written;
    g_log_size += written;
  }
}

int FormatLogPrefix(char* buffer, size_t capacity, LogLevel level) {
  SYSTEMTIME time{};
  GetLocalTime(&time);
  return std::snprintf(
      buffer, capacity, "%04u-%02u-%02u %02u:%02u:%02u.%03u [%s] [tid=%lu] ",
      time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute,
      time.wSecond, time.wMilliseconds, LogLevelName(level),
      GetCurrentThreadId());
}

// RF_SOLO must work even when OpenLog never opens the general RF log.
// Keep the producer lock out of all file operations and wait only in tests.
constexpr size_t kSoloLimit = 512 * 1024;
constexpr size_t kSoloCapacity = 128 * 1024;
SRWLOCK soloQueueLock = SRWLOCK_INIT;
char soloBuffers[2][kSoloCapacity + 1]{};
size_t soloUsed{};
unsigned soloFront{};
bool soloRunning{};
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
CONDITION_VARIABLE soloIdle = CONDITION_VARIABLE_INIT;
#endif

void AppendSolo(const char* bytes, size_t count) {
  if (!g_dll_dir[0]) return;
  wchar_t path[MAX_PATH+32]{}, previous[MAX_PATH+32]{};
  BuildDllSidecarPath(L"ExpeditionSolo.log",path,_countof(path));
  BuildDllSidecarPath(L"ExpeditionSolo.1.log",previous,_countof(previous));
  auto open=[&]() {
    return CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
  };
  HANDLE file=open();
  if (file==INVALID_HANDLE_VALUE) return;
  LARGE_INTEGER end{};
  if (!SetFilePointerEx(file,{},&end,FILE_END)) { CloseHandle(file); return; }
  while (count) {
    const auto lf=static_cast<const char*>(std::memchr(bytes,'\n',count));
    if (!lf) break;
    const auto length=static_cast<DWORD>(lf-bytes+1);
    if (end.QuadPart+length>static_cast<LONGLONG>(kSoloLimit)) {
      CloseHandle(file);
      if (!MoveFileExW(path,previous,MOVEFILE_REPLACE_EXISTING)) return;
      file=open();
      if (file==INVALID_HANDLE_VALUE) return;
      end.QuadPart=0;
    }
    DWORD written{};
    if (!WriteFile(file,bytes,length,&written,nullptr) || written!=length) break;
    bytes+=length;
    count-=length;
    end.QuadPart+=length;
  }
  CloseHandle(file);
}

void CALLBACK SoloWriter(PTP_CALLBACK_INSTANCE,void*) {
  for (;;) {
    AcquireSRWLockExclusive(&soloQueueLock);
    const size_t count=soloUsed;
    if (!count) {
      soloRunning=false;
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
      WakeAllConditionVariable(&soloIdle);
#endif
      ReleaseSRWLockExclusive(&soloQueueLock);
      return;
    }
    char* const batch=soloBuffers[soloFront];
    soloFront^=1;
    soloUsed=0;
    ReleaseSRWLockExclusive(&soloQueueLock);
    batch[count]='\0';
    // The general logger can fall back to synchronous I/O. Mirror on this
    // worker too, using the original local timestamp and producer thread ID.
    LogRaw(batch,false);
    // Two local clients can share a DLL directory. Serialize size + rename
    // across them without creating any extra file in the diagnostic folder.
    HANDLE gate=CreateMutexW(nullptr,FALSE,L"Local\\EldenNR_RF_ExpeditionSolo_v1");
    if (!gate) continue;
    const DWORD acquired=WaitForSingleObject(gate,2000);
    if (acquired==WAIT_OBJECT_0 || acquired==WAIT_ABANDONED) {
      AppendSolo(batch,count);
      ReleaseMutex(gate);
    }
    CloseHandle(gate);
  }
}

void QueueSolo(const char* line) {
  const auto length=std::strlen(line);
  AcquireSRWLockExclusive(&soloQueueLock);
  if (length<=kSoloCapacity-soloUsed) {
    std::memcpy(soloBuffers[soloFront]+soloUsed,line,length);
    soloUsed+=length;
  }
  if (!soloRunning && soloUsed) {
    TP_CALLBACK_ENVIRON env{};
    InitializeThreadpoolEnvironment(&env);
    if (g_module) SetThreadpoolCallbackLibrary(&env,g_module);
    soloRunning=TrySubmitThreadpoolCallback(SoloWriter,nullptr,&env)!=FALSE;
    DestroyThreadpoolEnvironment(&env);
  }
  ReleaseSRWLockExclusive(&soloQueueLock);
}

// final_drain: shutdown path inside DllMain.  Never block there: a lock may
// belong to a thread the process already terminated.
void DrainLogPending(bool final_drain) {
  if (final_drain) {
    if (!TryAcquireSRWLockExclusive(&g_log_drain_lock)) return;
  } else {
    AcquireSRWLockExclusive(&g_log_drain_lock);
  }
  char* batch = nullptr;
  size_t batch_size = 0;
  uint64_t dropped = 0;
  bool disk_flush = false;
  bool pending_locked = true;
  if (final_drain) {
    pending_locked = TryAcquireSRWLockExclusive(&g_log_pending_lock) != 0;
  } else {
    AcquireSRWLockExclusive(&g_log_pending_lock);
  }
  if (pending_locked) {
    if (g_log_pending != nullptr && g_log_pending_used != 0 &&
        g_log_spare != nullptr) {
      batch = g_log_pending;
      batch_size = g_log_pending_used;
      g_log_pending = g_log_spare;
      g_log_spare = nullptr;
      g_log_pending_used = 0;
    }
    dropped = g_log_pending_dropped_lines;
    g_log_pending_dropped_lines = 0;
    disk_flush = g_log_pending_disk_flush;
    g_log_pending_disk_flush = false;
    ReleaseSRWLockExclusive(&g_log_pending_lock);
  }

  bool file_locked = false;
  if (g_log_lock_initialized) {
    if (final_drain) {
      file_locked = TryEnterCriticalSection(&g_log_lock) != 0;
    } else {
      EnterCriticalSection(&g_log_lock);
      file_locked = true;
    }
  }
  if (file_locked) {
    WriteLogBytesLocked(batch, batch_size);
    if (dropped != 0) {
      char notice[256]{};
      const int prefix = FormatLogPrefix(notice, sizeof(notice), LogLevel::Warn);
      if (prefix > 0 && prefix < static_cast<int>(sizeof(notice))) {
        const int body = std::snprintf(notice + prefix, sizeof(notice) - prefix,
            "BHRC log_queue_full droppedLines=%llu pendingBytes=%llu\r\n",
            static_cast<unsigned long long>(dropped),
            static_cast<unsigned long long>(kLogPendingBytes));
        if (body > 0) WriteLogBytesLocked(notice, std::strlen(notice));
      }
    }
    const ULONGLONG now = GetTickCount64();
    if (g_log != INVALID_HANDLE_VALUE &&
        (final_drain || (disk_flush &&
            now - g_log_last_disk_flush_ms >= kLogDiskFlushIntervalMs))) {
      FlushFileBuffers(g_log);
      g_log_last_disk_flush_ms = now;
    }
    LeaveCriticalSection(&g_log_lock);
  }

  if (batch != nullptr) {
    // Hand the drained buffer back; only this drainer can touch the spare.
    if (final_drain) {
      if (TryAcquireSRWLockExclusive(&g_log_pending_lock)) {
        g_log_spare = batch;
        ReleaseSRWLockExclusive(&g_log_pending_lock);
      }
    } else {
      AcquireSRWLockExclusive(&g_log_pending_lock);
      g_log_spare = batch;
      ReleaseSRWLockExclusive(&g_log_pending_lock);
    }
  }
  ReleaseSRWLockExclusive(&g_log_drain_lock);
}

DWORD WINAPI LogWriterThread(void*) {
  while (InterlockedCompareExchange(&g_log_writer_stop, 0, 0) == 0) {
    WaitForSingleObject(g_log_writer_wake, kLogWriterIntervalMs);
    DrainLogPending(false);
  }
  return 0;
}

// Called by OpenLog on the RF worker thread (never from DllMain).
void StartLogWriterOnce() {
  static volatile LONG s_started = 0;
  if (g_log == INVALID_HANDLE_VALUE) return;
  if (InterlockedCompareExchange(&s_started, 1, 0) != 0) return;
  char* const front = static_cast<char*>(HeapAlloc(GetProcessHeap(), 0, kLogPendingBytes));
  char* const back = static_cast<char*>(HeapAlloc(GetProcessHeap(), 0, kLogPendingBytes));
  HANDLE const wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (front == nullptr || back == nullptr || wake == nullptr) {
    if (front != nullptr) HeapFree(GetProcessHeap(), 0, front);
    if (back != nullptr) HeapFree(GetProcessHeap(), 0, back);
    if (wake != nullptr) CloseHandle(wake);
    return;  // LogRaw keeps the synchronous path (no disk flush).
  }
  g_log_writer_wake = wake;
  AcquireSRWLockExclusive(&g_log_pending_lock);
  g_log_pending = front;
  g_log_spare = back;
  g_log_pending_used = 0;
  ReleaseSRWLockExclusive(&g_log_pending_lock);
  HANDLE const thread = CreateThread(nullptr, 0, LogWriterThread, nullptr, 0, nullptr);
  if (thread == nullptr) {
    AcquireSRWLockExclusive(&g_log_pending_lock);
    g_log_pending = nullptr;
    g_log_spare = nullptr;
    ReleaseSRWLockExclusive(&g_log_pending_lock);
    HeapFree(GetProcessHeap(), 0, front);
    HeapFree(GetProcessHeap(), 0, back);
    g_log_writer_wake = nullptr;
    CloseHandle(wake);
    return;
  }
  g_log_writer_thread = thread;
}

// Same format string: at most kLogFormatBurst Info lines per window.
constexpr uint32_t kLogFormatBurst = 30;
constexpr ULONGLONG kLogFormatWindowMs = 10000;
constexpr size_t kLogFormatSlots = 512;
struct LogFormatSlot {
  const char* format = nullptr;
  ULONGLONG window_start_ms = 0;
  uint32_t count = 0;
  uint64_t suppressed = 0;
};
SRWLOCK g_log_format_lock = SRWLOCK_INIT;
LogFormatSlot g_log_format_slots[kLogFormatSlots]{};

bool AdmitWindow(LogFormatSlot& slot, ULONGLONG now, uint64_t* suppressed_out) {
  if (now - slot.window_start_ms >= kLogFormatWindowMs) {
    *suppressed_out = slot.suppressed;
    slot.suppressed = 0;
    slot.count = 0;
    slot.window_start_ms = now;
  }
  if (slot.count < kLogFormatBurst) {
    ++slot.count;
    return true;
  }
  ++slot.suppressed;
  return false;
}

bool AdmitInfoFormat(const char* format, uint64_t* suppressed_out) {
  *suppressed_out = 0;
  const uint64_t key = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(format));
  const size_t start = static_cast<size_t>(
      ((key >> 3) * 0x9E3779B97F4A7C15ull) >> 55) & (kLogFormatSlots - 1);
  const ULONGLONG now = GetTickCount64();
  bool admit = true;
  AcquireSRWLockExclusive(&g_log_format_lock);
  for (size_t probe = 0; probe < 16; ++probe) {
    LogFormatSlot& slot = g_log_format_slots[(start + probe) & (kLogFormatSlots - 1)];
    if (slot.format != nullptr && slot.format != format) continue;
    if (slot.format == nullptr) {
      slot.format = format;
      slot.window_start_ms = now;
    }
    admit = AdmitWindow(slot, now, suppressed_out);
    break;  // a crowded table admits everything rather than guessing
  }
  ReleaseSRWLockExclusive(&g_log_format_lock);
  return admit;
}

}  // namespace

// Original src/dllmain.cpp:4495
void LogRaw(const char* text, bool flush_immediately) {
  if (!g_config.enable_logging || text == nullptr) return;
  // OutputDebugString goes through a global mutex and any attached
  // listener; keep it for diagnostic sessions only.
  if (g_config.show_detailed_logs) OutputDebugStringA(text);
  const size_t size = std::strlen(text);
  if (size == 0) return;
  if (size > kLogPendingBytes / 2) {
    // Oversized (never in normal play): keep order, then write in place.
    DrainLogPending(false);
    if (!g_log_lock_initialized) return;
    EnterCriticalSection(&g_log_lock);
    WriteLogBytesLocked(text, size);
    LeaveCriticalSection(&g_log_lock);
    return;
  }

  bool queued = false;
  bool wake = false;
  AcquireSRWLockExclusive(&g_log_pending_lock);
  if (g_log_pending != nullptr) {
    if (g_log_pending_used + size <= kLogPendingBytes) {
      std::memcpy(g_log_pending + g_log_pending_used, text, size);
      g_log_pending_used += size;
      wake = g_log_pending_used >= kLogPendingBytes / 2;
    } else {
      ++g_log_pending_dropped_lines;
      wake = true;
    }
    if (flush_immediately) {
      g_log_pending_disk_flush = true;
      wake = true;
    }
    queued = true;
  }
  ReleaseSRWLockExclusive(&g_log_pending_lock);
  if (queued) {
    if (wake && g_log_writer_wake != nullptr) SetEvent(g_log_writer_wake);
    return;
  }

  // No writer thread (allocation failed or before start-up): write in place,
  // without the per-second disk flush that used to stall game threads.
  if (!g_log_lock_initialized) return;
  EnterCriticalSection(&g_log_lock);
  WriteLogBytesLocked(text, size);
  LeaveCriticalSection(&g_log_lock);
}

void DrainLogQueue() {
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
  AcquireSRWLockExclusive(&soloQueueLock);
  while (soloRunning) {
    if (!SleepConditionVariableSRW(&soloIdle,&soloQueueLock,10000,0)) std::abort();
  }
  ReleaseSRWLockExclusive(&soloQueueLock);
#endif
  DrainLogPending(false);
}

void ShutdownLogWriter() {
  InterlockedExchange(&g_log_writer_stop, 1);
  if (g_log_writer_wake != nullptr) SetEvent(g_log_writer_wake);
  // Do not wait for the writer under the loader lock; drain what is pending.
  DrainLogPending(true);
}


// Original src/dllmain.cpp:4540
const char* LogLevelName(LogLevel level) {
  switch (level) {
    case LogLevel::Info:
      return "INFO ";
    case LogLevel::Warn:
      return "WARN ";
    case LogLevel::Error:
      return "ERROR";
  }
  return "INFO ";
}


static void WriteLogLine(LogLevel level, const char* format, va_list args, bool solo=false) {
  char buffer[4096]{};

  const int prefix_len = FormatLogPrefix(buffer, sizeof(buffer), level);

  if (prefix_len < 0 || prefix_len >= static_cast<int>(sizeof(buffer))) {
    return;
  }

  const int body_capacity = static_cast<int>(sizeof(buffer)) - prefix_len;
  const int body_len = std::vsnprintf(buffer + prefix_len, body_capacity, format, args);

  if (body_len < 0) {
    strcpy_s(buffer + prefix_len, sizeof(buffer) - prefix_len, "<format_error>");
  } else if (body_len >= body_capacity) {
    strncat_s(buffer, " <truncated>", _TRUNCATE);
  }

  strncat_s(buffer, "\r\n", _TRUNCATE);
  if (solo) QueueSolo(buffer);
  else LogRaw(buffer, level == LogLevel::Error);
}

void LogSolo(const char* format, ...) {
  const DWORD saved=GetLastError();
  va_list args;
  va_start(args,format);
  WriteLogLine(LogLevel::Info,format,args,true);
  va_end(args);
  SetLastError(saved);
}

// A noisy connection must not consume a different peer's or event's budget.
// Keep this bounded and separate from the per-format table on the hot paths.
void transport_diag::LogPeer(Event event, uint64_t peer, LogLevel level, const char* format, ...) {
  if (!g_config.enable_logging) return;
  struct Entry { Event event; uint64_t peer; LogFormatSlot window; };
  static Entry entries[64]{};
  static SRWLOCK lock = SRWLOCK_INIT;
  const auto now = GetTickCount64();
  uint64_t suppressed = 0;
  AcquireSRWLockExclusive(&lock);
  Entry* found = &entries[0];
  for (auto& entry : entries) {
    if (!entry.window.format || (entry.peer == peer && entry.event == event)) {
      found = &entry;
      break;
    }
    if (entry.window.window_start_ms < found->window.window_start_ms) found = &entry;
  }
  if (!found->window.format || found->peer != peer || found->event != event) {
    *found = {event, peer, {format, now}};
  }
  const bool admit = AdmitWindow(found->window, now, &suppressed);
  ReleaseSRWLockExclusive(&lock);
  if (!admit) return;
  if (suppressed) {
    Log("BHRC log_throttled suppressed=%llu windowMs=%llu burst=%u peerKey=%016llx event=%u format=%.96s",
        suppressed, kLogFormatWindowMs, kLogFormatBurst, peer, static_cast<unsigned>(event), format);
  }
  va_list args;
  va_start(args, format);
  WriteLogLine(level, format, args);
  va_end(args);
}

// Original src/dllmain.cpp:4552
void VLog(LogLevel level, const char* format, va_list args) {
  if (!g_config.enable_logging || format == nullptr) return;
  if (level == LogLevel::Info && !g_config.show_detailed_logs &&
      IsHighFrequencyDiagnostic(format)) {
    return;
  }
  uint64_t throttled_before = 0;
  if (level == LogLevel::Info && !g_config.show_detailed_logs &&
      !AdmitInfoFormat(format, &throttled_before)) {
    return;
  }
  if (throttled_before != 0) {
    // The window that just closed dropped lines of this format.
    Log("BHRC log_throttled suppressed=%llu windowMs=%llu burst=%u format=%.96s",
        static_cast<unsigned long long>(throttled_before),
        static_cast<unsigned long long>(kLogFormatWindowMs), kLogFormatBurst,
        format);
  }
  WriteLogLine(level, format, args);
}


// Original src/dllmain.cpp:4588
void Log(const char* format, ...) {
  va_list args;
  va_start(args, format);
  VLog(LogLevel::Info, format, args);
  va_end(args);
}


// Original src/dllmain.cpp:4595
void LogWarn(const char* format, ...) {
  va_list args;
  va_start(args, format);
  VLog(LogLevel::Warn, format, args);
  va_end(args);
}


// Original src/dllmain.cpp:4602
void LogError(const char* format, ...) {
  va_list args;
  va_start(args, format);
  VLog(LogLevel::Error, format, args);
  va_end(args);
}


// Original src/dllmain.cpp:4609
const char* SehExceptionName(DWORD code) {
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
      return "EXCEPTION_ACCESS_VIOLATION";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
      return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
    case EXCEPTION_BREAKPOINT:
      return "EXCEPTION_BREAKPOINT";
    case EXCEPTION_DATATYPE_MISALIGNMENT:
      return "EXCEPTION_DATATYPE_MISALIGNMENT";
    case EXCEPTION_FLT_DENORMAL_OPERAND:
      return "EXCEPTION_FLT_DENORMAL_OPERAND";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:
      return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
    case EXCEPTION_FLT_INEXACT_RESULT:
      return "EXCEPTION_FLT_INEXACT_RESULT";
    case EXCEPTION_FLT_INVALID_OPERATION:
      return "EXCEPTION_FLT_INVALID_OPERATION";
    case EXCEPTION_FLT_OVERFLOW:
      return "EXCEPTION_FLT_OVERFLOW";
    case EXCEPTION_FLT_STACK_CHECK:
      return "EXCEPTION_FLT_STACK_CHECK";
    case EXCEPTION_FLT_UNDERFLOW:
      return "EXCEPTION_FLT_UNDERFLOW";
    case EXCEPTION_ILLEGAL_INSTRUCTION:
      return "EXCEPTION_ILLEGAL_INSTRUCTION";
    case EXCEPTION_IN_PAGE_ERROR:
      return "EXCEPTION_IN_PAGE_ERROR";
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
      return "EXCEPTION_INT_DIVIDE_BY_ZERO";
    case EXCEPTION_INT_OVERFLOW:
      return "EXCEPTION_INT_OVERFLOW";
    case EXCEPTION_INVALID_DISPOSITION:
      return "EXCEPTION_INVALID_DISPOSITION";
    case EXCEPTION_NONCONTINUABLE_EXCEPTION:
      return "EXCEPTION_NONCONTINUABLE_EXCEPTION";
    case EXCEPTION_PRIV_INSTRUCTION:
      return "EXCEPTION_PRIV_INSTRUCTION";
    case EXCEPTION_SINGLE_STEP:
      return "EXCEPTION_SINGLE_STEP";
    case EXCEPTION_STACK_OVERFLOW:
      return "EXCEPTION_STACK_OVERFLOW";
  }
  return "UNKNOWN_SEH_EXCEPTION";
}


// Original src/dllmain.cpp:4655
const char* AccessViolationOperationName(ULONG_PTR operation) {
  switch (operation) {
    case 0:
      return "read";
    case 1:
      return "write";
    case 8:
      return "execute";
  }
  return "unknown";
}


// Original src/dllmain.cpp:4667
int LogSehException(const char* where, EXCEPTION_POINTERS* info) {
  const char* label = where != nullptr ? where : "<unknown>";
  if (info == nullptr || info->ExceptionRecord == nullptr) {
    LogError("%s exception details_unavailable", label);
    return EXCEPTION_EXECUTE_HANDLER;
  }

  const EXCEPTION_RECORD* record = info->ExceptionRecord;
  LogError(
      "%s exception code=0x%08lx name=%s address=%p flags=0x%08lx params=%lu",
      label,
      record->ExceptionCode,
      SehExceptionName(record->ExceptionCode),
      record->ExceptionAddress,
      record->ExceptionFlags,
      record->NumberParameters);

  if ((record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION ||
       record->ExceptionCode == EXCEPTION_IN_PAGE_ERROR) &&
      record->NumberParameters >= 2) {
    LogError(
        "%s memory_fault operation=%llu(%s) target=%p",
        label,
        static_cast<unsigned long long>(record->ExceptionInformation[0]),
        AccessViolationOperationName(record->ExceptionInformation[0]),
        reinterpret_cast<void*>(record->ExceptionInformation[1]));
  }

#if defined(_M_X64)
  if (info->ContextRecord != nullptr) {
    const CONTEXT* ctx = info->ContextRecord;
    LogError(
        "%s context rip=%p rsp=%p rbp=%p rax=%p rbx=%p rcx=%p rdx=%p r8=%p r9=%p r10=%p r11=%p",
        label,
        reinterpret_cast<void*>(ctx->Rip),
        reinterpret_cast<void*>(ctx->Rsp),
        reinterpret_cast<void*>(ctx->Rbp),
        reinterpret_cast<void*>(ctx->Rax),
        reinterpret_cast<void*>(ctx->Rbx),
        reinterpret_cast<void*>(ctx->Rcx),
        reinterpret_cast<void*>(ctx->Rdx),
        reinterpret_cast<void*>(ctx->R8),
        reinterpret_cast<void*>(ctx->R9),
        reinterpret_cast<void*>(ctx->R10),
        reinterpret_cast<void*>(ctx->R11));
  }
#endif

  return EXCEPTION_EXECUTE_HANDLER;
}


// Original src/dllmain.cpp:4718
bool InitializeRevenantDirectory() {
  wchar_t path[MAX_PATH]{};
  const DWORD count = GetModuleFileNameW(g_module, path, MAX_PATH);
  if (!count || count >= MAX_PATH) return false;
  wchar_t* slash = std::wcsrchr(path, L'\\');
  if (!slash) return false;
  *(slash + 1) = L'\0';
  return wcscpy_s(g_dll_dir, path) == 0;
}

void LogWarnThrottled(const char* category, const char* format, ...) {
  if (!g_config.enable_logging || !category || !format) return;
  struct Slot { const char* category = nullptr; uint64_t last_ms = 0; uint64_t suppressed = 0; };
  static Slot slots[16]{};
  static SRWLOCK lock = SRWLOCK_INIT;
  const auto now = GetTickCount64();
  uint64_t suppressed = 0;
  bool emit = true;
  AcquireSRWLockExclusive(&lock);
  Slot* found = nullptr;
  for (auto& slot : slots) {
    if (slot.category && std::strcmp(slot.category, category) == 0) { found = &slot; break; }
    if (!slot.category && !found) found = &slot;
  }
  if (found) {
    if (found->category && now >= found->last_ms && now - found->last_ms < 30000) {
      ++found->suppressed;
      emit = false;
    } else {
      suppressed = found->suppressed;
      *found = {category, now, 0};
    }
  }
  ReleaseSRWLockExclusive(&lock);
  if (!emit) return;
  va_list args;
  va_start(args, format);
  VLog(LogLevel::Warn, format, args);
  va_end(args);
  if (suppressed) Log("BHRC log_repeat category=%s suppressed=%llu windowMs=30000", category,
      static_cast<unsigned long long>(suppressed));
}

void OpenLog() {
  if (!g_config.enable_logging) return;  // Do not create, rotate or delete logs while off.
  if (g_dll_dir[0] == L'\0' && !InitializeRevenantDirectory()) return;
  wchar_t path[MAX_PATH]{};
  BuildDllSidecarPath(L"RevenantFix.log", path, MAX_PATH);
  constexpr int kLogHistoryCount = 5;
  for (int index = kLogHistoryCount; index >= 1; --index) {
    wchar_t from[MAX_PATH]{}, to[MAX_PATH]{};
    if (index == 1) wcscpy_s(from, path);
    else swprintf_s(from, L"%sRevenantFix.%d.log", g_dll_dir, index - 1);
    swprintf_s(to, L"%sRevenantFix.%d.log", g_dll_dir, index);
    if (GetFileAttributesW(from) != INVALID_FILE_ATTRIBUTES &&
        !MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING)) return;
  }
  g_log = CreateFileW(path, GENERIC_WRITE,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  g_log_size = 0;
  StartLogWriterOnce();  // first open only; rotation reuses the writer
}


}  // namespace revenantfix::internal
