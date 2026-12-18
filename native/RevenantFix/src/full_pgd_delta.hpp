#pragma once

// Delta coding for the periodic full PlayerGameData publication.
//
// The payload stays opaque: the encoder only XORs the new byte range with a
// base range the receiver confirmed holding (bytes past the base's end count
// as zero) and run-length codes the zero runs. With no base it is a plain
// zero-run coding of the bytes, used as a compact keyframe. No Windows or
// game dependency, so the offline tests exercise the exact production code.
//
// Wire form: records of LEB128 zeroRun, LEB128 literalLength, literal bytes,
// until the decoded length equals the target size. A record never has both
// lengths zero, and the decoder requires every input byte to be consumed.

#include <cstddef>
#include <cstdint>

namespace revenantfix::internal {

inline constexpr uint16_t kBhrcFullPgdDeltaEncodingXorBase = 1;
inline constexpr uint16_t kBhrcFullPgdDeltaEncodingZeroRun = 2;
// Zero runs shorter than this stay inside the literal: a split costs two
// varints, so splitting short runs makes the output larger.
inline constexpr uint32_t kBhrcFullPgdDeltaMinZeroRun = 8;

inline uint8_t BhrcFullPgdDeltaByte(
    const uint8_t* base, uint32_t base_size, const uint8_t* next,
    uint32_t index) {
  return static_cast<uint8_t>(next[index] ^ (index < base_size ? base[index] : 0));
}

inline bool BhrcFullPgdDeltaPutVarint(
    uint8_t* out, uint32_t capacity, uint32_t* cursor, uint32_t value) {
  do {
    if (*cursor >= capacity) return false;
    uint8_t byte = static_cast<uint8_t>(value & 0x7f);
    value >>= 7;
    if (value != 0) byte |= 0x80;
    out[(*cursor)++] = byte;
  } while (value != 0);
  return true;
}

inline bool BhrcFullPgdDeltaGetVarint(
    const uint8_t* in, uint32_t size, uint32_t* cursor, uint32_t* value) {
  uint32_t result = 0;
  for (uint32_t shift = 0; shift < 35; shift += 7) {
    if (*cursor >= size) return false;
    const uint8_t byte = in[(*cursor)++];
    const uint32_t part = byte & 0x7fu;
    if (shift == 28 && part > 0x0f) return false;
    result |= part << shift;
    if ((byte & 0x80) == 0) {
      *value = result;
      return true;
    }
  }
  return false;
}

// Returns the encoded size, or 0 when the result would not fit in
// out_capacity (callers then send the full payload instead).
inline uint32_t EncodeBhrcFullPgdDelta(
    const uint8_t* base, uint32_t base_size, const uint8_t* next,
    uint32_t next_size, uint8_t* out, uint32_t out_capacity) {
  if (next == nullptr || out == nullptr || next_size == 0 ||
      (base == nullptr && base_size != 0)) {
    return 0;
  }
  uint32_t cursor = 0;
  uint32_t position = 0;
  while (position < next_size) {
    const uint32_t zero_start = position;
    while (position < next_size &&
           BhrcFullPgdDeltaByte(base, base_size, next, position) == 0) {
      ++position;
    }
    const uint32_t zero_run = position - zero_start;
    const uint32_t literal_start = position;
    while (position < next_size) {
      if (BhrcFullPgdDeltaByte(base, base_size, next, position) != 0) {
        ++position;
        continue;
      }
      uint32_t run = 0;
      while (position + run < next_size && run < kBhrcFullPgdDeltaMinZeroRun &&
             BhrcFullPgdDeltaByte(base, base_size, next, position + run) == 0) {
        ++run;
      }
      if (run >= kBhrcFullPgdDeltaMinZeroRun || position + run == next_size) {
        break;
      }
      position += run;
    }
    const uint32_t literal_size = position - literal_start;
    if (!BhrcFullPgdDeltaPutVarint(out, out_capacity, &cursor, zero_run) ||
        !BhrcFullPgdDeltaPutVarint(out, out_capacity, &cursor, literal_size) ||
        literal_size > out_capacity - cursor) {
      return 0;
    }
    for (uint32_t index = literal_start; index < position; ++index) {
      out[cursor++] = BhrcFullPgdDeltaByte(base, base_size, next, index);
    }
  }
  return cursor;
}

// Rebuilds exactly out_size bytes. Fails on any malformed, truncated or
// overlong input; the caller still checks the payload hash afterwards.
inline bool DecodeBhrcFullPgdDelta(
    const uint8_t* base, uint32_t base_size, const uint8_t* encoded,
    uint32_t encoded_size, uint8_t* out, uint32_t out_size) {
  if (encoded == nullptr || out == nullptr || out_size == 0 ||
      encoded_size == 0 || (base == nullptr && base_size != 0)) {
    return false;
  }
  uint32_t cursor = 0;
  uint32_t position = 0;
  while (position < out_size) {
    uint32_t zero_run = 0;
    uint32_t literal_size = 0;
    if (!BhrcFullPgdDeltaGetVarint(encoded, encoded_size, &cursor, &zero_run) ||
        !BhrcFullPgdDeltaGetVarint(encoded, encoded_size, &cursor, &literal_size) ||
        (zero_run == 0 && literal_size == 0) ||
        zero_run > out_size - position ||
        literal_size > out_size - position - zero_run ||
        literal_size > encoded_size - cursor) {
      return false;
    }
    for (uint32_t end = position + zero_run; position < end; ++position) {
      out[position] = position < base_size ? base[position] : 0;
    }
    for (uint32_t end = position + literal_size; position < end; ++position) {
      out[position] = static_cast<uint8_t>(
          encoded[cursor++] ^ (position < base_size ? base[position] : 0));
    }
  }
  return cursor == encoded_size;
}

}  // namespace revenantfix::internal
