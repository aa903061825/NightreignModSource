// Inside Install(), after the final relay page is RX. This prepared plan is
// reused; optional Prepare calls and observer registrations are never replayed.
std::vector<DWORD> oldProtect(patches.size());
bool ok=false;
for(unsigned attempt=1;attempt<=3;++attempt){
    std::vector<HANDLE> threads;threads.reserve(256);
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
    if(snapshot==INVALID_HANDLE_VALUE){Log("INSTALL_ENROLL_DETAIL|stage=snapshot|error=%lu|attempt=%u|no_patch=1",GetLastError(),attempt);if(attempt<3)Sleep(100);continue;}
    THREADENTRY32 entry{sizeof(entry)};
    if(!Thread32First(snapshot,&entry)){const DWORD error=GetLastError();CloseHandle(snapshot);Log("INSTALL_ENROLL_DETAIL|stage=first|error=%lu|attempt=%u|no_patch=1",error,attempt);if(attempt<3)Sleep(100);continue;}
    bool enrolled=true;
    do{
        if(entry.th32OwnerProcessID!=GetCurrentProcessId()||entry.th32ThreadID==GetCurrentThreadId())continue;
        auto h=OpenThread(THREAD_SUSPEND_RESUME|THREAD_GET_CONTEXT|THREAD_QUERY_INFORMATION|SYNCHRONIZE,FALSE,entry.th32ThreadID);
        if(!h){
            const DWORD error=GetLastError();
            if(IsConfirmedExitedThread(entry.th32ThreadID)){Log("INSTALL_THREAD_EXIT_RACE|thread=%lu|error=%lu|confirmed_dead=1",entry.th32ThreadID,error);continue;}
            Log("INSTALL_REJECT|cannot_quiesce_live_thread|thread=%lu|error=%lu",entry.th32ThreadID,error);enrolled=false;break;
        }
        // A snapshot ID can be recycled before OpenThread succeeds. Never suspend a foreign process.
        const DWORD owner=GetProcessIdOfThread(h);
        if(owner!=GetCurrentProcessId()){
            const DWORD error=owner?ERROR_SUCCESS:GetLastError();CloseHandle(h);
            if(owner){Log("INSTALL_THREAD_ID_REUSED|thread=%lu|owner=%lu|foreign_thread_not_suspended=1",entry.th32ThreadID,owner);continue;}
            Log("INSTALL_ENROLL_DETAIL|stage=owner_query|thread=%lu|error=%lu|attempt=%u|no_patch=1",entry.th32ThreadID,error,attempt);enrolled=false;break;
        }
        threads.push_back(h);
    }while(Thread32Next(snapshot,&entry));
    // FALSE is only normal termination with ERROR_NO_MORE_FILES. An incomplete
    // snapshot cannot establish quiescence, even if all acquired handles pause.
    if(enrolled){const DWORD error=GetLastError();if(!ThreadSnapshotComplete(error)){
        Log("INSTALL_ENROLL_DETAIL|stage=next|error=%lu|attempt=%u|no_patch=1",error,attempt);enrolled=false;
    }}
    CloseHandle(snapshot);
    if(!enrolled){for(auto t:threads)CloseHandle(t);if(attempt<3)Sleep(100);continue;}
    std::vector<HANDLE> suspended;suspended.reserve(threads.size());
    DWORD quiesceError=0,quiesceThread=0;const char* quiesceStage="none";
    bool quiesced=true,ipWindow=false;
    for(auto t:threads){
        if(ThreadHandleHasExited(t))continue;
        if(SuspendThread(t)==DWORD(-1)){
            const auto error=GetLastError();if(ThreadHandleHasExited(t))continue;
            quiesceError=error;quiesceThread=GetThreadId(t);quiesceStage="suspend_live_thread";quiesced=false;break;
        }
        suspended.push_back(t);CONTEXT ctx{};ctx.ContextFlags=CONTEXT_CONTROL;
        if(!GetThreadContext(t,&ctx)){
            const auto error=GetLastError();if(ThreadHandleHasExited(t))continue;
            quiesceError=error;quiesceThread=GetThreadId(t);quiesceStage="context_live_thread";quiesced=false;break;
        }
        for(const auto& p:patches)if(ctx.Rip>=p.address&&ctx.Rip<p.address+p.before.size()){
            quiesced=false;ipWindow=true;quiesceThread=GetThreadId(t);quiesceStage="instruction_pointer_in_patch";break;
        }
        if(!quiesced)break;
    }
    abyss_core_install::Failure patchFailure{};
    abyss_core_install::Result committed{};
    bool retry=false;
    if(quiesced){
        committed=abyss_core_install::Commit(patches,vtableSlot,imageBase+abi::menuUpdateRva,
            reinterpret_cast<UP>(&UpdateHook),oldProtect,patchFailure);
        ok=committed.committed;
        retry=committed.retryable;
        if(ok){
            originalUpdate=reinterpret_cast<UpdateFn>(imageBase+abi::menuUpdateRva);
            sixPlayerNrscBase=nrsc;localSlotLimit.store(nrsc?6u:3u,std::memory_order_release);
            installed.store(true,std::memory_order_release);
        }
        if(!committed.protectionRestored){faulted.store(true);ok=false;retry=false;}
    }else if(ipWindow||quiesceError!=0){
        // Nothing has been written. Retry only the same prepared plan and only
        // while every original prefix and the vtable still match.
        retry=abyss_core_install::CheckAll(patches,vtableSlot,imageBase+abi::menuUpdateRva,patchFailure);
    }
    // No logger, allocator or sleep is entered while game threads are paused.
    for(auto t:suspended)ResumeThread(t);
    for(auto t:threads)CloseHandle(t);
    abyss_core_install::Report(patchFailure,imageBase,nrsc,&Log);
    if(committed.restoreFailure.kind!=abyss_core_install::FailureKind::None)
        abyss_core_install::Report(committed.restoreFailure,imageBase,nrsc,&Log);
    if(committed.bytesWritten&&!committed.protectionRestored)
        Log("INSTALL_FAULT|committed=1|protection_restore_failed|faulted=1|no_retry");
    if(!quiesced)Log("INSTALL_QUIESCE_DETAIL|stage=%s|thread=%lu|error=%lu|attempt=%u",quiesceStage,quiesceThread,quiesceError,attempt);
    Log("INSTALL_TRANSACTION|attempt=%u|committed=%u|written=%zu|protected=%zu|restored=%u|retryable=%u|same_prepared_plan=1",
        attempt,unsigned(committed.committed),committed.writtenSites,committed.protectedSites,unsigned(committed.protectionRestored),unsigned(retry));
    if(ok||!retry||attempt==3)break;
    Sleep(100);
}
debug_storm::hooked.store(ok&&debugStormPrepared);
debug_rescue::modeHooked.store(ok&&debugRescuePrepared);
debug_marker::hooked.store(ok&&debugMarkerPrepared);
debug_affix_reward::weaponHooked.store(ok&&debugAffixWeaponPrepared);
Log("REWARD_ELIGIBILITY_STATUS_V3|installed=%d|rules=%zu|finite_families=%zu",ok?1:0,reward_eligibility::rules.size(),personal_tier::families.size());
Log("NATIVE_GRANT_BRIDGE_STATUS|core_installed=%d|ingress_ready=%d|reconnect_observer_or_terminal_chain=1",ok?1:0,ok&&nativeGrantPrepared?1:0);
