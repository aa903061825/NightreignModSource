#pragma once
#include <string>

// System "open files" dialog for adding stickers from the settings panel. It runs
// on its own thread so the game keeps rendering; picked files are copied into the
// custom folder by library::Import.
namespace ew::picker {
// No-op while a picker is already open. game = window to centre on and return focus to.
void Open(void* game);
bool Busy();
// Moves a custom sticker to the Recycle Bin on a worker thread; the result arrives as a notice.
void Recycle(const std::wstring& file);
// One-shot result text for the panel's status line.
bool TakeNotice(std::string& out);
}
