#pragma once
// A thread snapshot is not a lease: a recorded startup thread can exit before OpenThread.
// Skip only a confirmed exited thread or a reused ID which no longer belongs to this process.
// The handle must have SYNCHRONIZE. Exit code 259 is legal and is not proof of liveness.
bool ThreadHandleHasExited(HANDLE h) noexcept {return WaitForSingleObject(h,0)==WAIT_OBJECT_0;}
bool ThreadSnapshotComplete(DWORD error) noexcept {return error==ERROR_NO_MORE_FILES;}
bool IsConfirmedExitedThread(DWORD id) noexcept {
 HANDLE h=OpenThread(THREAD_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,id);
 if(!h)return GetLastError()==ERROR_INVALID_PARAMETER;
 const DWORD owner=GetProcessIdOfThread(h);const bool gone=(owner&&owner!=GetCurrentProcessId())||WaitForSingleObject(h,0)==WAIT_OBJECT_0;
 CloseHandle(h);return gone;
}

#ifdef NATIVE_SELFTEST
int ThreadEnrollmentFixtures(){
 unsigned checks=0;
 if(!ThreadSnapshotComplete(ERROR_NO_MORE_FILES)||ThreadSnapshotComplete(ERROR_SUCCESS)||ThreadSnapshotComplete(ERROR_BAD_LENGTH))return 1;
 checks+=3;
 HANDLE live=OpenThread(THREAD_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,GetCurrentThreadId());
 if(!live)return 2;const bool liveExited=ThreadHandleHasExited(live);CloseHandle(live);if(liveExited)return 3;++checks;
 HANDLE exited=CreateThread(nullptr,0,[](LPVOID)->DWORD{return STILL_ACTIVE;},nullptr,0,nullptr);
 if(!exited)return 4;const DWORD waited=WaitForSingleObject(exited,5000);const bool confirmed=ThreadHandleHasExited(exited);CloseHandle(exited);
 if(waited!=WAIT_OBJECT_0||!confirmed)return 5;++checks;
 printf("THREAD_ENROLLMENT_PASS|checks=%u|exit_259_not_live|complete_snapshot_required|NOT_GAMEPLAY\n",checks);return 0;
}
#endif
