#pragma once
// Game side of the in-game lobby pipe (launcher: InGameLobbyHost.cs). One JSON object per line both ways.
// Game -> launcher: hello, open {w,h,scale}, close, mouse {k,x,y,b,mods,d}, key {t,vk,scan,ext,mods,rep},
//                   key {t:"char",text,mods}, ime {text,caret}, text {text}.
// Launcher -> game: hello, opened, close (the page asked), cursor {id}, caret {x,y,h,editing}, failed {message},
//                   phase {expedition} (on connect and on every change; the lobby doesn't open during an expedition).
// All pipe I/O runs on its own thread with overlapped I/O: a stuck launcher can never block the caller (the game's
// render or window thread). Sends are queued; mouse moves are dropped first when the queue backs up.
#include <Windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include "InGameLobbyShared.h"

namespace igl {
inline std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
inline std::string JsonText(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) { char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); out += b; }
            else out += c;
        }
    }
    return out + "\"";
}
// Flat objects only (what the launcher sends).
inline const char* JsonValue(const std::string& json, const char* key) {
    const std::string k = std::string("\"") + key + "\":";
    const auto at = json.find(k);
    return at == std::string::npos ? nullptr : json.c_str() + at + k.size();
}
inline long long JsonNumber(const std::string& json, const char* key, long long fallback = 0) {
    const char* v = JsonValue(json, key);
    return v ? std::strtoll(v, nullptr, 10) : fallback;
}
inline bool JsonBool(const std::string& json, const char* key) { const char* v = JsonValue(json, key); return v && std::strncmp(v, "true", 4) == 0; }
inline std::string JsonString(const std::string& json, const char* key) {
    const char* v = JsonValue(json, key);
    if (!v || *v != '"') return {};
    std::string out;
    for (++v; *v && *v != '"'; ++v) {
        if (*v != '\\') { out += *v; continue; }
        if (!*++v) break;
        switch (*v) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'u': {
            unsigned code = 0;
            for (int i = 0; i < 4 && v[1]; ++i) { ++v; code = code * 16 + static_cast<unsigned>(*v <= '9' ? *v - '0' : (*v | 0x20) - 'a' + 10); }
            if (code < 0x80) out += static_cast<char>(code);
            else if (code < 0x800) { out += static_cast<char>(0xC0 | (code >> 6)); out += static_cast<char>(0x80 | (code & 0x3F)); }
            else { out += static_cast<char>(0xE0 | (code >> 12)); out += static_cast<char>(0x80 | ((code >> 6) & 0x3F)); out += static_cast<char>(0x80 | (code & 0x3F)); }
            break;
        }
        default: out += *v;
        }
    }
    return out;
}

class Client {
public:
    struct Event { std::string op; long long cursor = 0; int x = 0, y = 0, h = 0; bool editing = false, expedition = false; std::string message; };

    ~Client() { Stop(); }

    void Start(DWORD pid, LUID adapter) {
        if (thread_.joinable()) return;
        pid_ = pid; adapter_ = adapter;
        stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        thread_ = std::thread([this] { Run(); });
    }
    void Stop() {
        if (!thread_.joinable()) return;
        SetEvent(stop_);
        thread_.join();
        CloseHandle(stop_); CloseHandle(wake_); stop_ = wake_ = nullptr;
    }
    bool Connected() const noexcept { return connected_.load(std::memory_order_acquire); }

    void Open(int width, int height, double scale) {
        char b[160]; std::snprintf(b, sizeof(b), "{\"op\":\"open\",\"w\":%d,\"h\":%d,\"scale\":%.4f}", width, height, scale);
        Send(b, false);
    }
    void Close() { Send("{\"op\":\"close\"}", false); }
    // k: move, ldown, lup, rdown, rup, mdown, mup, wheel, hwheel, leave. x/y in texture pixels; b: 1 left 2 right 4 middle held.
    void Mouse(const char* kind, int x, int y, int buttons, int mods, int delta = 0) {
        char b[200]; std::snprintf(b, sizeof(b), "{\"op\":\"mouse\",\"k\":\"%s\",\"x\":%d,\"y\":%d,\"b\":%d,\"mods\":%d,\"d\":%d}", kind, x, y, buttons, mods, delta);
        Send(b, std::strcmp(kind, "move") == 0);
    }
    // mods: 1 alt, 2 ctrl, 8 shift (DevTools protocol bits).
    void Key(bool down, int vk, int scan, bool extended, int mods, bool repeat) {
        char b[200]; std::snprintf(b, sizeof(b), "{\"op\":\"key\",\"t\":\"%s\",\"vk\":%d,\"scan\":%d,\"ext\":%s,\"mods\":%d,\"rep\":%s}",
            down ? "down" : "up", vk, scan, extended ? "true" : "false", mods, repeat ? "true" : "false");
        Send(b, false);
    }
    void Char(const std::wstring& text, int mods) { Send("{\"op\":\"key\",\"t\":\"char\",\"text\":" + JsonText(Utf8(text)) + ",\"mods\":" + std::to_string(mods) + "}", false); }
    void Ime(const std::wstring& composing, int caret) { Send("{\"op\":\"ime\",\"text\":" + JsonText(Utf8(composing)) + ",\"caret\":" + std::to_string(caret) + "}", false); }
    void Text(const std::wstring& text) { Send("{\"op\":\"text\",\"text\":" + JsonText(Utf8(text)) + "}", false); }

    bool Poll(Event& out) {
        std::lock_guard lock(mutex_);
        if (events_.empty()) return false;
        out = std::move(events_.front()); events_.pop_front();
        return true;
    }

private:
    void Send(std::string line, bool droppable) {
        if (!Connected()) return;
        {
            std::lock_guard lock(mutex_);
            if (outgoing_.size() >= 256) {
                // Backed up (launcher busy): mouse moves go first; nothing else is ever dropped silently.
                for (auto it = outgoing_.begin(); it != outgoing_.end(); ++it) if (it->second) { outgoing_.erase(it); break; }
                if (outgoing_.size() >= 512) return;
            }
            outgoing_.emplace_back(std::move(line) + "\n", droppable);
        }
        SetEvent(wake_);
    }
    void Push(Event e) { std::lock_guard lock(mutex_); if (events_.size() < 256) events_.push_back(std::move(e)); }
    void Received(const std::string& line) {
        Event e;
        e.op = JsonString(line, "op");
        if (e.op.empty()) return;
        e.cursor = JsonNumber(line, "id");
        e.x = static_cast<int>(JsonNumber(line, "x")); e.y = static_cast<int>(JsonNumber(line, "y")); e.h = static_cast<int>(JsonNumber(line, "h"));
        e.editing = JsonBool(line, "editing");
        e.expedition = JsonBool(line, "expedition");
        e.message = JsonString(line, "message");
        Push(std::move(e));
    }

    void Run() {
        while (WaitForSingleObject(stop_, 0) != WAIT_OBJECT_0) {
            HANDLE pipe = CreateFileW(kPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
            if (pipe == INVALID_HANDLE_VALUE) {
                if (WaitForSingleObject(stop_, GetLastError() == ERROR_PIPE_BUSY ? 500 : 2000) == WAIT_OBJECT_0) break;
                continue;
            }
            {
                std::lock_guard lock(mutex_);
                outgoing_.clear();
                char b[200];
                std::snprintf(b, sizeof(b), "{\"op\":\"hello\",\"version\":1,\"pid\":%lu,\"luidLow\":%lu,\"luidHigh\":%ld}\n", pid_, adapter_.LowPart, adapter_.HighPart);
                outgoing_.emplace_back(b, false);
            }
            connected_.store(true, std::memory_order_release);
            Push({"connected"});
            Serve(pipe);
            connected_.store(false, std::memory_order_release);
            CancelIo(pipe);
            CloseHandle(pipe);
            Push({"disconnected"});
            if (WaitForSingleObject(stop_, 1000) == WAIT_OBJECT_0) break;
        }
    }
    void Serve(HANDLE pipe) {
        OVERLAPPED read{}, write{};
        read.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        write.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        char buffer[4096];
        std::string incoming, writing;
        bool reading = false, writingNow = false, alive = true;
        auto startRead = [&] {
            ResetEvent(read.hEvent);
            if (!ReadFile(pipe, buffer, sizeof(buffer), nullptr, &read) && GetLastError() != ERROR_IO_PENDING) return false;
            reading = true; return true;
        };
        auto startWrite = [&] {
            if (writingNow) return true;
            {
                std::lock_guard lock(mutex_);
                if (outgoing_.empty()) return true;
                writing.clear();
                while (!outgoing_.empty() && writing.size() < 16384) { writing += outgoing_.front().first; outgoing_.pop_front(); }
            }
            ResetEvent(write.hEvent);
            if (!WriteFile(pipe, writing.data(), static_cast<DWORD>(writing.size()), nullptr, &write) && GetLastError() != ERROR_IO_PENDING) return false;
            writingNow = true; return true;
        };
        alive = startRead() && startWrite();
        while (alive) {
            HANDLE waits[] = {stop_, read.hEvent, write.hEvent, wake_};
            const DWORD r = WaitForMultipleObjects(4, waits, FALSE, INFINITE);
            if (r == WAIT_OBJECT_0) break;
            if (r == WAIT_OBJECT_0 + 1 && reading) {
                DWORD got = 0;
                reading = false;
                if (!GetOverlappedResult(pipe, &read, &got, FALSE) && GetLastError() != ERROR_MORE_DATA) { alive = false; break; }
                incoming.append(buffer, got);
                for (std::size_t nl; (nl = incoming.find('\n')) != std::string::npos;) {
                    Received(incoming.substr(0, nl));
                    incoming.erase(0, nl + 1);
                }
                if (incoming.size() > 65536) incoming.clear();
                alive = startRead();
            } else if (r == WAIT_OBJECT_0 + 2) {
                // Manual-reset: left signaled with nothing queued it would win every wait (lower index than wake_)
                // and nothing would ever be sent again.
                ResetEvent(write.hEvent);
                if (!writingNow) continue;
                DWORD put = 0;
                writingNow = false;
                if (!GetOverlappedResult(pipe, &write, &put, FALSE)) { alive = false; break; }
                alive = startWrite();
            } else if (r == WAIT_OBJECT_0 + 1) {
                ResetEvent(read.hEvent);
            } else if (r == WAIT_OBJECT_0 + 3) {
                alive = startWrite();
            } else if (r == WAIT_FAILED) alive = false;
        }
        CancelIo(pipe);
        DWORD n = 0;
        if (reading) GetOverlappedResult(pipe, &read, &n, TRUE);
        if (writingNow) GetOverlappedResult(pipe, &write, &n, TRUE);
        CloseHandle(read.hEvent); CloseHandle(write.hEvent);
    }

    DWORD pid_ = 0;
    LUID adapter_{};
    HANDLE stop_ = nullptr, wake_ = nullptr;
    std::thread thread_;
    std::atomic_bool connected_{false};
    std::mutex mutex_;
    std::deque<std::pair<std::string, bool>> outgoing_;
    std::deque<Event> events_;
};
}
