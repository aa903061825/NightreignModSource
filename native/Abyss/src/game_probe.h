// Runtime RTTI lookup + vtable call counters for game classes (used to find which virtual function of
// CS::MatchingTopDialog runs every frame while the expedition screen is open).
#pragma once
#include <cstdint>
#include <string>

namespace probe {

// Finds the primary vtable of an MSVC RTTI class (e.g. ".?AVMatchingTopDialog@CS@@") in the main module.
// Returns nullptr when not found; `count` receives the number of entries that point into executable memory.
void** FindVtable(const char* mangledName, int* count);

// Swaps every entry of `vt` (up to 64) for a counting thunk. Counts are readable with Count().
bool Instrument(int slot, void** vt, int count);
// Same thunk for a single entry: counts calls of vt[index] and records `this` into LastThis(slot).
bool InstrumentOne(int slot, void** vt, int index);
uint64_t Count(int slot, int index);
int Entries(int slot);
void* LastThis(int slot);  // `this` of the most recent instrumented call

}  // namespace probe
