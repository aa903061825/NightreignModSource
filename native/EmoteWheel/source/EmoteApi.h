#pragma once
#include <Windows.h>
#include <cstdint>
#include <cstddef>
#include "EmoteChat.h"
#include "EmoteProtocol.h"
#include <string>
namespace ew {
using Choice = protocol::Choice; // native gesture and/or sticker (SHA-256 of the file)
using Hash = protocol::Hash;
struct Member { std::uint64_t id=0,actor=0,handle=0; bool local=false; char name[96]{}; };
struct Popup { Member member{}; Choice choice{}; std::uint64_t serial=0,receivedAt=0,expiresAt=0; bool remote=false; };
enum class SubmitFailure : std::uint32_t { None, RosterUnavailable, Cooldown, GestureUnavailable, InvalidChoice, StickerUnavailable, Muted };
struct Snapshot {
    bool transportReady=false,rosterReady=false,gestureReady=false;
    SubmitFailure lastSubmitFailure=SubmitFailure::None;
    std::uint32_t memberCount=0,connectedPeers=0,compatiblePeers=0,popupCount=0;
    std::uint64_t self=0,tx=0,rx=0,acks=0,rejected=0;
    std::uint64_t transferIncoming=0,transferStreams=0,transferCompleted=0,transferFailed=0,bytesSent=0,bytesReceived=0;
    std::uint64_t chatSent=0,chatReceived=0,chatAcks=0,chatExpired=0,chatRejected=0;
    Member members[16]{}; Popup popups[16]{}; char status[192]{};
};
// Sticker transfer state for the UI: 0 none, 1 queued, 2 receiving, 3 failed.
int StickerTransfer(const Hash& hash,float& progress) noexcept;
// UI submits only; game calls are dispatched from the game's own update callback.
bool QueueGesture(int gesture) noexcept;
bool GestureReady() noexcept;
std::uint64_t GesturesDispatched() noexcept;
void Trace(const char* stage,const char* format,...) noexcept;
void NetworkTick() noexcept;
bool NetworkSubmit(const Choice& choice) noexcept;
// A sticker a mod triggered (EmoteMods.cpp, which also keeps its rate). Wait: try again shortly. `mod` = its cleaned name.
enum class ModSubmit { Sent, Wait, NoParty, Unavailable, Muted };
ModSubmit NetworkSubmitMod(const Choice& choice, const char* mod) noexcept;
void NetworkSnapshot(Snapshot& output) noexcept;
// Cheap per-frame check: is any party popup showing (the overlay idles otherwise)?
bool NetworkPopupActive() noexcept;
// Party chat (quick phrases and typed lines) on the same private channel. Text
// must be chat::Clean(). Without a party the line is kept locally (LocalOnly).
chat::SubmitResult ChatSubmit(const std::string& text, bool phrase) noexcept;
// Lines newer than `after`, oldest first; returns how many were copied.
std::size_t ChatLines(std::uint64_t after, chat::Line* out, std::size_t capacity) noexcept;
// Newest line serial (cheap, for the idle check).
std::uint64_t ChatSerial() noexcept;
// DllMain, before the game starts: ImmDisableIME stops disabling (see EmoteOverlay.cpp).
void HoldImeOpen() noexcept;
void StartOverlay(HMODULE module) noexcept;
void OverlayTick() noexcept;
}
