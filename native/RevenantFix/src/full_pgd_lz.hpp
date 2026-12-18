#pragma once

// Base-dictionary LZ coding for the periodic full PlayerGameData publication
// (encoding 3, ).
//
// The XOR delta (full_pgd_delta.hpp) only sees bytes that stayed at the same
// offset. One inserted record shifts every later byte and the delta grows to
// tens of KB (field observation: 20-35 KB per second for minutes). Here the base the
// receiver holds and the bytes rebuilt so far form one window, and a record
// copies from anywhere in it: a shift costs one record, and a keyframe (no
// base) still finds the repeats inside the body. The payload stays opaque. No
// Windows or game dependency, so the offline tests run the production code.
//
// Wire form: records of
//   LEB128 literalLength, literal bytes,
//   LEB128 matchLength,
//   if matchLength != 0: LEB128 sourceCode,
// until the decoded length equals the target size.
// Window position p is base[p] for p < baseSize, else output[p - baseSize].
// A match's shift is source - (baseSize + outPos). Two recent shifts are kept,
// both -baseSize at the start (the same offset in the base):
//   sourceCode 0: the latest shift again;
//   sourceCode 1: the one before it (the two swap);
//   sourceCode n >= 2: source = baseSize + outPos + latest + unzigzag(n - 2);
//     the latest becomes the one before it.
// So an unchanged or uniformly shifted stretch costs one byte of source, and
// so does coming back to it after an edit copied from somewhere else. A record
// never has both lengths zero, a copy source lies before the byte being
// written (an overlapping copy repeats bytes), and the decoder requires every
// input byte to be consumed.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>

#include "full_pgd_delta.hpp"

namespace revenantfix::internal {

inline constexpr uint16_t kBhrcFullPgdDeltaEncodingLz = 3;
// A copy at the expected source pays off sooner than one found by hash.
inline constexpr uint32_t kBhrcFullPgdLzMinRepMatch = 4;
inline constexpr uint32_t kBhrcFullPgdLzMinMatch = 8;
inline constexpr uint32_t kBhrcFullPgdLzHashBits = 16;
inline constexpr uint32_t kBhrcFullPgdLzChainDepth = 24;
// Stop searching once a match is this long.
inline constexpr uint32_t kBhrcFullPgdLzGoodEnough = 1024;
inline constexpr uint32_t kBhrcFullPgdLzNone = 0xffffffffu;

inline uint32_t BhrcFullPgdLzHash(const uint8_t* bytes) {
  uint32_t value = 0;
  std::memcpy(&value, bytes, sizeof(value));
  return (value * 2654435761u) >> (32 - kBhrcFullPgdLzHashBits);
}

inline uint32_t BhrcFullPgdLzZigzag(int64_t value) {
  return static_cast<uint32_t>(
      (static_cast<uint64_t>(value) << 1) ^ static_cast<uint64_t>(value >> 63));
}

inline int64_t BhrcFullPgdLzUnzigzag(uint32_t value) {
  return static_cast<int64_t>(value >> 1) ^ -static_cast<int64_t>(value & 1u);
}

// Bytes from window position `source` that equal next[at...], at most `limit`.
// The encoder knows all of `next`, so a source inside it reads the true bytes;
// they equal what the decoder has rebuilt by then because source < at.
inline uint32_t BhrcFullPgdLzMatchLength(
    const uint8_t* base, uint32_t base_size, const uint8_t* next,
    uint32_t source, uint32_t at, uint32_t limit) {
  uint32_t length = 0;
  while (length < limit) {
    const uint32_t from = source + length;
    const uint8_t* a = from < base_size ? base + from : next + (from - base_size);
    const uint32_t run_end = from < base_size ? base_size - from : limit - length;
    const uint32_t run = run_end < limit - length ? run_end : limit - length;
    const uint8_t* b = next + at + length;
    uint32_t same = 0;
    while (same + 8 <= run) {
      uint64_t x = 0;
      uint64_t y = 0;
      std::memcpy(&x, a + same, 8);
      std::memcpy(&y, b + same, 8);
      if (x != y) break;
      same += 8;
    }
    while (same < run && a[same] == b[same]) ++same;
    length += same;
    if (same < run) break;
  }
  return length;
}

// Returns the encoded size, or 0 when it would not fit in `capacity` (or the
// scratch tables cannot be allocated): the caller then uses another encoding.
inline uint32_t EncodeBhrcFullPgdLz(
    const uint8_t* base, uint32_t base_size, const uint8_t* next,
    uint32_t next_size, uint8_t* out, uint32_t capacity) {
  if (next == nullptr || next_size == 0 || out == nullptr || capacity == 0) {
    return 0;
  }
  if (base == nullptr) base_size = 0;
  if (static_cast<uint64_t>(base_size) + next_size > 0x3fffffffull) return 0;
  const uint32_t window = base_size + next_size;
  auto* head = static_cast<uint32_t*>(::operator new(
      sizeof(uint32_t) << kBhrcFullPgdLzHashBits, std::nothrow));
  auto* chain = static_cast<uint32_t*>(::operator new(
      sizeof(uint32_t) * static_cast<size_t>(window), std::nothrow));
  if (head == nullptr || chain == nullptr) {
    ::operator delete(head);
    ::operator delete(chain);
    return 0;
  }
  std::memset(head, 0xff, sizeof(uint32_t) << kBhrcFullPgdLzHashBits);
  auto insert = [&](uint32_t position) {
    const uint8_t* bytes = nullptr;
    if (position < base_size) {
      if (base_size - position < 4) return;
      bytes = base + position;
    } else {
      if (next_size - (position - base_size) < 4) return;
      bytes = next + (position - base_size);
    }
    const uint32_t hash = BhrcFullPgdLzHash(bytes);
    chain[position] = head[hash];
    head[hash] = position;
  };
  for (uint32_t position = 0; position + 4 <= base_size; ++position) {
    insert(position);
  }

  uint32_t cursor = 0;
  bool ok = true;
  auto put_literals = [&](uint32_t from, uint32_t to) {
    const uint32_t length = to - from;
    if (!BhrcFullPgdDeltaPutVarint(out, capacity, &cursor, length) ||
        capacity - cursor < length) {
      return false;
    }
    std::memcpy(out + cursor, next + from, length);
    cursor += length;
    return true;
  };

  // The two recent shifts (see the wire form); [0] is the latest.
  int64_t shifts[2] = {-static_cast<int64_t>(base_size),
                       -static_cast<int64_t>(base_size)};
  uint32_t literal_start = 0;
  uint32_t at = 0;
  uint32_t inserted = 0;  // next positions below this are in the tables
  while (at < next_size) {
    const uint32_t here = base_size + at;
    const uint32_t limit = next_size - at;
    uint32_t best_length = 0;
    uint32_t best_source = 0;
    int64_t best_score = 0;  // length minus the source code's extra bytes
    for (int recent = 0; recent < 2; ++recent) {
      if (recent == 1 && shifts[1] == shifts[0]) break;
      const int64_t source = static_cast<int64_t>(here) + shifts[recent];
      if (source < 0 || source >= static_cast<int64_t>(here)) continue;
      const uint32_t length = BhrcFullPgdLzMatchLength(
          base, base_size, next, static_cast<uint32_t>(source), at, limit);
      if (length >= kBhrcFullPgdLzMinRepMatch &&
          static_cast<int64_t>(length) > best_score) {
        best_length = length;
        best_source = static_cast<uint32_t>(source);
        best_score = length;
      }
    }
    if (best_length < kBhrcFullPgdLzGoodEnough && limit >= 4) {
      uint32_t candidate = head[BhrcFullPgdLzHash(next + at)];
      for (uint32_t depth = 0;
           candidate != kBhrcFullPgdLzNone && depth < kBhrcFullPgdLzChainDepth;
           ++depth, candidate = chain[candidate]) {
        const uint32_t length = BhrcFullPgdLzMatchLength(
            base, base_size, next, candidate, at, limit);
        // An explicit source costs about three bytes more than a recent one.
        if (length >= kBhrcFullPgdLzMinMatch &&
            static_cast<int64_t>(length) - 3 > best_score) {
          best_length = length;
          best_source = candidate;
          best_score = static_cast<int64_t>(length) - 3;
          if (best_length >= kBhrcFullPgdLzGoodEnough) break;
        }
      }
    }
    if (best_length == 0) {
      if (at >= inserted) {
        insert(here);
        inserted = at + 1;
      }
      ++at;
      continue;
    }
    // Take back literal bytes the match also covers (the shift stays).
    while (at > literal_start && best_source > 0) {
      const uint32_t before = best_source - 1;
      const uint8_t byte =
          before < base_size ? base[before] : next[before - base_size];
      if (byte != next[at - 1]) break;
      --best_source;
      --at;
      ++best_length;
    }
    const int64_t shift = static_cast<int64_t>(best_source) -
                          static_cast<int64_t>(base_size + at);
    uint32_t code = 0;
    if (shift == shifts[0]) {
      code = 0;
    } else if (shift == shifts[1]) {
      code = 1;
      shifts[1] = shifts[0];
      shifts[0] = shift;
    } else {
      code = 2 + BhrcFullPgdLzZigzag(shift - shifts[0]);
      shifts[1] = shifts[0];
      shifts[0] = shift;
    }
    if (!put_literals(literal_start, at) ||
        !BhrcFullPgdDeltaPutVarint(out, capacity, &cursor, best_length) ||
        !BhrcFullPgdDeltaPutVarint(out, capacity, &cursor, code)) {
      ok = false;
      break;
    }
    const uint32_t end = at + best_length;
    for (uint32_t position = at > inserted ? at : inserted; position < end;
         ++position) {
      insert(base_size + position);
    }
    if (end > inserted) inserted = end;
    at = end;
    literal_start = at;
  }
  if (ok && literal_start < next_size) {
    ok = put_literals(literal_start, next_size) &&
         BhrcFullPgdDeltaPutVarint(out, capacity, &cursor, 0);
  }
  ::operator delete(head);
  ::operator delete(chain);
  return ok ? cursor : 0;
}

inline bool DecodeBhrcFullPgdLz(
    const uint8_t* base, uint32_t base_size, const uint8_t* encoded,
    uint32_t encoded_size, uint8_t* out, uint32_t out_size) {
  if (encoded == nullptr || out == nullptr || out_size == 0) return false;
  if (base == nullptr) base_size = 0;
  uint32_t cursor = 0;
  uint32_t position = 0;
  int64_t shifts[2] = {-static_cast<int64_t>(base_size),
                       -static_cast<int64_t>(base_size)};
  while (position < out_size) {
    uint32_t literal = 0;
    if (!BhrcFullPgdDeltaGetVarint(encoded, encoded_size, &cursor, &literal) ||
        literal > out_size - position || literal > encoded_size - cursor) {
      return false;
    }
    std::memcpy(out + position, encoded + cursor, literal);
    cursor += literal;
    position += literal;
    uint32_t match = 0;
    if (!BhrcFullPgdDeltaGetVarint(encoded, encoded_size, &cursor, &match) ||
        (literal == 0 && match == 0) || match > out_size - position) {
      return false;
    }
    if (match == 0) continue;
    uint32_t coded = 0;
    if (!BhrcFullPgdDeltaGetVarint(encoded, encoded_size, &cursor, &coded)) {
      return false;
    }
    int64_t shift = shifts[0];
    if (coded == 1) {
      shift = shifts[1];
      shifts[1] = shifts[0];
      shifts[0] = shift;
    } else if (coded >= 2) {
      shift = shifts[0] + BhrcFullPgdLzUnzigzag(coded - 2);
      shifts[1] = shifts[0];
      shifts[0] = shift;
    }
    const int64_t here = static_cast<int64_t>(base_size) + position;
    const int64_t source = here + shift;
    if (source < 0 || source >= here) return false;
    uint32_t from = static_cast<uint32_t>(source);
    for (uint32_t index = 0; index < match; ++index, ++from) {
      out[position + index] =
          from < base_size ? base[from] : out[from - base_size];
    }
    position += match;
  }
  return cursor == encoded_size;
}

}  // namespace revenantfix::internal
