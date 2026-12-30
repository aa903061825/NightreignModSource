namespace break_window {
struct Guard {
    uintptr_t rva;
    const char* bytes;
    size_t n;
    template<size_t N> constexpr Guard(uintptr_t at,const char (&expected)[N])
        : rva(at),bytes(expected),n(N-1) {}
};
// Hook entries first, followed by the owner query and layout/branch evidence.
constexpr Guard guards[]={
    {0x48d980,"\x48\x8b\xc4\x56\x57\x41\x56\x48\x81\xec\xe0\x00\x00\x00\x41\xf6"},
    {0x48de50,"\x48\x8b\xc4\x48\x89\x58\x10\x57\x48\x81\xec\x60\x03\x00\x00\x0f"},
    {0x509790,"\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x20\x48\x8b\x59\x08\x8b\xfa"},
    {0x42def0,"\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x56\x57\x41\x54\x41\x56"},
    {0x42dde0,"\x40\x56\x48\x83\xec\x20\x48\x83\x3a\x00\x48\x8b\xf1\x74\x53\x48"},
    {0x4da860,"\x48\x89\x5c\x24\x08\x48\x89\x74\x24\x10\x57\x48\x83\xec\x20\x8b"},
    {0x3d3fe0,"\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x30\x48\x8b\xf9\x33\xdb\x89"},
    {0x3d402d,"\xe8\x8e\xca\xa1\x00\x84\xc0"},
    {0x3d4141,"\x48\x8b\xd3\xe8\xe7\x5e\x14\x00\x84\xc0"},
    {0x4d1ea0,"\x48\x8b\x81\xb8\x05\x00\x00\xc3"},
    {0x42c120,"\x48\x8b\x41\x08\xc3"},
    {0x48ddc9,"\xf3\x0f\x11\x46\x10"},
    {0x48ddff,"\xc6\x46\x20\x01\x48\x8b\xce\xe8\x85\x08\x00\x00"},
    {0x48df7e,"\xf3\x0f\x11\x47\x10\xc7\x47\x1c\x0a\xd7\x23\xbc\xc6\x47\x20\x01"},
    {0x5097a5,"\xf7\x43\x68\x03\x00\x0c\x80"},
    {0xea19db,"\x41\x0f\xb6\x88\x63\x01\x00\x00"},
    {0x42df4c,"\xf3\x41\x0f\x59\x4e\x08"},
    {0x42dfb1,"\xf3\x0f\x11\x4b\x1c\x8b\x53\xe4\x03\xd1"},
    {0x42dfd8,"\x89\x43\xe4"},
    {0x42cde8,"\x89\x44\xb3\x64\xe8\x5f\x16\x00\x00\x8b\x4c\xb3\x2c"},
    {0x42e509,"\xf3\x0f\x59\x84\xb7\x9c\x00\x00\x00\xf3\x0f\x58\x84\xb7\x80\x00\x00\x00\xf3\x0f\x2c\xc0\x89\x44\xb7\x2c"},
    {0x42e049,"\x66\x0f\x6e\xc0\x0f\x5b\xc0\xf3\x0f\x59\x43\x70\xf3\x0f\x58\x43\x54\xf3\x0f\x2c\xd0\x89\x13"},
    {0x42d4f2,"\xe8\x99\xc2\x0d\x00\x84\xc0"},
    {0x42d40c,"\xe8\x5f\xf9\xff\xff\x84\xc0"},
    {0x42d7f5,"\xe8\x76\xf5\xff\xff\x84\xc0"},
    {0x3c61c2,"\x8b\x42\x48\x89\x47\x68\xc7\x47\x6c\xff\xff\xff\xff\x8b\x42\x28\x89\x47\x70\x44\x88\x67\x74"},
    {0x4d93e5,"\x41\x8b\x56\x48\x48\x89\x28\x89\x78\x08\x89\x68\x0c\x48\x8b\xc8\xe8\xf6\xc0\x9b\x00"},
    // 3c7fd0 is call-only. RF/Core own the first 19 bytes. Verify the
    // unpatched body, source, call to normal admission and broadcast instead.
    {0x3c7fe3,"\x0f\x28\x05\x66\xba\xf2\x02\x48\x8b\xf1"},
    {0x3c8046,"\x4c\x8b\xc6\xc6\x44\x24\x48"},
    {0x3c807d,"\xe8\x1e\x00\x00\x00"},
    {0x3c8142,"\xf6\x80\x59\x02\x00\x00\x10"},
    {0x3c8a0b,"\xe8\xc0\x2e\x15\x00"},
    {0x3ce4f8,"\x44\x3b\x81\xa0\x03\x00\x00\x0f\x82\xbc\x01\x00\x00"},
    {0x504e80,"\x48\x83\xec\x28\x8b\xc2\x48\x8b\x51\x08\x48\x85\xd2\x74\x0f\x90\x39\x42\x08\x74\x10\x48\x8b\x52\x38\x48\x85\xd2\x75\xf2\x32\xc0\x48\x83\xc4\x28\xc3\x41\xb0\x01\xe8\x03\x67\x00\x00\xb0\x01\x48\x83\xc4\x28\xc3"}
};
// and installed on its own; a mismatch only turns that path off.
constexpr Guard guardPath[]={
    {0x48e090,"\x48\x8b\xc4\x48\x89\x58\x18\x55\x56\x57\x41\x56\x41\x57\x48\x8d"},
    {0x48e152,"\x44\x38\x7f\x20\x0f\x85\x1f\x02\x00\x00"},
    {0x48e1d7,"\xf3\x0f\x11\x47\x10\xc7\x47\x1c\x0a\xd7\x23\xbc\x40\x88\x77\x20"},
    // 4378fc [rdi+2c2]&4: the victim guarded or deflected; its attacker's sa.
    {0x437982,"\x48\x8b\x48\x40\x0f\xb7\xc2\x66\x0f\x6e\xc8\x0f\x5b\xc9\xe8\xfb\x66\x05\x00"}
};
constexpr Guard remotePath[]={
    {0x48e3c0,"\x48\x89\x5c\x24\x18\x57\x48\x83\xec\x50\x0f\x29\x74\x24\x40\x0f"},
    {0x48e468,"\x80\x7f\x20\x00\x0f\x85\x08"},
    {0x48e4e0,"\xc7\x47\x1c\x0a\xd7\x23\xbc\xc6\x47\x20\x01"},
    // 51f040 receive loop: another machine's poise damage for a local enemy.
    {0x51f590,"\x48\x8b\x80\xb8\x01\x00\x00\x48\x8d\x15\xaa\xfc\x6e\x03\x48\x8b\x48\x40\xe8\x19\xee\xf6\xff"}
};
struct Path { const char* name; const Guard* guards; size_t n; };
constexpr Path paths[]={{"guard",guardPath,std::size(guardPath)},{"remote",remotePath,std::size(remotePath)}};
static uintptr_t Mismatch(uintptr_t base,const Path& p) noexcept {
    uintptr_t at=0;
    __try {
        for (size_t i=0;i<p.n;++i) {
            at=p.guards[i].rva;
            if (memcmp(reinterpret_cast<void*>(base+at),p.guards[i].bytes,p.guards[i].n)) return at;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {return at;}
    return 0;
}
static uintptr_t Mismatch(uintptr_t base) noexcept {
    uintptr_t at=0;
    __try {
        for (const auto& g:guards) {
            at=g.rva;
            if (memcmp(reinterpret_cast<void*>(base+at),g.bytes,g.n)) return at;
        }
        at=0x42cd70;
        if (memcmp(reinterpret_cast<void*>(base+at),kNativeAuxGate,sizeof(kNativeAuxGate))) return at;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return at;}
    return 0;
}
#if !defined(LIFECYCLE_TESTS) && defined(AILMENT_RETAIN_ORIGINAL_GATES)
static void Disabled(const char* why,uintptr_t rva,int status=0) {
    char line[160];
    sprintf_s(line,"BREAK_IMMUNITY_DISABLED reason=%s rva=0x%llx status=%d\r\n",why,rva,status);
    Trace(line);
}
static bool Optional(const Path& p,void* hook,void** original) {
    const auto at=p.guards[0].rva;
    const uintptr_t bad=Mismatch(imageBase,p);
    const char* why=bad?"ABI_MISMATCH":nullptr;
    int status=0;
    if (!why && (status=MH_CreateHook(reinterpret_cast<void*>(imageBase+at),hook,original))!=MH_OK) why="CREATE";
    if (!why && (status=MH_EnableHook(reinterpret_cast<void*>(imageBase+at)))!=MH_OK) {
        MH_RemoveHook(reinterpret_cast<void*>(imageBase+at)); why="ENABLE";
    }
    if (!why) return true;
    char line[160];
    sprintf_s(line,"BREAK_IMMUNITY_PATH_DISABLED path=%s reason=%s rva=0x%llx status=%d\r\n",p.name,why,bad?bad:at,status);
    Trace(line);
    return false;
}
static void Install() {
    if (const auto bad=Mismatch(imageBase)) { Disabled("ABI_MISMATCH",bad); return; }
    if (Read<uintptr_t>(reinterpret_cast<void*>(imageBase+kEnemyVtableRva),0x5b8)!=imageBase+0x4da860) {
        Disabled("ENEMY_VTABLE",kEnemyVtableRva+0x5b8); return;
    }
    struct Binding { void* hook; void** original; };
    const Binding bindings[]={
        {reinterpret_cast<void*>(&HookHit),reinterpret_cast<void**>(&hit)},
        {reinterpret_cast<void*>(&HookReplay),reinterpret_cast<void**>(&replay)},
        {reinterpret_cast<void*>(&HookGate),reinterpret_cast<void**>(&gate)},
        {reinterpret_cast<void*>(&HookTick),reinterpret_cast<void**>(&tick)},
        {reinterpret_cast<void*>(&HookInit),reinterpret_cast<void**>(&init)},
        {reinterpret_cast<void*>(&HookBase),reinterpret_cast<void**>(&baseResist)}
    };
    owner=reinterpret_cast<Owner>(imageBase+0x3d3fe0);
    addVisual=reinterpret_cast<AddVisual>(imageBase+0x3c7fd0);
    removeVisual=reinterpret_cast<RemoveVisual>(imageBase+0x504e80);
    // The existing group has already been enabled. Do not issue an ALL_HOOKS
    // operation here. Until the last enable succeeds every hook passes through.
    size_t made=0;
    for (const auto& b:bindings) {
        const auto at=guards[made].rva;
        const auto result=MH_CreateHook(reinterpret_cast<void*>(imageBase+at),b.hook,b.original);
        if (result!=MH_OK) {
            while (made) MH_RemoveHook(reinterpret_cast<void*>(imageBase+guards[--made].rva));
            Disabled("CREATE",at,result); return;
        }
        ++made;
    }
    for (size_t i=0;i<made;++i) {
        const auto at=guards[i].rva;
        const auto result=MH_EnableHook(reinterpret_cast<void*>(imageBase+at));
        if (result!=MH_OK) {
            // Keep trampolines alive for threads already inside a passthrough.
            while (i) MH_DisableHook(reinterpret_cast<void*>(imageBase+guards[--i].rva));
            Disabled("ENABLE",at,result); return;
        }
    }
    void* const pathHooks[]={reinterpret_cast<void*>(&HookGuard),reinterpret_cast<void*>(&HookRemote)};
    void** const pathOriginals[]={reinterpret_cast<void**>(&guardBreak),reinterpret_cast<void**>(&remoteBreak)};
    static_assert(std::size(pathHooks)==std::size(paths));
    int ready[std::size(paths)]{};
    for (size_t i=0;i<std::size(paths);++i) ready[i]=Optional(paths[i],pathHooks[i],pathOriginals[i]);
    enabled.store(true);
    char line[224];
    sprintf_s(line,"BREAK_IMMUNITY_READY seconds=%g step=%g kinds=7 owner=3d3fe0 hooks=%d rev=5 guard=%d remote=%d npc_offset=68 fx=%d,%d-%d\r\n",
              windowSeconds,windowStep,int(std::size(bindings))+ready[0]+ready[1],ready[0],ready[1],visualId,VisualFor(1),VisualFor(visualRows));
    Trace(line);
}
#endif
} // namespace break_window
