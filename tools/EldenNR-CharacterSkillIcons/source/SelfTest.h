#include <cstdlib>

namespace icons {
static GaugeState captured{};
static const GaugeState* supplied = nullptr;
static void* expectedGauge = nullptr;
static float expectedSeconds = 0;
static unsigned captures = 0;
static bool copied = false;
static void Check(bool condition, const char* description) {
    if (!condition) { printf("FAIL: %s\n", description); exit(1); }
}
static void __fastcall Capture(void* gauge, float seconds, const GaugeState* state) {
    Check(gauge == expectedGauge && seconds == expectedSeconds, "x64 RCX / XMM1 arguments preserved through native relay");
    ++captures;
    copied = state != supplied;
    if (state) captured = *state;
    else Check(!supplied, "null input remains null");
}
template<typename T> static void Put(uintptr_t address, const T& value) {
    memcpy(reinterpret_cast<void*>(address), &value, sizeof(value));
}
static uintptr_t CallTarget(uintptr_t site) {
    int32_t offset = 0;
    memcpy(&offset, reinterpret_cast<const void*>(site + 1), sizeof(offset));
    return static_cast<uintptr_t>(static_cast<int64_t>(site + 5) + offset);
}
static void ExpectState(const GaugeState& before, uint8_t category, int id) {
    Check(captured.category == category && captured.iconId == id, "expected image namespace and ID reached native gauge");
    Check(copied, "input state uses a temporary copy");
    const auto* source = reinterpret_cast<const uint8_t*>(&before);
    const auto* result = reinterpret_cast<const uint8_t*>(&captured);
    for (size_t i = 0; i < sizeof(GaugeState); ++i) {
        if (i == 0x58 || i >= 0x5c) continue;
        Check(source[i] == result[i], "all cooldown / text / stock / visibility / padding bytes preserved");
    }
    Check(!memcmp(&before, supplied, sizeof(before)), "caller-owned state remains byte-identical");
}
struct WorkerInput { HANDLE ready; HANDLE finish; uintptr_t loop; };
static DWORD WINAPI StartupWorker(void* parameter) {
    const auto* input = static_cast<WorkerInput*>(parameter);
    SetEvent(input->ready);
    WaitForSingleObject(input->finish, 5000);
    return 0;
}
static DWORD WINAPI BusyWorker(void* parameter) {
    const auto* input = static_cast<WorkerInput*>(parameter);
    SetEvent(input->ready);
    reinterpret_cast<LPTHREAD_START_ROUTINE>(input->loop)(nullptr);
    return 0;
}
static void StartupThreadFixtures(uintptr_t base) {
    WorkerInput input{CreateEventW(nullptr, TRUE, FALSE, nullptr),
        CreateEventW(nullptr, TRUE, FALSE, nullptr), base + SkillCall};
    Check(input.ready && input.finish, "startup fixture events");
    DWORD id = 0;
    HANDLE worker = CreateThread(nullptr, 0, StartupWorker, &input, 0, &id);
    Check(worker && WaitForSingleObject(input.ready, 2000) == WAIT_OBJECT_0, "real startup worker entered");
    {
        ThreadPause paused;
        Check(paused.Prepare(), "snapshot captured live startup worker");
        SetEvent(input.finish);
        Check(WaitForSingleObject(worker, 2000) == WAIT_OBJECT_0, "worker exits after snapshot, before suspension");
        Check(IsConfirmedExitedThread(id), "maintained Core helper confirms actual worker exit");
        Check(SuspendThread(worker) == static_cast<DWORD>(-1), "v1 suspension sequence reproduces rejection for exited thread");
        const bool ok = paused.Pause(base);
        paused.Resume();
        Check(ok && paused.Detail().exited >= 1, "v2 skips captured exited worker and can continue installation");
    }
    CloseHandle(worker);
    ResetEvent(input.ready); ResetEvent(input.finish);
    worker = CreateThread(nullptr, 0, StartupWorker, &input, 0, &id);
    Check(worker && WaitForSingleObject(input.ready, 2000) == WAIT_OBJECT_0, "live-worker fixture entered");
    {
        ThreadPause paused;
        Check(paused.Prepare(), "live worker enrollment");
        const bool ok = paused.Pause(base);
        paused.Resume();
        Check(ok, "live worker context collected and all suspension counts restored");
        SetEvent(input.finish);
        Check(WaitForSingleObject(worker, 2000) == WAIT_OBJECT_0, "live worker progresses after resume");
    }
    CloseHandle(worker);

    // Exercise a real instruction pointer inside the owned patch span, rather
    // than bypassing the check in a policy mock. No game process is involved.
    const uint8_t spin[]{0xeb, 0xfe, 0x90, 0x90, 0x90};
    const uint8_t done[]{0x31, 0xc0, 0xc3};
    memcpy(reinterpret_cast<void*>(base + SkillCall), spin, sizeof(spin));
    memcpy(reinterpret_cast<void*>(base + SkillCall + 32), done, sizeof(done));
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(base + SkillCall), 40);
    ResetEvent(input.ready);
    worker = CreateThread(nullptr, 0, BusyWorker, &input, 0, &id);
    Check(worker && WaitForSingleObject(input.ready, 2000) == WAIT_OBJECT_0, "busy CALL-span worker entered");
    bool refused = false;
    for (unsigned attempt = 0; attempt < 20 && !refused; ++attempt) {
        ThreadPause paused;
        Check(paused.Prepare(), "busy worker enrollment");
        const bool ok = paused.Pause(base);
        const InstallDetail detail = paused.Detail();
        paused.Resume();
        refused = !ok && !strcmp(detail.stage, "instruction_pointer_in_call") && detail.thread == id && detail.retry;
        if (!refused) Sleep(1);
    }
    Check(refused, "busy instruction pointer is precisely diagnosed and retryable");
    Check(SuspendThread(worker) != static_cast<DWORD>(-1), "pause only isolated busy worker for cleanup");
    CONTEXT context{};
    context.ContextFlags = CONTEXT_CONTROL;
    Check(GetThreadContext(worker, &context) != FALSE, "read isolated worker cleanup context");
    context.Rip = base + SkillCall + 32;
    Check(SetThreadContext(worker, &context) != FALSE, "redirect isolated fixture to its return stub");
    ResumeThread(worker);
    Check(WaitForSingleObject(worker, 2000) == WAIT_OBJECT_0, "busy fixture returns and exits");
    CloseHandle(worker);
    memcpy(reinterpret_cast<void*>(base + SkillCall), SkillBytes.data(), SkillBytes.size());
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(base + SkillCall), 5);
    CloseHandle(input.ready); CloseHandle(input.finish);
    printf("STARTUP_THREAD_REGRESSION_PASS: v1 exit-race rejection reproduced; v2 confirmed exit skip; live worker resumes; occupied CALL rejected with precise retry detail\n");
}
static int RunTests() {
    std::array<uint8_t, 5> branch{};
    Check(!EncodeCall(0x10000, 0x100000000ULL, branch), "out-of-range relay rejected");
    Check(EncodeCall(0x20000, 0x10000, branch), "negative rel32 supported");
    Check(!VerifyExeHash(), "unsupported executable hash fails closed");

    constexpr size_t size = WorldManager + 4096;
    auto* memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    Check(memory != nullptr, "isolated synthetic executable allocation");
    const uintptr_t base = reinterpret_cast<uintptr_t>(memory);
    memcpy(memory + SkillCall, SkillBytes.data(), 5);
    memcpy(memory + UltimateCall, UltimateBytes.data(), 5);
    memcpy(memory + GaugeUpdate, GaugePrefix.data(), GaugePrefix.size());
    Check(CallTarget(base + SkillCall) == base + GaugeUpdate && CallTarget(base + UltimateCall) == base + GaugeUpdate,
        "pinned CALL instructions independently decode to the gauge function");
    memory[UltimateCall + 1] ^= 1;
    Check(!Install(base) && !memcmp(memory + SkillCall, SkillBytes.data(), 5), "mismatching second site leaves first site untouched");
    memory[UltimateCall + 1] ^= 1;
    memory[GaugeUpdate] ^= 1;
    StartupThreadFixtures(base);
    Check(!Install(base), "mismatching target prefix rejected");
    memory[GaugeUpdate] ^= 1;

    // Each fixture is a real executable CALL, with Windows x64 shadow space.
    // The maintained installer redirects both fixtures through its near relays.
    const uint8_t beforeCall[]{0x48,0x83,0xec,0x28};
    const uint8_t afterCall[]{0x48,0x83,0xc4,0x28,0xc3};
    for (uintptr_t site : {SkillCall, UltimateCall}) {
        memcpy(memory + site - sizeof(beforeCall), beforeCall, sizeof(beforeCall));
        memcpy(memory + site + 5, afterCall, sizeof(afterCall));
    }
    Check(Install(base), "both native CALL hooks install in isolated image");
    originalGauge = Capture;
    Check(CallTarget(base + SkillCall) == reinterpret_cast<uintptr_t>(relayPage), "skill CALL resolves to its relay");
    Check(CallTarget(base + UltimateCall) == reinterpret_cast<uintptr_t>(relayPage) + 16, "ultimate CALL resolves to its own relay");
    Check(!Install(base), "duplicate install rejected");
    const GaugeFn skill = reinterpret_cast<GaugeFn>(base + SkillCall - 4);
    const GaugeFn ultimate = reinterpret_cast<GaugeFn>(base + UltimateCall - 4);

    std::vector<uint8_t> world(0x174f0);
    std::array<uint8_t, 0x200> player{};
    std::array<uint8_t, 16> effectManager{};
    std::array<uint8_t, 0x40> modeNode{}, beastNode{};
    const uintptr_t worldAddress = reinterpret_cast<uintptr_t>(world.data());
    const uintptr_t playerAddress = reinterpret_cast<uintptr_t>(player.data());
    const uintptr_t effectsAddress = reinterpret_cast<uintptr_t>(effectManager.data());
    const uintptr_t modeAddress = reinterpret_cast<uintptr_t>(modeNode.data());
    const uintptr_t beastAddress = reinterpret_cast<uintptr_t>(beastNode.data());
    Put(base + WorldManager, worldAddress);
    Put(worldAddress + 0x174e8, playerAddress);
    Put(playerAddress + 0x190, effectsAddress);
    Put(effectsAddress + 8, modeAddress);
    Put(modeAddress + 8, NativeEffect);
    GaugeState state{};
    auto* raw = reinterpret_cast<uint8_t*>(&state);
    for (size_t i = 0; i < sizeof(state); ++i) raw[i] = static_cast<uint8_t>(i * 7 + 1);
    state.category = MenuIcon;
    state.iconId = ExecutorSkill;
    supplied = &state;
    expectedGauge = reinterpret_cast<void*>(0x12345678);
    expectedSeconds = 0.375f;
    GaugeState before = state;
    skill(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, ExecutorSkill);
    state.iconId = ScarletAeonia; before = state;
    ultimate(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, CrucibleBeast);

    Put(modeAddress + 8, MaleniaEffect);
    state.iconId = ExecutorSkill; before = state;
    skill(expectedGauge, expectedSeconds, &state);
    ExpectState(before, ItemIcon, Waterfowl);
    state.iconId = ScarletAeonia; before = state;
    ultimate(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, ScarletAeonia);
    Put(modeAddress + 0x38, beastAddress);
    Put(beastAddress + 8, BeastEffect);
    ultimate(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, CrucibleBeast);
    state.iconId = ExecutorSkill; before = state;
    skill(expectedGauge, expectedSeconds, &state);
    ExpectState(before, ItemIcon, Waterfowl);
    Put(modeAddress + 0x38, uintptr_t{0});
    state.iconId = ScarletAeonia; before = state;
    ultimate(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, ScarletAeonia);

    // Empty marker interval retains a confirmed mode for the same actor.
    Put(effectsAddress + 8, uintptr_t{0});
    state.iconId = ExecutorSkill; before = state;
    skill(expectedGauge, expectedSeconds, &state);
    ExpectState(before, ItemIcon, Waterfowl);
    Put(effectsAddress + 8, modeAddress);
    Put(modeAddress + 0x38, beastAddress);
    Put(beastAddress + 8, NativeEffect);
    skill(expectedGauge, expectedSeconds, &state);
    ExpectState(before, ItemIcon, Waterfowl);
    std::array<uint8_t, 0x200> otherPlayer = player;
    Put(worldAddress + 0x174e8, reinterpret_cast<uintptr_t>(otherPlayer.data()));
    skill(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, ExecutorSkill);
    Put(worldAddress + 0x174e8, playerAddress);
    Put(modeAddress + 0x38, uintptr_t{0});
    Put(effectsAddress + 8, uintptr_t{0});
    // Other character then return without markers must not inherit that cache.
    state.iconId = 41150; before = state;
    skill(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, 41150);
    state.iconId = ExecutorSkill; before = state;
    skill(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, ExecutorSkill);
    Put(effectsAddress + 8, beastAddress);
    Put(beastAddress + 8, BeastEffect);
    state.iconId = 41200; before = state;
    ultimate(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, CrucibleBeast);
    Put(effectsAddress + 8, uintptr_t{0});
    ultimate(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, 41200);

    // Reject invalid player pointers and malformed effect lists without using
    // partially collected markers; preserve caller data in those cases.
    Put(worldAddress + 0x174e8, uintptr_t{1});
    ultimate(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, 41200);
    Put(worldAddress + 0x174e8, playerAddress);
    Put(effectsAddress + 8, beastAddress);
    Put(beastAddress + 0x38, beastAddress);
    ultimate(expectedGauge, expectedSeconds, &state);
    ExpectState(before, MenuIcon, 41200);
    supplied = nullptr;
    skill(expectedGauge, expectedSeconds, nullptr);
    Check(!copied, "null state passed through unchanged");
    Check(captures == 17, "all native fixture calls completed");
    VirtualFree(relayPage, 0, MEM_RELEASE);
    VirtualFree(memory, 0, MEM_RELEASE);
    printf("CHARACTER_SKILL_ICONS_SELFTEST_PASS: native CALL/relay ABI, untouched input, full-state preservation, actor/effect reads, transitions, removal, invalid state, fail-closed installer\n");
    return 0;
}
}
int main() { return icons::RunTests(); }
