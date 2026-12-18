// AbyssPreview only: plays the game's own menu sounds (extracted to sounds\cursor|decide|back.wav next to
// the exe) for the UI cues, the same mapping dll_main.cpp uses with Wwise in game. No files = silent.
#pragma once
#include <Windows.h>
#include <xaudio2.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace preview_sound {
class Player {
public:
    enum Kind { Cursor, Decide, Back, Count };
    bool Init(const std::wstring& dir) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(XAudio2Create(&engine_, 0, XAUDIO2_DEFAULT_PROCESSOR)) || FAILED(engine_->CreateMasteringVoice(&master_))) return false;
        static const wchar_t* names[Count] = {L"cursor.wav", L"decide.wav", L"back.wav"};
        for (int k = 0; k < Count; ++k) {
            Sound& s = sounds_[k];
            if (!Load(dir + L"\\" + names[k], s)) continue;
            for (auto& v : s.voices) if (FAILED(engine_->CreateSourceVoice(&v, &s.format))) v = nullptr;
        }
        return true;
    }
    void Play(Kind k) {
        Sound& s = sounds_[k];
        if (s.pcm.empty()) return;
        IXAudio2SourceVoice* voice = nullptr;
        for (auto* v : s.voices) {   // an idle voice, else the next one round robin
            if (!v) continue;
            XAUDIO2_VOICE_STATE st{}; v->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (!st.BuffersQueued) { voice = v; break; }
        }
        if (!voice) { voice = s.voices[s.next++ % s.voices.size()]; if (!voice) return; voice->Stop(); voice->FlushSourceBuffers(); }
        XAUDIO2_BUFFER buf{};
        buf.AudioBytes = UINT32(s.pcm.size()); buf.pAudioData = s.pcm.data(); buf.Flags = XAUDIO2_END_OF_STREAM;
        voice->SubmitSourceBuffer(&buf);
        voice->Start();
    }
    int Loaded() const { int n = 0; for (auto& s : sounds_) n += !s.pcm.empty(); return n; }
private:
    struct Sound { WAVEFORMATEX format{}; std::vector<BYTE> pcm; std::array<IXAudio2SourceVoice*, 6> voices{}; size_t next = 0; };
    IXAudio2* engine_ = nullptr;
    IXAudio2MasteringVoice* master_ = nullptr;
    std::array<Sound, Count> sounds_{};
    static bool Load(const std::wstring& path, Sound& s) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        std::vector<BYTE> d((std::istreambuf_iterator<char>(f)), {});
        if (d.size() < 12 || memcmp(d.data(), "RIFF", 4) || memcmp(d.data() + 8, "WAVE", 4)) return false;
        bool fmt = false;
        for (size_t p = 12; p + 8 <= d.size();) {
            uint32_t len; memcpy(&len, d.data() + p + 4, 4);
            const BYTE* body = d.data() + p + 8;
            if (p + 8 + len > d.size()) break;
            if (!memcmp(d.data() + p, "fmt ", 4) && len >= 16) { memcpy(&s.format, body, 16); s.format.cbSize = 0; fmt = s.format.wFormatTag == WAVE_FORMAT_PCM; }
            else if (!memcmp(d.data() + p, "data", 4)) s.pcm.assign(body, body + len);
            p += 8 + len + (len & 1);
        }
        if (!fmt) s.pcm.clear();
        return !s.pcm.empty();
    }
};
}  // namespace preview_sound
