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
static void ExpectState(const GaugeState& before, uint8_t category, int id, bool enhanced) {
    Check(captured.category == category && captured.iconId == id, "expected image namespace and ID reached native gauge");
    Check(copied, "input state uses a temporary copy");
    const auto* source = reinterpret_cast<const uint8_t*>(&before);
    const auto* result = reinterpret_cast<const uint8_t*>(&captured);
    for (size_t i = 0; i < sizeof(GaugeState); ++i) {
        if (i == 0x58 || i >= 0x5c) continue;
        if (i == EnhancedFlag && enhanced) { Check(result[i] == 1, "ready skill (Malenia counter / Recluse phantom) sets native Enhanced loop"); continue; }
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
    std::array<uint8_t, 0x40> ultNode{}, modeNode{}, beastNode{};
    constexpr int Plain = 1262502;   // another tree marker: says nothing about the icons
    const uintptr_t worldAddress = reinterpret_cast<uintptr_t>(world.data());
    const uintptr_t playerAddress = reinterpret_cast<uintptr_t>(player.data());
    const uintptr_t effectsAddress = reinterpret_cast<uintptr_t>(effectManager.data());
    const uintptr_t ultAddress = reinterpret_cast<uintptr_t>(ultNode.data());
    const uintptr_t modeAddress = reinterpret_cast<uintptr_t>(modeNode.data());
    const uintptr_t beastAddress = reinterpret_cast<uintptr_t>(beastNode.data());
    Put(base + WorldManager, worldAddress);
    Put(worldAddress + 0x174e8, playerAddress);
    Put(playerAddress + 0x190, effectsAddress);
    Put(effectsAddress + 8, ultAddress);
    Put(ultAddress + 8, Plain); Put(ultAddress + 0x38, modeAddress);
    Put(modeAddress + 8, Plain);
    GaugeState state{};
    auto* raw = reinterpret_cast<uint8_t*>(&state);
    for (size_t i = 0; i < sizeof(state); ++i) raw[i] = static_cast<uint8_t>(i * 7 + 1);
    state.category = MenuIcon;
    state.iconId = ExecutorSkill;
    supplied = &state;
    expectedGauge = reinterpret_cast<void*>(0x12345678);
    expectedSeconds = 0.375f;
    GaugeState before = state;
    unsigned expectedCaptures = 0;
    const auto send = [&](GaugeFn fn, uint8_t category, int inputId, uint8_t wantCategory, int wantId, bool enhanced = false) {
        state.category = category; state.iconId = inputId; before = state;
        fn(expectedGauge, expectedSeconds, &state);
        ++expectedCaptures;
        ExpectState(before, wantCategory, wantId, enhanced);
    };
    // Executor form: original skill, original ultimate (also from the 41850 HeroParam value).
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, ExecutorSkill);
    send(ultimate, MenuIcon, ScarletAeonia, MenuIcon, CrucibleBeast);
    send(ultimate, MenuIcon, CrucibleBeast, MenuIcon, CrucibleBeast);
    // Her skill and her ultimate: her own images.
    Put(modeAddress + 8, MaleniaSkillEffect); Put(ultAddress + 8, MaleniaUltimateEffect);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, MaleniaSkill);
    send(ultimate, MenuIcon, CrucibleBeast, MenuIcon, MaleniaUltimate);
    // : HeroParam 8 already points at her art (Abyss, her 技艺 / 绝招 picked).
    send(skill, MenuIcon, MaleniaSkill, MenuIcon, MaleniaSkill);
    send(ultimate, MenuIcon, MaleniaUltimate, MenuIcon, MaleniaUltimate);
    Put(modeAddress + 0x38, beastAddress);
    Put(beastAddress + 8, ReadyEffect);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, MaleniaUltimate, true);
    send(skill, MenuIcon, MaleniaSkill, MenuIcon, MaleniaUltimate, true);
    send(ultimate, ItemIcon, Waterfowl, ItemIcon, Waterfowl);
    send(skill, MenuIcon, ExecutorSkill, ItemIcon, Waterfowl, true);
    send(ultimate, MenuIcon, ScarletAeonia, MenuIcon, MaleniaUltimate);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, MaleniaUltimate, true);
    Put(modeAddress + 0x38, uintptr_t{0});
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, MaleniaSkill);
    Put(modeAddress + 0x38, beastAddress);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, MaleniaUltimate, true);
    std::array<uint8_t, 0x40> dogNode{};
    const uintptr_t dogAddress = reinterpret_cast<uintptr_t>(dogNode.data());
    Put(beastAddress + 0x38, dogAddress); Put(dogAddress + 8, BeastEffect);
    send(ultimate, MenuIcon, 41200, MenuIcon, 41200);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, 41200, true);
    // The skill marker alone decides the skill image; other markers do not matter; no marker = the native skill.
    Put(modeAddress + 8, Plain);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, ExecutorSkill);
    Put(modeAddress + 8, MaleniaSkillEffect);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, 41200, true);
    Put(dogAddress + 8, Plain);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, 41200, true);
    Put(modeAddress + 8, ReadyEffect); Put(modeAddress + 0x38, uintptr_t{0});
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, ExecutorSkill);
    // Actor/effect changes must discard the other actor's ultimate image.
    std::array<uint8_t, 0x200> otherPlayer = player;
    Put(worldAddress + 0x174e8, reinterpret_cast<uintptr_t>(otherPlayer.data()));
    Put(modeAddress + 8, MaleniaSkillEffect); Put(modeAddress + 0x38, beastAddress);
    Put(beastAddress + 0x38, uintptr_t{0});
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, MaleniaSkill, true);
    send(ultimate, MenuIcon, ScarletAeonia, MenuIcon, MaleniaUltimate);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, MaleniaUltimate, true);
    send(skill, MenuIcon, 41150, MenuIcon, 41150);
    // NightCurse Undertaker forms swap the skill image only; ultimate and other heroes untouched.
    send(skill, MenuIcon, UndertakerSkill, MenuIcon, UndertakerSkill);
    Put(modeAddress + 8, CrimsonFormEffect);
    send(skill, MenuIcon, UndertakerSkill, MenuIcon, CrimsonSkill);
    send(ultimate, MenuIcon, 41209, MenuIcon, 41209);
    send(skill, ItemIcon, UndertakerSkill, ItemIcon, UndertakerSkill);
    Put(modeAddress + 8, GlassFormEffect);
    send(skill, MenuIcon, UndertakerSkill, MenuIcon, GlassSkill);
    send(skill, MenuIcon, 41150, MenuIcon, 41150);
    Put(modeAddress + 8, MaleniaSkillEffect);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, MaleniaSkill, true);
    // Recluse 魔女幻步 ready marker: Enhanced on the skill slot only; image and the ultimate untouched.
    {
        std::array<uint8_t, 0x40> phantomNode{};
        const uintptr_t phantomAddress = reinterpret_cast<uintptr_t>(phantomNode.data());
        Put(phantomAddress + 8, RecluseReadyEffect); Put(phantomAddress + 0x38, uintptr_t{0});
        Put(effectsAddress + 8, phantomAddress);
        send(skill, MenuIcon, 41150, MenuIcon, 41150, true);
        send(ultimate, MenuIcon, 41209, MenuIcon, 41209);
        send(skill, ItemIcon, 41150, ItemIcon, 41150, true);
        Put(phantomAddress + 8, Plain);
        send(skill, MenuIcon, 41150, MenuIcon, 41150);
        Put(phantomAddress + 8, WylderWolfReadyEffect);
        send(skill, MenuIcon, 41150, MenuIcon, 41150, true);
        send(ultimate, MenuIcon, 41209, MenuIcon, 41209);
        Put(phantomAddress + 8, Plain);
        send(skill, MenuIcon, 41150, MenuIcon, 41150);
        Put(effectsAddress + 8, ultAddress);
        send(skill, MenuIcon, 41150, MenuIcon, 41150);
    }
    // Mixed picks: her skill with the native beast, the native skill with her ultimate.
    Put(ultAddress + 8, Plain);
    send(ultimate, MenuIcon, ScarletAeonia, MenuIcon, CrucibleBeast);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, MaleniaUltimate, true);
    Put(beastAddress + 8, Plain);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, MaleniaSkill);
    Put(ultAddress + 8, MaleniaUltimateEffect); Put(modeAddress + 8, Plain);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, ExecutorSkill);
    send(ultimate, MenuIcon, CrucibleBeast, MenuIcon, MaleniaUltimate);
    Put(beastAddress + 8, ReadyEffect);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, ExecutorSkill);
    // Unreadable/cyclic snapshots preserve the original input.
    Put(worldAddress + 0x174e8, uintptr_t{1});
    send(ultimate, MenuIcon, 41200, MenuIcon, 41200);
    Put(worldAddress + 0x174e8, playerAddress);
    Put(beastAddress + 0x38, beastAddress);
    send(skill, MenuIcon, ExecutorSkill, MenuIcon, ExecutorSkill);
    supplied = nullptr;
    skill(expectedGauge, expectedSeconds, nullptr);
    ++expectedCaptures;
    Check(!copied, "null state passed through unchanged");
    Check(captures == expectedCaptures, "all native fixture calls completed");
    VirtualFree(relayPage, 0, MEM_RELEASE);
    VirtualFree(memory, 0, MEM_RELEASE);
    printf("CHARACTER_SKILL_ICONS_SELFTEST_PASS: native CALL/relay ABI, untouched input, full-state preservation, actor/effect reads, transitions, removal, invalid state, fail-closed installer\n");
    return 0;
}
}
int main() { return icons::RunTests(); }
