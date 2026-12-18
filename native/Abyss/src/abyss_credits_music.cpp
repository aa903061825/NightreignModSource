#include "abyss_credits_music.h"
#include <Windows.h>
#include <xaudio2.h>
#include <xmmintrin.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>

namespace abyss_credits::music {
namespace {
constexpr double kPi = 3.14159265358979323846;
// Music box settings: 76 beats a minute, 1.7x while held, a loop of 32 beats, the bus at 0.7
// into a limiter at -12 dB 4:1, a room send of 0.32.
constexpr double kBeat = 60.0 / 76, kFaster = 1.7, kLoop = 32;
constexpr float kLevel = .7f, kWet = .32f, kMakeup = 1.3f;   // the launcher limiter's automatic makeup, about +2.3 dB
constexpr float kThreshold = .2512f, kAttack = 1 - .99306f /* 3 ms */, kRelease = 1 - .99992f /* 250 ms */;
// The launcher's room is a 2.4 s noise impulse through a normalizing ConvolverNode (white noise in comes out at about
// 0.15 of its power); this Freeverb, fed 0.015 of the sum as usual, is scaled to the same power (AbyssCreditsTests).
constexpr float kRoomIn = .015f, kRoomOut = .195f, kFeedback = .9f, kDamp = .3f;

struct Note { double beat; int midi; bool tune; };
const std::vector<Note>& Notes() {
    static const std::vector<Note> notes = [] {
        // eight bars of D - A - Bm - G, twice round; [beat, midi] for the tune, an eighth-note arpeggio under it
        static const double tune[][2] = {{0, 78}, {2, 76}, {3, 74}, {4, 76}, {6, 73}, {7, 69}, {8, 74}, {9, 78}, {10, 83},
            {12, 83}, {13.5, 81}, {14, 79}, {16, 78}, {17, 81}, {18, 86}, {20, 85}, {21, 83}, {21.5, 81}, {22, 76}, {24, 78},
            {25, 74}, {26, 83}, {27, 81}, {28, 71}, {29, 74}, {30, 76}};
        static const int chords[4][8] = {{50, 57, 62, 66, 69, 66, 62, 57}, {45, 52, 57, 61, 64, 61, 57, 52},
                                         {47, 54, 59, 62, 66, 62, 59, 54}, {43, 50, 55, 59, 62, 59, 55, 50}};
        std::vector<Note> n;
        for (const auto& t : tune) n.push_back({t[0], int(t[1]), true});
        for (int k = 0; k < 64; ++k) n.push_back({k / 2.0, chords[(k / 8) % 4][k % 8], false});
        std::stable_sort(n.begin(), n.end(), [](const Note& a, const Note& b) { return a.beat < b.beat; });
        return n;
    }();
    return notes;
}
double Hz(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }
}

// A small stone hall: Freeverb's eight combs and four allpasses per side, the right side 23 samples wider.
struct Synth::Reverb {
    struct Line { std::vector<float> b; std::size_t i = 0; float store = 0; };
    std::array<Line, 8> comb[2];
    std::array<Line, 4> pass[2];
    Reverb() {
        static const int combs[] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617}, passes[] = {556, 441, 341, 225};
        for (int c = 0; c < 2; ++c) {
            for (int k = 0; k < 8; ++k) comb[c][k].b.assign(std::size_t((combs[k] + 23 * c) * kRate / 44100), 0.f);
            for (int k = 0; k < 4; ++k) pass[c][k].b.assign(std::size_t((passes[k] + 23 * c) * kRate / 44100), 0.f);
        }
    }
    void Clear() {
        for (auto& side : comb) for (auto& l : side) { std::fill(l.b.begin(), l.b.end(), 0.f); l.i = 0; l.store = 0; }
        for (auto& side : pass) for (auto& l : side) { std::fill(l.b.begin(), l.b.end(), 0.f); l.i = 0; }
    }
    void Run(float in, float& left, float& right) {
        float out[2];
        for (int c = 0; c < 2; ++c) {
            float acc = 0;
            for (auto& l : comb[c]) {
                const float y = l.b[l.i];
                l.store = y * (1 - kDamp) + l.store * kDamp;
                l.b[l.i] = in + l.store * kFeedback;
                if (++l.i == l.b.size()) l.i = 0;
                acc += y;
            }
            for (auto& l : pass[c]) {
                const float b = l.b[l.i];
                l.b[l.i] = acc + b * .5f;
                if (++l.i == l.b.size()) l.i = 0;
                acc = b - acc;
            }
            out[c] = acc;
        }
        left = out[0] * 3; right = out[1] * 3;
    }
};

Synth::Synth() : room_(new Reverb) {}
Synth::~Synth() { delete room_; }

void Synth::Start(float gain) {
    live_.clear();
    room_->Clear();
    now_ = 0;
    anchorTime_ = .3; anchorBeat_ = 0; perBeat_ = kBeat;   // beat 0 sounds 0.3 s in
    next_ = 0;
    fast_ = finished_ = stopping_ = false;
    gain_ = gain; fade_ = 1; fadeStep_ = 0; limit_ = 0;
}

void Synth::Fast(bool on) {
    if (on == fast_) return;
    const double now = double(now_) / kRate, at = std::max(now, anchorTime_);
    anchorBeat_ += (at - anchorTime_) / perBeat_;
    anchorTime_ = at;
    perBeat_ = on ? kBeat / kFaster : kBeat;
    fast_ = on;
}

// The closing chord under: D major rolled from low to high, then two stars.
void Synth::Finish() {
    if (finished_ || stopping_) return;
    finished_ = true;
    const double at = double(now_) / kRate + .25;
    static const int chord[] = {50, 57, 62, 66, 69, 74, 78, 81, 86};
    for (int k = 0; k < 9; ++k) Add(chord[k], at + k * .055, .075f, 3.4f, -.5f + k * .12f);
    Add(93, at + .7, .05f, 1.6f, .4f);
    Add(98, at + 1.05, .04f, 1.6f, -.3f);
}

void Synth::Stop() {
    if (stopping_) return;
    stopping_ = true;
    fadeStep_ = 1 / (.4f * kRate);
}

// One music-box note: a sine with a faint octave, twelfth and an off-harmonic tine, 4 ms attack, then an exponential
// fall to 0.0001 by length / sqrt(ratio) (the overtones die first); equal-power pan.
void Synth::Add(int midi, double at, float level, float length, float pan) {
    Tine t{};
    t.start = std::max<std::int64_t>(now_, std::llround(at * kRate));
    const double x = (std::clamp(pan, -1.f, 1.f) + 1) * kPi / 4;
    t.l = float(std::cos(x)); t.r = float(std::sin(x));
    static const float ratio[] = {1, 2, 3, 4.2f}, part[] = {1, .22f, .08f, .035f};
    for (int k = 0; k < 4; ++k) {
        const double hz = Hz(midi) * ratio[k];
        if (hz >= kRate * .45) continue;
        Partial& p = t.p[t.count++];
        const double w = 2 * kPi * hz / kRate;
        p.c2 = 2 * std::cos(w); p.y1 = std::sin(-w); p.y2 = std::sin(-2 * w);
        p.peak = level * part[k]; p.env = 0;
        p.attack = int(.004 * kRate);
        const double fall = std::max(.01, length / std::sqrt(ratio[k]) - .004) * kRate;
        p.mul = float(std::pow(1e-4 / p.peak, 1 / fall));
        p.life = int((length + .05) * kRate);
    }
    if (t.count) live_.push_back(t);
}

void Synth::Schedule(std::int64_t until) {
    const auto& notes = Notes();
    for (;;) {
        const Note& n = notes[next_ % notes.size()];
        const double beat = double(next_ / notes.size()) * kLoop + n.beat;
        const double at = anchorTime_ + (beat - anchorBeat_) * perBeat_;
        if (at * kRate >= double(until)) break;
        if (n.tune) Add(n.midi, at, .16f, 1.8f, .15f);
        else Add(n.midi, at, .055f, 1.2f, -.2f);
        ++next_;
    }
}

void Synth::Render(float* lr, std::size_t frames) {
    const unsigned csr = _mm_getcsr();
    _mm_setcsr(csr | 0x8040);   // flush denormals: the room's tails
    std::fill(lr, lr + frames * 2, 0.f);
    const std::int64_t end = now_ + std::int64_t(frames);
    if (!finished_ && !stopping_) Schedule(end);
    for (Tine& t : live_) {
        if (t.start >= end) continue;
        const std::int64_t from = std::max(t.start, now_);
        const int age0 = int(from - t.start);
        for (int k = 0; k < t.count; ++k) {
            Partial& p = t.p[k];
            int age = age0;
            float* o = lr + (from - now_) * 2;
            for (std::int64_t s = from; s < end && age < p.life; ++s, ++age, o += 2) {
                const double y = p.c2 * p.y1 - p.y2;
                p.y2 = p.y1; p.y1 = y;
                if (age < p.attack) p.env = p.peak * float(age) / float(p.attack);
                else if (age == p.attack) p.env = p.peak;
                else p.env *= p.mul;
                const float v = float(y) * p.env;
                o[0] += v * t.l; o[1] += v * t.r;
            }
        }
    }
    live_.erase(std::remove_if(live_.begin(), live_.end(), [&](const Tine& t) {
        int life = 0;
        for (int k = 0; k < t.count; ++k) life = std::max(life, t.p[k].life);
        return end - t.start >= life;
    }), live_.end());
    for (std::size_t i = 0; i < frames; ++i) {
        const float in = std::min(1.f, float(now_ + std::int64_t(i)) / (1.8f * kRate));   // fades in over 1.8 s
        float l = lr[2 * i] * in, r = lr[2 * i + 1] * in, wl, wr;
        room_->Run((l + r) * kRoomIn, wl, wr);
        l = kLevel * (l + kWet * kRoomOut * wl);
        r = kLevel * (r + kWet * kRoomOut * wr);
        const float peak = std::max(std::fabs(l), std::fabs(r));
        limit_ += (peak - limit_) * (peak > limit_ ? kAttack : kRelease);
        float g = gain_ * kMakeup;
        if (limit_ > kThreshold) g *= kThreshold * std::pow(limit_ / kThreshold, .25f) / limit_;
        if (stopping_) { fade_ = std::max(0.f, fade_ - fadeStep_); g *= fade_; }
        lr[2 * i] = l * g; lr[2 * i + 1] = r * g;
    }
    now_ = end;
    _mm_setcsr(csr);
}

float Synth::RoomPowerGain() {
    Reverb room;
    std::uint32_t seed = 0x7446u;
    double in = 0, out = 0;
    for (int i = 0; i < kRate * 20; ++i) {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        const float x = float(seed >> 8) / 8388608.f - 1;
        float l, r;
        room.Run(2 * x * kRoomIn, l, r);   // both channels carry the same note: the sum is twice it
        if (i >= kRate * 4) { in += double(x) * x; out += .5 * (double(l) * l + double(r) * r) * kRoomOut * kRoomOut; }
    }
    return float(out / in);
}

namespace {
class Player {
public:
    void Play(float gain) {
        if (!(gain > 0)) return;
        gain_.store(gain); fast_.store(false);
        gen_.fetch_add(1);
        Wake();
    }
    void Fast(bool on) { fast_.store(on, std::memory_order_relaxed); }
    void Finish() { finish_.store(gen_.load()); }
    void Stop() { stop_.store(gen_.load()); }
    int State() const { return state_.load(); }
private:
    static constexpr std::size_t kBlock = 1024, kRing = 6, kAhead = 4;   // ~21 ms blocks, ~85 ms queued
    void Wake() {
        std::call_once(once_, [this] {
            event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (event_)
                if (HANDLE h = CreateThread(nullptr, 0, [](void* self) -> DWORD { static_cast<Player*>(self)->Run(); return 0; }, this, 0, nullptr))
                    CloseHandle(h);
        });
        if (event_) SetEvent(event_);
    }
    bool Open() {
        if (voice_) return true;
        if (state_.load() == 0) return false;
        HMODULE dll = LoadLibraryW(L"xaudio2_9.dll");
        if (!dll) dll = LoadLibraryW(L"xaudio2_9redist.dll");
        using CreateFn = HRESULT(__stdcall*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
        const auto create = dll ? reinterpret_cast<CreateFn>(GetProcAddress(dll, "XAudio2Create")) : nullptr;
        WAVEFORMATEX f{};
        f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT; f.nChannels = 2; f.nSamplesPerSec = kRate;
        f.wBitsPerSample = 32; f.nBlockAlign = 8; f.nAvgBytesPerSec = kRate * 8;
        IXAudio2SourceVoice* voice = nullptr;
        if (!create || FAILED(create(&engine_, 0, XAUDIO2_DEFAULT_PROCESSOR)) ||
            FAILED(engine_->CreateMasteringVoice(&master_, XAUDIO2_DEFAULT_CHANNELS, kRate)) ||
            FAILED(engine_->CreateSourceVoice(&voice, &f))) { state_.store(0); return false; }
        for (auto& b : ring_) b.assign(kBlock * 2, 0.f);
        voice_ = voice;
        state_.store(1);
        return true;
    }
    void Run() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        unsigned played = 0;
        for (;;) {
            WaitForSingleObject(event_, INFINITE);
            for (unsigned g; (g = gen_.load()) != played;) {
                played = g;
                if (!Open()) break;
                Session(g);
            }
        }
    }
    // One opening of the roll: plays until it has faded out, or a newer opening takes over.
    void Session(unsigned g) {
        synth_.Start(gain_.load());
        voice_->Start();
        std::size_t slot = 0;
        bool finished = false, stopped = false;
        while (gen_.load() == g) {
            synth_.Fast(fast_.load(std::memory_order_relaxed));
            if (!finished && finish_.load() == g) { synth_.Finish(); finished = true; }
            if (!stopped && stop_.load() == g) { synth_.Stop(); stopped = true; }
            XAUDIO2_VOICE_STATE st{};
            voice_->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (synth_.Done()) { if (!st.BuffersQueued) break; }
            else if (st.BuffersQueued < kAhead) {
                float* block = ring_[slot].data();
                slot = (slot + 1) % kRing;
                synth_.Render(block, kBlock);
                XAUDIO2_BUFFER b{};
                b.AudioBytes = UINT32(kBlock * 2 * sizeof(float));
                b.pAudioData = reinterpret_cast<const BYTE*>(block);
                voice_->SubmitSourceBuffer(&b);
                continue;
            }
            Sleep(4);
        }
        voice_->Stop();
        voice_->FlushSourceBuffers();
        for (int i = 0; i < 100; ++i) {   // the ring is reused only once the voice has let go of it
            XAUDIO2_VOICE_STATE st{};
            voice_->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (!st.BuffersQueued) break;
            Sleep(2);
        }
    }
    std::once_flag once_;
    HANDLE event_ = nullptr;
    IXAudio2* engine_ = nullptr;
    IXAudio2MasteringVoice* master_ = nullptr;
    IXAudio2SourceVoice* voice_ = nullptr;
    std::array<std::vector<float>, kRing> ring_;
    Synth synth_;
    std::atomic<unsigned> gen_{0}, finish_{0}, stop_{0};
    std::atomic<float> gain_{0};
    std::atomic<bool> fast_{false};
    std::atomic<int> state_{-1};
};
// Lives as long as the process: its thread sleeps between openings and is never joined (no work at unload).
Player& Shared() { static Player* p = new Player; return *p; }
}

void Play(float gain) { Shared().Play(gain); }
void Fast(bool on) { Shared().Fast(on); }
void Finish() { Shared().Finish(); }
void Stop() { Shared().Stop(); }
int State() { return Shared().State(); }
}
