// 命运轮盘 sounds: made in code when the panel is first needed and played through XAudio2 (xaudio2_9.dll,
// loaded on demand, no link dependency). AbyssPreview uses this same header, so the preview sounds
// exactly like the game. A ratchet tick per segment, a rune offering on 转动, a clack on 停下, a sweep on
// 跳过, and a different synthesized bell pattern for each reveal tier.
#pragma once
#include <Windows.h>
#include <xaudio2.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>
#include "abyss_ui.h"

namespace lottery_sfx {
constexpr int kRate = 48000;
constexpr float kTau = 6.2831853f;
using Wave = std::vector<float>;

struct Synth {
    Wave w;
    uint32_t seed = 0x9E3779B9u;
    float Noise() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return float(seed >> 8) * (1.f / 8388608.f) - 1.f; }
    void Fit(float sec) { const size_t n = size_t(sec * kRate) + 1; if (w.size() < n) w.resize(n, 0.f); }
    // a damped partial: one ring of a bell, a bar or a wooden peg
    void Mode(float t0, float hz, float amp, float decay, float attack = .002f) {
        const float len = attack + decay * 7;
        Fit(t0 + len);
        const size_t s0 = size_t(t0 * kRate), n = size_t(len * kRate);
        for (size_t i = 0; i < n; ++i) {
            const float t = float(i) / kRate;
            w[s0 + i] += amp * (t < attack ? t / attack : 1.f) * std::exp(-t / decay) * std::sin(kTau * hz * t);
        }
    }
    // a soft struck bell, heard for about `len` seconds: prime, octave and the bright inharmonic partials
    // dying first, a slow hum below, a slight beat
    void Bell(float t0, float hz, float amp, float len) {
        static const float ratio[] = {1.f, 2.f, 2.76f, 4.07f, 5.43f}, gain[] = {1.f, .32f, .14f, .06f, .03f}, life[] = {1.f, .5f, .3f, .18f, .12f};
        const float tau = len * .25f;
        for (int k = 0; k < 5; ++k) Mode(t0, hz * ratio[k], amp * gain[k], tau * life[k], .003f);
        Mode(t0, hz * 1.003f, amp * .35f, tau * .9f, .004f);
        Mode(t0, hz * .5f, amp * .16f, tau * 1.2f, .03f);
    }
    // a held warm chord tone under the larger reveals: a few harmonics, each doubled slightly apart
    void Pad(float t0, float hz, float amp, float len) {
        const float attack = .35f;
        Fit(t0 + len + 1.5f);
        const size_t s0 = size_t(t0 * kRate), n = size_t((len + 1.5f) * kRate);
        for (size_t i = 0; i < n; ++i) {
            const float t = float(i) / kRate;
            const float env = (t < attack ? std::sin(t / attack * 1.5708f) : 1.f) * (t > len ? std::exp(-(t - len) / .45f) : 1.f);
            float s = 0;
            for (int k = 1; k <= 5; ++k) {
                const float h = hz * k, g = 1.f / (k * std::sqrt(float(k)));
                s += g * (std::sin(kTau * h * .9985f * t) + std::sin(kTau * h * 1.0015f * t + k));
            }
            w[s0 + i] += amp * .5f * env * s;
        }
    }
    struct Biquad {
        float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void Band(float hz, float q) {
            const float x = kTau * hz / kRate, al = std::sin(x) / (2 * q), c = std::cos(x), a0 = 1 + al;
            b0 = al / a0; b1 = 0; b2 = -al / a0; a1 = -2 * c / a0; a2 = (1 - al) / a0;
        }
        float Run(float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    };
    // filtered noise whose band slides from hz0 to hz1; shape(u), u = 0..1 across the sound
    template <class Shape> void Hiss(float t0, float len, float hz0, float hz1, float q, float amp, Shape shape) {
        Fit(t0 + len);
        const size_t s0 = size_t(t0 * kRate), n = size_t(len * kRate);
        Biquad f;
        f.Band(hz0, q);
        for (size_t i = 0; i < n; ++i) {
            const float u = float(i) / n;
            if ((i & 31) == 0) f.Band(hz0 * std::pow(hz1 / hz0, u), q);
            w[s0 + i] += amp * shape(u) * f.Run(Noise());
        }
    }
    // takes the edge off: a two-pole low pass at hz
    void Soften(float hz) {
        const float k = 1 - std::exp(-kTau * hz / kRate);
        float a = 0, c = 0;
        for (float& s : w) { a += k * (s - a); c += k * (a - c); s = c; }
    }
    // a small stone hall (Freeverb's combs and allpasses), mixed in at `wet`
    void Room(float wet, float size = .82f, float damp = .3f, float tail = 1.6f) {
        const size_t dry = w.size();
        w.resize(dry + size_t(tail * kRate), 0.f);
        static const int comb[] = {1557, 1617, 1491, 1422, 1277, 1356, 1188, 1116}, pass[] = {556, 441, 341, 225};
        Wave out(w.size(), 0.f);
        for (int c = 0; c < 8; ++c) {
            std::vector<float> line(size_t(comb[c] * kRate / 44100), 0.f);
            size_t p = 0; float low = 0;
            for (size_t i = 0; i < w.size(); ++i) {
                const float y = line[p];
                low = y * (1 - damp) + low * damp;
                line[p] = w[i] * .015f + low * size;
                if (++p == line.size()) p = 0;
                out[i] += y;
            }
        }
        for (int a = 0; a < 4; ++a) {
            std::vector<float> line(size_t(pass[a] * kRate / 44100), 0.f);
            size_t p = 0;
            for (size_t i = 0; i < out.size(); ++i) {
                const float b = line[p];
                line[p] = out[i] + b * .5f;
                out[i] = b - out[i];
                if (++p == line.size()) p = 0;
            }
        }
        for (size_t i = 0; i < w.size(); ++i) w[i] += wet * 3.f * out[i];
    }
    // to the given peak (after a last low pass), fades the last 30 ms and drops the silent tail
    Wave Done(float peak, float soften = 7000) {
        Soften(soften);
        float top = 0;
        for (float s : w) top = std::max(top, std::fabs(s));
        if (top <= 0) return {};
        const float k = peak / top;
        size_t end = w.size();
        while (end > 0 && std::fabs(w[end - 1] * k) < 2e-4f) --end;
        w.resize(end);
        const size_t fade = std::min(end, size_t(kRate * .03f));
        for (size_t i = 0; i < end; ++i) w[i] *= k * (i + fade >= end ? float(end - i) / fade : 1.f);
        return std::move(w);
    }
};

constexpr float kD3 = 146.83f, kA3 = 220.f, kD4 = 293.66f, kA4 = 440.f, kD5 = 587.33f, kFs5 = 739.99f, kA5 = 880.f, kD6 = 1174.66f;

inline Wave Make(LotSfx s) {
    Synth x;
    auto fall = [](float u) { return (1 - u) * (1 - u); };
    auto arch = [](float u) { const float v = std::sin(u * 3.14159f); return v * v; };
    switch (s) {
    case LotSfx::Tick:   // a wooden pawl over a peg
        x.Mode(0, 1850, .4f, .005f, .0006f); x.Mode(0, 3050, .1f, .0035f, .0005f);
        x.Mode(0, 1040, .45f, .01f, .0007f); x.Mode(0, 380, .35f, .016f, .001f);
        x.Hiss(0, .008f, 2400, 2400, 1.2f, .7f, fall);
        x.Room(.10f, .7f, .5f, .4f);
        return x.Done(.42f, 4500);
    case LotSfx::Hover:
        x.Mode(0, 1600, .4f, .005f, .0008f); x.Mode(0, 2700, .1f, .003f, .0006f); x.Mode(0, 560, .25f, .01f, .001f);
        x.Room(.10f, .7f, .5f, .3f);
        return x.Done(.2f, 4500);
    case LotSfx::Open:   // a low bell and a breath of air as the panel rises
        x.Hiss(0, .7f, 200, 700, .8f, 1.1f, arch);
        x.Bell(.05f, kD4, .5f, 1.6f); x.Bell(.17f, kA4, .16f, 1.2f);
        x.Room(.32f, .8f, .35f, 1.2f);
        return x.Done(.42f);
    case LotSfx::Spin:   // runes offered: a few small clinks, the wheel taking the push, a low bell
        for (int i = 0; i < 4; ++i) {
            const float t = .035f * i + .01f + .01f * x.Noise(), hz = 3800 + 900 * x.Noise();
            x.Mode(t, hz * .7f, .2f, .014f, .0005f); x.Mode(t, hz * 1.06f, .07f, .009f, .0005f);
        }
        x.Hiss(.04f, .65f, 180, 600, .7f, 1.2f, arch);
        x.Bell(.08f, kD3, .5f, 1.8f); x.Bell(.08f, kD4, .2f, 1.4f);
        x.Room(.3f, .8f, .35f, 1.2f);
        return x.Done(.42f);
    case LotSfx::Brake:  // the pawl dropping hard, a short scrape as the wheel bites
        x.Mode(0, 880, .5f, .014f, .0005f); x.Mode(0, 1630, .3f, .009f, .0004f); x.Mode(0, 240, .5f, .04f, .001f);
        x.Hiss(.004f, .34f, 1100, 420, 1.6f, .9f, fall);
        x.Room(.2f, .75f, .45f, .7f);
        return x.Done(.46f, 5000);
    case LotSfx::Skip:   // a quick sweep down
        x.Hiss(0, .32f, 1100, 240, .9f, 1.4f, arch);
        x.Mode(.28f, 1180, .3f, .011f, .0005f); x.Mode(.28f, 410, .3f, .018f, .001f);
        x.Room(.25f, .78f, .4f, .8f);
        return x.Done(.4f, 5000);
    case LotSfx::Close:  // a soft low bell, the air going out
        x.Hiss(0, .4f, 600, 200, .8f, 1.f, arch);
        x.Bell(.02f, kA3, .4f, 1.f);
        x.Room(.28f, .8f, .4f, 1.f);
        return x.Done(.32f);
    case LotSfx::Deny:   // two dull knocks
        x.Mode(0, 175, .6f, .05f, .001f); x.Mode(0, 330, .3f, .03f, .001f); x.Mode(0, 900, .1f, .01f, .0005f);
        x.Mode(.12f, 160, .5f, .05f, .001f); x.Mode(.12f, 300, .25f, .03f, .001f);
        x.Room(.15f, .7f, .5f, .6f);
        return x.Done(.4f);
    case LotSfx::Reveal0:
        x.Bell(0, kA5, .5f, 1.4f); x.Bell(0, kD5, .25f, 1.5f);
        x.Room(.34f, .8f, .3f, 1.4f);
        return x.Done(.42f);
    case LotSfx::Reveal1:
        x.Bell(0, kA4, .45f, 1.6f); x.Bell(.1f, kD5, .55f, 1.9f);
        x.Room(.38f, .82f, .3f, 1.6f);
        return x.Done(.48f);
    case LotSfx::Reveal2:
        x.Pad(0, kD4, .07f, .9f);
        x.Bell(0, kD5, .5f, 2.f); x.Bell(.09f, kFs5, .45f, 2.f); x.Bell(.18f, kA5, .5f, 2.4f);
        x.Room(.42f, .84f, .3f, 1.8f);
        return x.Done(.55f);
    case LotSfx::Reveal3: {
        x.Bell(0, kD3, .5f, 3.4f);
        x.Pad(.05f, kD4, .07f, 1.4f); x.Pad(.05f, kA4, .04f, 1.4f);
        const float note[] = {kD5, kFs5, kA5, kD6};
        for (int i = 0; i < 4; ++i) x.Bell(.075f * i, note[i], .45f, 2.2f + .4f * i);
        for (int i = 0; i < 16; ++i) {   // sparkle drifting down after the arpeggio
            const float t = .3f + .07f * i + .03f * x.Noise(), hz = 5200 - 160 * i + 400 * x.Noise();
            x.Mode(t, hz * .8f, .04f * (1 - i / 20.f), .1f, .002f);
        }
        x.Room(.46f, .86f, .3f, 2.2f);
        return x.Done(.6f);
    }
    default: return {};
    }
}

struct Clip { Wave pcm; int rate = kRate; };
inline Clip Load(LotSfx s) { return {Make(s), kRate}; }

class Player {
public:
    // Builds the sounds and opens the device; safe to call from a worker thread. False = stays silent.
    bool Init(float volume) {
        HMODULE dll = LoadLibraryW(L"xaudio2_9.dll");
        if (!dll) dll = LoadLibraryW(L"xaudio2_9redist.dll");
        using CreateFn = HRESULT(__stdcall*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
        const auto create = dll ? reinterpret_cast<CreateFn>(GetProcAddress(dll, "XAudio2Create")) : nullptr;
        if (!create || FAILED(create(&engine_, 0, XAUDIO2_DEFAULT_PROCESSOR)) ||
            FAILED(engine_->CreateMasteringVoice(&master_, 0, kRate))) return false;
        master_->SetVolume(volume);
        for (int i = 0; i < int(LotSfx::Count); ++i) {
            Sound& s = sounds_[i];
            Clip c = Load(LotSfx(i));
            s.pcm = std::move(c.pcm);
            WAVEFORMATEX f{};
            f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT; f.nChannels = 1; f.nSamplesPerSec = DWORD(c.rate);
            f.wBitsPerSample = 32; f.nBlockAlign = 4; f.nAvgBytesPerSec = DWORD(c.rate) * 4;
            const int voices = LotSfx(i) == LotSfx::Tick ? 8 : 3;
            for (int v = 0; v < voices && !s.pcm.empty(); ++v)
                if (IXAudio2SourceVoice* sv = nullptr; SUCCEEDED(engine_->CreateSourceVoice(&sv, &f, 0, 2.f))) s.voices.push_back(sv);
        }
        ready_.store(true, std::memory_order_release);
        return true;
    }
    bool Ready() const { return ready_.load(std::memory_order_acquire); }
    void Play(LotSfx k, float gain = 1, float pitch = 1) {
        if (!Ready() || int(k) >= int(LotSfx::Count)) return;
        Sound& s = sounds_[int(k)];
        if (s.voices.empty()) return;
        IXAudio2SourceVoice* voice = nullptr;
        for (auto* v : s.voices) {   // an idle voice, else the oldest one cut short
            XAUDIO2_VOICE_STATE st{};
            v->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (!st.BuffersQueued) { voice = v; break; }
        }
        if (!voice) { voice = s.voices[s.next++ % s.voices.size()]; voice->Stop(); voice->FlushSourceBuffers(); }
        XAUDIO2_BUFFER buf{};
        buf.AudioBytes = UINT32(s.pcm.size() * sizeof(float));
        buf.pAudioData = reinterpret_cast<const BYTE*>(s.pcm.data());
        buf.Flags = XAUDIO2_END_OF_STREAM;
        voice->SetVolume(gain);
        voice->SetFrequencyRatio(pitch);
        voice->SubmitSourceBuffer(&buf);
        voice->Start();
    }
private:
    struct Sound { Wave pcm; std::vector<IXAudio2SourceVoice*> voices; size_t next = 0; };
    IXAudio2* engine_ = nullptr;
    IXAudio2MasteringVoice* master_ = nullptr;
    std::array<Sound, size_t(LotSfx::Count)> sounds_{};
    std::atomic<bool> ready_{false};
};
}  // namespace lottery_sfx
