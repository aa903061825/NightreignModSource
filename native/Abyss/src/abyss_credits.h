#pragma once
#include <windows.h>
#include <d3d12.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "imgui.h"

class SrvHeap;
class SpriteBank;
struct UiInput;
namespace abyss_credits {
struct Supporter { std::string name; int tier = 0; bool early = false; std::string since; };
// Strict bounded JSON/UTF-8 decoder, shared by the live reader and offline checks.
bool Parse(const std::string& json, std::vector<Supporter>& out);
bool FetchLive(std::vector<Supporter>& out);
std::vector<Supporter> Sample();
struct Motion {
    float elapsed = 0, offset = 0, ending = 0;
    bool Advance(float dt, bool fast, float distance, bool ready);
    float Alpha() const;
};

// Separate ImGui context: the ordinary Abyss atlas remains immutable. The credits
// context is lazy and never receives NewFrame()/Render() while closed.
class Roll {
public:
    Roll();
    ~Roll();
    // art: Abyss's sprite bank (the night field, vortex, glow) for the background; null draws it without them.
    void Configure(ID3D12Device*, ID3D12CommandQueue*, int frames, DXGI_FORMAT, SrvHeap*, const std::wstring& dir,
                   SpriteBank* art = nullptr);
    void Open(bool live = true);
    bool Active() const { return active_; }
    bool Build(const UiInput&, ImVec2 size);
    bool Render(ID3D12GraphicsCommandList*, UINT frameSlot);
    void Shutdown();
    std::function<void(size_t, const char*)> onList;
    // the music box's linear gain, asked as the roll opens (in game: the music volume setting); unset = 1,
    // 0 = silent.
    std::function<float()> musicGain;
    int MusicState() const;   // abyss_credits::music::State()
    void Skip(float seconds); // preview shots: start the roll this far in, once the names are laid out
    std::string error;
    size_t NameCount() const;
    unsigned MissingGlyphs() const;
    unsigned TextureCreates() const;
    unsigned TextureUpdates() const;
    float EndTime() const;
    const char* Source() const;
    const std::string& FontSources() const;
private:
    struct Impl;
    std::unique_ptr<Impl> p_;
    bool active_ = false;
};
}
