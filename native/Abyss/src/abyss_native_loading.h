#pragma once
#include "abyss_loading.h"
#include "abyss_native_menu.h"
#include <algorithm>

namespace abyss_loading {
using Address = std::uintptr_t;
using Tick = unsigned long long;
using LogFn = void (*)(const char*, ...);
constexpr unsigned Menu = 0x3C149D8, Game = 0x3C13258, World = 0x3C123F8;
constexpr unsigned MenuVT = 0x2C3AD00, DataVT = 0x2C3ACB8, TaskVT = 0x2C3E118;
constexpr unsigned ScreenVT = 0x2C5D290, KnowledgeVT = 0x2C5D100;
constexpr unsigned Now3 = 0x2C3A940, Now2 = 0x2C3A968, Fade = 0x2C3A8A0;
constexpr unsigned Hub = 0x0A000000;
constexpr bool Valid(unsigned map) { return map && map != 0xffffffffu; }

struct Reader {
    Address image;
    abyss_menu::ReadMemory read = abyss_menu::ReadProcess;
    void* context = nullptr;
    template<class T> bool Get(Address p, T& v) const {
        return p >= 0x10000 && p < 0x0000800000000000ull && read(context, p, &v, sizeof v);
    }
    template<class T> T Value(Address p) const { T v{}; return Get(p,v) ? v : T{}; }
    unsigned Map(unsigned root, unsigned offset) const {
        const Address p = Value<Address>(image + root);
        return p ? Value<unsigned>(p + offset) : 0;
    }
    bool Guard() const {
        // Check the actual menu slot test, the screen's data link and the GameMan map setter.
        constexpr unsigned char slot[] = {0x48,0x83,0xbb,0xa8,7,0,0,0};
        constexpr unsigned char link[] = {0x48,0x8b,0x83,0xe8,0x0d,0,0,0x80,0x78,0x11,0};
        constexpr unsigned char map[] = {0x48,0x8b,5,1,0x2d,0x56,3,0x8b,0x11,0x89,0x50,0x14};
        unsigned char buf[16]{};
        auto matches = [&](unsigned rva, const auto& sig) {
            return read(context,image+rva,buf,sizeof sig) && std::memcmp(buf,sig,sizeof sig)==0;
        };
        return abyss_menu::GuardGame(image,read,context) && matches(0x7B6103,slot) &&
               matches(0x9DCDAB,link) && matches(0x6B0550,map);
    }
};

enum class State { Idle, Request, Waiting, FadeOnly, Unexpected, Unreadable, Closing, Active };
inline const char* Name(State s) {
    constexpr const char* names[] = {"idle","request","no_screen","fade","unexpected","read_race","closing","now_loading"};
    return names[int(s)];
}
struct Sample {
    State state = State::Idle;
    Address task = 0, screen = 0;
    unsigned asset = 0, vt = 0, request = 0, closing = 0, stage = ~0u;
    unsigned world = 0, pending = 0, generated = 0;
};

// Only the concrete screen in CSMenuMan's loading slot can turn the UI on.
// The task owns a copy of the resource descriptor even after LoadingScreenData resets.
inline State Inspect(const Reader& r, Sample& s) {
    Address m = 0;
    if (!r.Get(r.image+Menu,m)) return State::Unreadable;
    if (!m) return State::Idle;
    if (!r.Get(m+0x7A8,s.task)) return State::Unreadable;
    std::uint16_t flags = 0;
    if (!r.Get(m+0x740,flags)) return State::Unreadable;
    s.request = flags & 255;
    s.closing = flags >> 8;
    if (!s.task && !s.request) return State::Idle;
    s.pending = r.Map(Game,0x14);
    s.stage = r.Value<unsigned>(m+0x744);
    if (r.Value<Address>(m)!=r.image+MenuVT || r.Value<Address>(m+0x730)!=r.image+DataVT)
        return State::Unexpected;
    if (!s.task) return State::Request;
    Address name = 0;
    if (!r.Get(s.task+0x60,name) || !r.Get(s.task+0x130,s.screen)) return State::Unreadable;
    s.asset = unsigned(name-r.image);
    if (r.Value<Address>(s.task)!=r.image+TaskVT) return State::Unexpected;
    if (name==r.image+Fade) return State::FadeOnly;
    if (name!=r.image+Now3 && name!=r.image+Now2) return State::Unexpected;
    if (!s.screen) return State::Waiting;
    Address vt = 0, data = 0;
    unsigned result = 0;
    std::uint8_t closed = 0;
    if (!r.Get(s.screen,vt) || !r.Get(s.screen+0xDE8,data) ||
        !r.Get(s.screen+0x1F8,result) || !r.Get(s.screen+0xDF4,closed)) return State::Unreadable;
    s.vt = unsigned(vt-r.image);
    if ((vt!=r.image+ScreenVT && vt!=r.image+KnowledgeVT) || data!=m+0x730) return State::Unexpected;
    // The menu thread can retire either object during this read. Never carry a stale positive forward.
    if (r.Value<Address>(s.task+0x130)!=s.screen || r.Value<Address>(m+0x7A8)!=s.task ||
        r.Value<Address>(r.image+Menu)!=m) return State::Unreadable;
    // +741 requests a close. 9DCD20 can defer it, so wait for the actual close or terminal result.
    return closed || result>1 || !s.request ? State::Closing : State::Active;
}

inline Kind Destination(unsigned from, unsigned to) {
    if (to==Hub && from!=Hub) return Kind::Roundtable;
    switch (to>>24) {
    case 60: return Kind::Sortie;
    case 16: case 18: case 19: return Kind::Nightlord;
    default: return Kind::Other; // includes the m12 gate and m10 -> m10
    }
}
inline const char* Name(Kind k) {
    constexpr const char* names[] = {"other","sortie","roundtable","nightlord"};
    return names[int(k)];
}

enum class Source { Fallback, Unbound, Present };
inline const char* Name(Source src) {
    return src==Source::Present ? "present" : src==Source::Unbound ? "prebind" : "fallback";
}

// Writers are serialized by gRenderMx. The game thread only leaves the latest map in a mailbox.
struct Observer {
    Reader reader{};
    LogFn log = nullptr;
    std::atomic<unsigned> mailbox{0};
    State previous = State::Idle;
    unsigned lastWorld = 0, sequence = 0;
    Tick lastSample = 0;
    struct Episode {
        Address task = 0, screen = 0;
        Tick start = 0, lastPresent = 0, maxGap = 0, maxSampleGap = 0;
        unsigned from = 0, pending = 0, generated = 0, arrived = 0, stage = ~0u;
        unsigned presents = 0, prebind = 0, frames = 0, submitted = 0, fallback = 0;
        bool closeRequested = false, conflict = false;
        unsigned To() const { return arrived ? arrived : generated ? generated : pending; }
        unsigned Proof() const { return arrived ? 3 : generated ? 2 : pending ? 1 : 0; }
        const char* Evidence() const {
            constexpr const char* labels[] = {"none","pending","generation","world"};
            return labels[Proof()];
        }
        const char* Ambiguity() const {
            if (conflict) return "map_conflict";
            if (!To()) return "no_target";
            if (from==Hub && To()==Hub) return "training_or_hub_reload";
            if (from==To()) return "same_map";
            if (Destination(from,To())==Kind::Other) return "other_area";
            if (!arrived && !generated) return "pending_only";
            if ((To()>>24)==60) return "sortie_or_rejoin";
            return "none";
        }
        void Observe(const Sample& s) {
            if (Valid(s.pending)) pending = s.pending;
            if (Valid(s.generated)) generated = s.generated;
            // The departing field can still change tiles. A new area (or the exact
            // requested tile) is stronger evidence than the old world's coordinates.
            if (Valid(s.world) && s.world!=from &&
                ((s.world>>24)!=(from>>24) || s.world==pending || s.world==generated))
                arrived = s.world;
            if ((Valid(generated) && Valid(pending) && (generated>>24)!=(pending>>24)) ||
                (arrived && (generated || pending) && (arrived>>24)!=((generated ? generated : pending)>>24)))
                conflict = true;
        }
    } e;

    void Init(Address image, LogFn write) {
        log = write;
        reader.image = image;
        if (!reader.Guard()) reader.image = 0;
        log("ABYSS_LOADING|event=init|enabled=%u|menu_rva=%08X|slot=7A8|guard=%s",
            unsigned(reader.image!=0),Menu,reader.image ? "ok" : "image_or_signature_mismatch");
    }
    void WorldGeneration(unsigned map) {
        if (Valid(map)) mailbox.store(map,std::memory_order_relaxed);
    }
    void Report(const char* event, Tick now, Source source, const Sample& s) const {
        log("ABYSS_LOADING|event=%s|id=%u|type=%s|elapsed_ms=%llu|present=%u|prebind=%u|ui_frames=%u|submitted=%u|fallback=%u|max_present_gap_ms=%llu|max_sample_gap_ms=%llu|via=%s|state=%s|from=%08X|to=%08X|evidence=%s|ambiguous=%s|pending=%08X|gen=%08X|arrived=%08X|world=%08X|stage=%d|close_seen=%u|tick=%llu",
            event,sequence,Name(Destination(e.from,e.To())),now-e.start,e.presents,e.prebind,e.frames,e.submitted,e.fallback,
            e.maxGap,e.maxSampleGap,Name(source),Name(s.state),e.from,e.To(),e.Evidence(),e.Ambiguity(),
            e.pending,e.generated,e.arrived,s.world,int(e.stage),unsigned(e.closeRequested),now);
    }
    void Step(const Sample& s, Tick now, Source source) {
        const bool active = s.state==State::Active;
        const bool boundary = e.screen && (!active || s.screen!=e.screen || s.task!=e.task);
        const Tick gap = lastSample ? now-lastSample : 0;
        lastSample = now;
        if (boundary) {
            // The first off sample may be the first one with the new map.
            if (!active && (!s.task || s.task==e.task)) e.Observe(s);
            e.maxGap = (std::max)(e.maxGap,now-e.lastPresent);
            e.maxSampleGap = (std::max)(e.maxSampleGap,gap);
            detail::snapshot.store({},std::memory_order_relaxed);
            Report("end",now,source,s);
            if (e.arrived) lastWorld = e.arrived;
            else if (e.generated) lastWorld = e.generated;
            e = {};
        }
        if (!active) {
            const bool preparing = s.state==State::Request || s.state==State::Waiting;
            if (preparing) {
                if (s.task && e.task && s.task!=e.task) e = {};
                e.task = s.task;
                e.from = lastWorld;
                e.Observe(s);
            } else {
                e = {};
                if (!boundary && s.state==State::Idle && Valid(lastWorld) && Valid(s.world) &&
                    (lastWorld>>24)!=(s.world>>24))
                    log("ABYSS_LOADING|event=map_only|via=%s|from=%08X|world=%08X|tick=%llu|active=0",
                        Name(source),lastWorld,s.world,now);
                if (Valid(s.world)) lastWorld = s.world;
            }
            if ((s.state!=previous && s.state!=State::Idle && s.state!=State::Closing) ||
                (s.generated && !boundary) || (!preparing && previous==State::Waiting && !boundary))
                log("ABYSS_LOADING|event=excluded|via=%s|state=%s|previous=%s|asset=%08X|vt=%08X|request=%u|close=%u|stage=%d|world=%08X|pending=%08X|gen=%08X|tick=%llu",
                    Name(source),Name(s.state),Name(previous),s.asset,s.vt,s.request,s.closing,int(s.stage),s.world,s.pending,s.generated,now);
        } else {
            const bool begin = !e.screen;
            if (begin) {
                if (e.task && e.task!=s.task) e = {};
                ++sequence;
                e.task = s.task;
                e.screen = s.screen;
                e.start = e.lastPresent = now;
                e.from = lastWorld;
            }
            const auto before = e.To();
            const auto proof = e.Proof();
            e.Observe(s);
            e.stage = s.stage;
            e.closeRequested |= s.closing!=0;
            e.maxSampleGap = (std::max)(e.maxSampleGap,gap);
            if (source==Source::Fallback) ++e.fallback;
            else {
                ++e.presents;
                if (source==Source::Unbound) ++e.prebind;
                e.maxGap = (std::max)(e.maxGap,now-e.lastPresent);
                e.lastPresent = now;
            }
            detail::snapshot.store({true,Destination(e.from,e.To()),std::uint16_t(sequence),
                                    std::uint32_t(now-e.start)},std::memory_order_relaxed);
            if (begin) {
                Report("begin",now,source,s);
                log("ABYSS_LOADING|event=screen|id=%u|asset=%08X|vt=%08X|request=%u|close=%u",sequence,s.asset,s.vt,s.request,s.closing);
            } else if (before!=e.To() || proof!=e.Proof()) Report("target",now,source,s);
        }
        previous = s.state;
    }
    void Poll(Source source) {
        if (!reader.image) return;
        const Tick now = GetTickCount64();
        if (source==Source::Fallback && now-lastSample<100) return;
        Sample s;
        s.state = Inspect(reader,s);
        s.world = reader.Map(World,0x2C);
        s.generated = mailbox.exchange(0,std::memory_order_relaxed);
        Step(s,now,source);
    }
    void BuildFrame() { if (e.screen) ++e.frames; }
    void Submitted() { if (e.screen) ++e.submitted; }
};
} // namespace abyss_loading
