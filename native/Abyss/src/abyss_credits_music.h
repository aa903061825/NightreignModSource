// Credits music box. Stereo synthesis with a fade-in,
// 1.7x while held and closing chord, synthesized here as a stereo stream. A worker renders ~21 ms blocks a few ahead
// into an XAudio2 voice (xaudio2_9.dll loaded on demand, as the wheel's sounds do) and sleeps while nothing plays.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace abyss_credits::music {
constexpr int kRate = 48000;

// The synthesizer alone, so the tests can render it offline.
class Synth {
public:
    Synth();
    ~Synth();
    void Start(float gain);   // from the first beat, fading in over 1.8 s; gain is linear (the game's music volume)
    void Fast(bool on);       // the tune at 1.7x while the roll is held
    void Finish();            // no more notes; the closing chord
    void Stop();              // fades out over 0.4 s
    bool Done() const { return stopping_ && fade_ <= 0; }
    void Render(float* lr, std::size_t frames);   // interleaved stereo
    static float RoomPowerGain();   // tests: white noise through the room as mixed in, power out / power in
private:
    struct Partial { double c2, y1, y2; float peak, env, mul; int attack, life; };
    struct Tine { std::int64_t start; float l, r; int count; Partial p[4]; };
    struct Reverb;
    void Add(int midi, double at, float level, float length, float pan);
    void Schedule(std::int64_t until);
    std::vector<Tine> live_;
    Reverb* room_;
    std::int64_t now_ = 0;
    double anchorTime_ = 0, anchorBeat_ = 0, perBeat_ = 0;
    std::size_t next_ = 0;
    bool fast_ = false, finished_ = true, stopping_ = true;
    float gain_ = 0, fade_ = 0, fadeStep_ = 0, limit_ = 0;
};

// The one player, shared by every opening of the roll. gain <= 0 stays silent.
void Play(float gain);
void Fast(bool on);
void Finish();
void Stop();
int State();   // -1 never asked, 0 no audio device, 1 playing or ready
}
