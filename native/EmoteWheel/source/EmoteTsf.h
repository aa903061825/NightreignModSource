#pragma once
#include <windows.h>
#include <string>
#include <vector>

// Text input through TSF for the chat box and the panel's text fields.
// nightreign.exe calls ImmDisableIME, which leaves the window an IMM context
// with no IME behind it, so IMM-only input never turns Chinese on (Microsoft
// Pinyin stays dead). TSF still activates on that thread: while typing, the
// window gets its own document and the IME writes into it; committed text is
// taken out and fed to ImGui like typed characters.
// Window thread only (TSF is bound to the thread that owns the window).
namespace tsf {
using Changed = void (*)();       // after the IME edited the document; post, don't edit from it
using CaretRect = RECT (*)();     // caret rectangle in client coordinates

// feedKeys: the thread's IME is disabled (ImmDisableIME), so Windows no longer
// hands keystrokes to the IME; the window procedure passes them with Key().
// stage names the step that failed (nullptr on success).
HRESULT Open(HWND window, Changed changed, CaretRect caret, bool feedKeys, const char*& stage) noexcept;
void Close() noexcept;
bool IsOpen() noexcept;
// WM_KEYDOWN/WM_KEYUP while open with feedKeys: true when the IME took the key
// (the window procedure then drops it and the WM_CHAR already made from it).
bool Key(UINT message, WPARAM w, LPARAM l) noexcept;
// Moves committed text (everything before the composition) out of the
// document; composition gets the text still being composed.
void Take(std::wstring& committed, std::wstring& composition);

// UI-less input : in fullscreen the input method's own candidate window takes the
// game's place and the game drops to the desktop. While Hide() says so, the IME is told not
// to show its windows (ITfUIElementSink::BeginUIElement) and the candidate page goes to
// Publish for the overlay to draw: items empty = no list. Set up once on the window thread,
// kept for the life of the process (the IMM path keeps doing the typing).
using HideUi = bool (*)();
using PublishCandidates = void (*)(const std::vector<std::wstring>& items, int selected);
struct UiStats { unsigned begun = 0, hidden = 0, lists = 0, updates = 0; };
HRESULT WatchUi(HideUi hide, PublishCandidates publish, const char*& stage) noexcept;
UiStats TakeUiStats() noexcept;   // since the last call
}
