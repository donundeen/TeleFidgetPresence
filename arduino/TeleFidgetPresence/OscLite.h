#pragma once

#include <Arduino.h>
#include <cstdint>
#include <cstring>

// Minimal OSC (Open Sound Control) encoder/decoder.
//
// Supports:
// - OSC messages (not bundles)
// - Address pattern string
// - Type tags: i (int32), f (float32), s (string)
//
// This is intentionally small and dependency-free.

namespace osclite {

static inline uint32_t swap32(uint32_t v) {
  return ((v & 0x000000FFu) << 24) | ((v & 0x0000FF00u) << 8) | ((v & 0x00FF0000u) >> 8) | ((v & 0xFF000000u) >> 24);
}

static inline uint32_t toBE32(uint32_t v) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  return swap32(v);
#else
  return v;
#endif
}

static inline uint32_t fromBE32(uint32_t v) {
  return toBE32(v);
}

static inline size_t pad4(size_t n) {
  return (n + 3) & ~((size_t)3);
}

struct ArgView {
  char tag = '\0';
  const uint8_t *ptr = nullptr;
};

struct MessageView {
  const char *address = nullptr;
  const char *typeTags = nullptr; // points at comma
  uint8_t argc = 0;
  ArgView args[8];
};

// Parses an OSC message in `buf` of length `len`.
// Returns true if parse succeeded.
inline bool parseMessage(const uint8_t *buf, size_t len, MessageView &out) {
  memset(&out, 0, sizeof(out));
  if (!buf || len < 8) return false;

  // Address string
  const char *addr = reinterpret_cast<const char *>(buf);
  const size_t addrMax = strnlen(addr, len);
  if (addrMax == len) return false;
  if (addrMax == 0 || addr[0] != '/') return false;
  const size_t addrBlock = pad4(addrMax + 1);
  if (addrBlock >= len) return false;

  // Type tag string
  const char *tt = reinterpret_cast<const char *>(buf + addrBlock);
  const size_t ttMax = strnlen(tt, len - addrBlock);
  if (ttMax == (len - addrBlock)) return false;
  if (ttMax == 0 || tt[0] != ',') return false;
  const size_t ttBlock = pad4(ttMax + 1);
  size_t offset = addrBlock + ttBlock;
  if (offset > len) return false;

  out.address = addr;
  out.typeTags = tt;

  uint8_t argc = 0;
  for (size_t i = 1; i < ttMax && argc < 8; i++) {
    const char tag = tt[i];
    if (tag == '\0') break;
    ArgView a;
    a.tag = tag;
    a.ptr = buf + offset;

    if (tag == 'i' || tag == 'f') {
      if (offset + 4 > len) return false;
      offset += 4;
    } else if (tag == 's') {
      const char *s = reinterpret_cast<const char *>(buf + offset);
      const size_t sMax = strnlen(s, len - offset);
      if (sMax == (len - offset)) return false;
      offset += pad4(sMax + 1);
      if (offset > len) return false;
    } else {
      // unsupported type
      return false;
    }

    out.args[argc++] = a;
  }

  out.argc = argc;
  return true;
}

inline bool argInt32(const MessageView &m, uint8_t idx, int32_t &out) {
  if (idx >= m.argc) return false;
  if (m.args[idx].tag != 'i') return false;
  uint32_t be;
  memcpy(&be, m.args[idx].ptr, 4);
  out = (int32_t)fromBE32(be);
  return true;
}

inline bool argFloat32(const MessageView &m, uint8_t idx, float &out) {
  if (idx >= m.argc) return false;
  if (m.args[idx].tag != 'f') return false;
  uint32_t be;
  memcpy(&be, m.args[idx].ptr, 4);
  const uint32_t le = fromBE32(be);
  memcpy(&out, &le, 4);
  return true;
}

inline bool argString(const MessageView &m, uint8_t idx, const char *&out) {
  if (idx >= m.argc) return false;
  if (m.args[idx].tag != 's') return false;
  out = reinterpret_cast<const char *>(m.args[idx].ptr);
  return true;
}

// Encoder
struct Builder {
  uint8_t *buf = nullptr;
  size_t cap = 0;
  size_t len = 0;
  char typeTags[16];
  uint8_t tagLen = 0;
  size_t typeTagPos = 0;
  size_t argsPos = 0;
  static constexpr size_t TYPE_TAG_RESERVE = 16; // must be >= padded typetag string

  bool begin(uint8_t *b, size_t c, const char *address) {
    buf = b;
    cap = c;
    len = 0;
    tagLen = 0;
    typeTagPos = 0;
    argsPos = 0;
    if (!buf || cap < 16) return false;
    if (!address || address[0] != '/') return false;

    // address
    const size_t al = strlen(address);
    const size_t ab = pad4(al + 1);
    if (len + ab > cap) return false;
    memcpy(buf + len, address, al);
    memset(buf + len + al, 0, ab - al);
    len += ab;

    // reserve type tags (we'll patch later)
    typeTagPos = len;
    memset(typeTags, 0, sizeof(typeTags));
    typeTags[tagLen++] = ',';
    const size_t tb = pad4(TYPE_TAG_RESERVE);
    if (len + tb > cap) return false;
    memset(buf + len, 0, tb);
    len += tb;
    argsPos = len;
    return true;
  }

  bool addInt32(int32_t v) {
    if (tagLen + 2 > sizeof(typeTags)) return false;
    typeTags[tagLen++] = 'i';
    if (len + 4 > cap) return false;
    const uint32_t be = toBE32((uint32_t)v);
    memcpy(buf + len, &be, 4);
    len += 4;
    return true;
  }

  bool addFloat32(float v) {
    if (tagLen + 2 > sizeof(typeTags)) return false;
    typeTags[tagLen++] = 'f';
    if (len + 4 > cap) return false;
    uint32_t raw;
    memcpy(&raw, &v, 4);
    const uint32_t be = toBE32(raw);
    memcpy(buf + len, &be, 4);
    len += 4;
    return true;
  }

  bool addString(const char *s) {
    if (tagLen + 2 > sizeof(typeTags)) return false;
    typeTags[tagLen++] = 's';
    if (!s) s = "";
    const size_t sl = strlen(s);
    const size_t sb = pad4(sl + 1);
    if (len + sb > cap) return false;
    memcpy(buf + len, s, sl);
    memset(buf + len + sl, 0, sb - sl);
    len += sb;
    return true;
  }

  size_t end() {
    // patch typetags into reserved space, then compact args if needed
    const size_t tl = pad4((size_t)tagLen + 1);
    const size_t tb = pad4(TYPE_TAG_RESERVE);
    if (tl > tb) return 0;

    // Compact: move args down so they start right after the actual typetag block.
    const size_t delta = tb - tl;
    if (delta > 0) {
      memmove(buf + typeTagPos + tl, buf + argsPos, len - argsPos);
      len -= delta;
      argsPos -= delta;
    }

    memcpy(buf + typeTagPos, typeTags, tagLen);
    memset(buf + typeTagPos + tagLen, 0, tl - tagLen);
    return len;
  }
};

} // namespace osclite

