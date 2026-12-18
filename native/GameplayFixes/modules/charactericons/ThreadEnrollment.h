#pragma once
// A thread snapshot is not a lease: a recorded startup thread can exit before OpenThread.
// Skip only a confirmed exited thread or a reused ID which no longer belongs to this process.
bool ThreadHandleHasExited(HANDLE h) noexcept {DWORD code{};return GetExitCodeThread(h,&code)&&code!=STILL_ACTIVE;}
bool IsConfirmedExitedThread(DWORD id) noexcept {
 HANDLE h=OpenThread(THREAD_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,id);
 if(!h)return GetLastError()==ERROR_INVALID_PARAMETER;
 const DWORD owner=GetProcessIdOfThread(h);const bool gone=(owner&&owner!=GetCurrentProcessId())||WaitForSingleObject(h,0)==WAIT_OBJECT_0;
 CloseHandle(h);return gone;
}
