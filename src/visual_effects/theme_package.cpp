// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "theme_package.h"

#include <nlohmann/json.hpp>

#if defined(COHAVORA_FX_HAS_ZLIB) && COHAVORA_FX_HAS_ZLIB
#include <zlib.h>
#endif

#if defined(COHAVORA_FX_HAS_WEBP) && COHAVORA_FX_HAS_WEBP
#include <webp/decode.h>
#include <webp/encode.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Cohavora::Effects {
namespace {

constexpr size_t kMaxThemeJsonBytes = 2u * 1024u * 1024u;
constexpr size_t kMaxShareJsonBytes = 512u * 1024u;
constexpr size_t kMaxZipEntries = 256u;
constexpr std::string_view kSharePrefix = "cohatheme1:";

ValidationResult makeError(const char *code, const char *msg) {
  return ValidationResult{false, code ? code : "ERROR", msg ? msg : "Validation failed"};
}

void copySafeError(char *buf, size_t cap, const ValidationResult &res) {
  if (!buf || cap == 0)
    return;
  if (res.ok) {
    buf[0] = '\0';
    return;
  }
  const std::string text = res.errorCode.empty()
                               ? res.safeMessage
                               : (res.errorCode + ": " + res.safeMessage);
  const size_t n = std::min(text.size(), cap - 1);
  if (n > 0)
    std::memcpy(buf, text.data(), n);
  buf[n] = '\0';
}

uint16_t readLe16(const uint8_t *p) noexcept {
  return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

uint32_t readLe32(const uint8_t *p) noexcept {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
         (uint32_t(p[3]) << 24);
}

uint32_t rotr32(uint32_t x, uint32_t n) noexcept {
  return (x >> n) | (x << (32u - n));
}

bool isSafeZipEntryPath(std::string_view path, bool allowDirTrailingSlash) {
  if (path.empty() || path.size() > 256)
    return false;
  if (path.front() == '/')
    return false;
  for (char c : path) {
    if (c == '\0' || c == '\\' || c == ':')
      return false;
  }
  if (allowDirTrailingSlash && path.back() == '/') {
    path.remove_suffix(1);
    if (path.empty())
      return false;
  } else if (path.back() == '/') {
    return false;
  }
  size_t pos = 0;
  while (pos <= path.size()) {
    const size_t slash = path.find('/', pos);
    const size_t end = (slash == std::string_view::npos) ? path.size() : slash;
    const std::string_view seg = path.substr(pos, end - pos);
    if (seg.empty() || seg == "." || seg == "..")
      return false;
    if (slash == std::string_view::npos)
      break;
    pos = slash + 1;
  }
  return true;
}

std::string toLowerAscii(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (unsigned char c : sv)
    out.push_back(char(std::tolower(c)));
  return out;
}

bool hasNullByte(std::string_view sv) {
  return sv.find('\0') != std::string_view::npos;
}

int hexVal(char c) noexcept {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

bool parseColorJson(const nlohmann::json &v, uint32_t &outArgb) {
  if (v.is_number_unsigned()) {
    const uint64_t val = v.get<uint64_t>();
    if (val > 0xFFFFFFFFull)
      return false;
    outArgb = uint32_t(val);
    if (val <= 0xFFFFFFull)
      outArgb |= 0xFF000000u;
    return true;
  }
  if (v.is_number_integer()) {
    const int64_t val = v.get<int64_t>();
    if (val < 0 || uint64_t(val) > 0xFFFFFFFFull)
      return false;
    outArgb = uint32_t(val);
    if (uint64_t(val) <= 0xFFFFFFull)
      outArgb |= 0xFF000000u;
    return true;
  }
  if (!v.is_string())
    return false;
  std::string_view s = v.get_ref<const std::string &>();
  if (s.starts_with('#')) {
    s.remove_prefix(1);
  } else if (s.starts_with("0x") || s.starts_with("0X")) {
    s.remove_prefix(2);
  }
  if (s.size() != 6 && s.size() != 8)
    return false;
  uint32_t acc = 0;
  for (char c : s) {
    const int h = hexVal(c);
    if (h < 0)
      return false;
    acc = (acc << 4) | uint32_t(h);
  }
  outArgb = (s.size() == 6) ? (0xFF000000u | acc) : acc;
  return true;
}

std::string formatHexColor(uint32_t argb) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  const bool hasAlpha = ((argb >> 24) & 0xFFu) != 0xFFu;
  out.reserve(hasAlpha ? 9 : 7);
  out.push_back('#');
  const int startShift = hasAlpha ? 28 : 20;
  for (int shift = startShift; shift >= 0; shift -= 4)
    out.push_back(kHex[(argb >> shift) & 0xFu]);
  return out;
}

bool readFiniteFloat(const nlohmann::json &v, float &out) {
  if (!v.is_number() || v.is_boolean())
    return false;
  const double d = v.get<double>();
  if (!std::isfinite(d))
    return false;
  out = float(d);
  return true;
}

bool readBoundedInt(const nlohmann::json &v, int minVal, int maxVal, int &out) {
  if (!v.is_number_integer() || v.is_boolean())
    return false;
  const int64_t val = v.get<int64_t>();
  out = int(std::clamp<int64_t>(val, minVal, maxVal));
  return true;
}

bool parseTonePolicy(const nlohmann::json &v, TonePolicy &out) {
  if (v.is_number_integer() && !v.is_boolean()) {
    const int64_t n = v.get<int64_t>();
    if (n < 0 || n > 3)
      return false;
    out = TonePolicy(n);
    return true;
  }
  if (!v.is_string())
    return false;
  const std::string s = toLowerAscii(v.get_ref<const std::string &>());
  if (s == "auto") {
    out = TonePolicy::Auto;
    return true;
  }
  if (s == "forcelight" || s == "light") {
    out = TonePolicy::ForceLight;
    return true;
  }
  if (s == "forcedark" || s == "dark") {
    out = TonePolicy::ForceDark;
    return true;
  }
  if (s == "forceteal" || s == "teal") {
    out = TonePolicy::ForceTeal;
    return true;
  }
  return false;
}

const char *tonePolicyName(TonePolicy tp) {
  switch (tp) {
  case TonePolicy::ForceLight:
    return "forceLight";
  case TonePolicy::ForceDark:
    return "forceDark";
  case TonePolicy::ForceTeal:
    return "forceTeal";
  case TonePolicy::Auto:
  default:
    return "auto";
  }
}

bool parseLayerType(const nlohmann::json &v, LayerType &out) {
  if (v.is_number_integer() && !v.is_boolean()) {
    const int64_t n = v.get<int64_t>();
    if (n < 0 || n > 11 || n == 8)
      return false;
    out = LayerType(n);
    return true;
  }
  if (!v.is_string())
    return false;
  const std::string s = toLowerAscii(v.get_ref<const std::string &>());
  if (s == "gradient") { out = LayerType::Gradient; return true; }
  if (s == "image") { out = LayerType::Image; return true; }
  if (s == "nebula") { out = LayerType::Nebula; return true; }
  if (s == "tide") { out = LayerType::Tide; return true; }
  if (s == "aurora") { out = LayerType::Aurora; return true; }
  if (s == "orbit") { out = LayerType::Orbit; return true; }
  if (s == "bokeh") { out = LayerType::Bokeh; return true; }
  if (s == "contours") { out = LayerType::Contours; return true; }
  if (s == "particles") { out = LayerType::Particles; return true; }
  if (s == "ribbon") { out = LayerType::Ribbon; return true; }
  if (s == "path") { out = LayerType::Path; return true; }
  return false;
}

const char *layerTypeName(LayerType t) {
  switch (t) {
  case LayerType::Gradient: return "gradient";
  case LayerType::Image: return "image";
  case LayerType::Nebula: return "nebula";
  case LayerType::Tide: return "tide";
  case LayerType::Aurora: return "aurora";
  case LayerType::Orbit: return "orbit";
  case LayerType::Bokeh: return "bokeh";
  case LayerType::Contours: return "contours";
  case LayerType::Particles: return "particles";
  case LayerType::Ribbon: return "ribbon";
  case LayerType::Path: return "path";
  }
  return "gradient";
}

bool parseBlendMode(const nlohmann::json &v, BlendMode &out) {
  if (v.is_number_integer() && !v.is_boolean()) {
    const int64_t n = v.get<int64_t>();
    if (n < 0 || n > 3)
      return false;
    out = BlendMode(n);
    return true;
  }
  if (!v.is_string())
    return false;
  const std::string s = toLowerAscii(v.get_ref<const std::string &>());
  if (s == "normal") { out = BlendMode::Normal; return true; }
  if (s == "additive") { out = BlendMode::Additive; return true; }
  if (s == "screen") { out = BlendMode::Screen; return true; }
  if (s == "multiply") { out = BlendMode::Multiply; return true; }
  return false;
}

const char *blendModeName(BlendMode b) {
  switch (b) {
  case BlendMode::Additive: return "additive";
  case BlendMode::Screen: return "screen";
  case BlendMode::Multiply: return "multiply";
  case BlendMode::Normal:
  default: return "normal";
  }
}

bool parseKeyframeEase(const nlohmann::json &v, KeyframeEase &out) {
  if (v.is_number_integer() && !v.is_boolean()) {
    const int64_t n = v.get<int64_t>();
    if (n < 0 || n > 2)
      return false;
    out = KeyframeEase(n);
    return true;
  }
  if (!v.is_string())
    return false;
  const std::string s = toLowerAscii(v.get_ref<const std::string &>());
  if (s == "linear") { out = KeyframeEase::Linear; return true; }
  if (s == "smooth") { out = KeyframeEase::Smooth; return true; }
  if (s == "hold") { out = KeyframeEase::Hold; return true; }
  return false;
}

const char *keyframeEaseName(KeyframeEase e) {
  switch (e) {
  case KeyframeEase::Smooth: return "smooth";
  case KeyframeEase::Hold: return "hold";
  case KeyframeEase::Linear:
  default: return "linear";
  }
}

bool parseParticleMotion(const nlohmann::json &v, ParticleMotion &out) {
  if (v.is_number_integer() && !v.is_boolean()) {
    const int64_t n = v.get<int64_t>();
    if (n < 0 || n > 4)
      return false;
    out = ParticleMotion(n);
    return true;
  }
  if (!v.is_string())
    return false;
  const std::string s = toLowerAscii(v.get_ref<const std::string &>());
  if (s == "float") { out = ParticleMotion::Float; return true; }
  if (s == "meteor") { out = ParticleMotion::Meteor; return true; }
  if (s == "snow") { out = ParticleMotion::Snow; return true; }
  if (s == "galaxy") { out = ParticleMotion::Galaxy; return true; }
  if (s == "alongpath" || s == "along_path") { out = ParticleMotion::AlongPath; return true; }
  return false;
}

const char *particleMotionName(ParticleMotion m) {
  switch (m) {
  case ParticleMotion::Meteor: return "meteor";
  case ParticleMotion::Snow: return "snow";
  case ParticleMotion::Galaxy: return "galaxy";
  case ParticleMotion::AlongPath: return "alongPath";
  case ParticleMotion::Float:
  default: return "float";
  }
}

bool parseParticleShape(const nlohmann::json &v, ParticleShape &out) {
  if (v.is_number_integer() && !v.is_boolean()) {
    const int64_t n = v.get<int64_t>();
    if (n < 0 || n > 3)
      return false;
    out = ParticleShape(n);
    return true;
  }
  if (!v.is_string())
    return false;
  const std::string s = toLowerAscii(v.get_ref<const std::string &>());
  if (s == "dot") { out = ParticleShape::Dot; return true; }
  if (s == "star") { out = ParticleShape::Star; return true; }
  if (s == "snowflake") { out = ParticleShape::Snowflake; return true; }
  if (s == "streak") { out = ParticleShape::Streak; return true; }
  return false;
}

const char *particleShapeName(ParticleShape sh) {
  switch (sh) {
  case ParticleShape::Star: return "star";
  case ParticleShape::Snowflake: return "snowflake";
  case ParticleShape::Streak: return "streak";
  case ParticleShape::Dot:
  default: return "dot";
  }
}

bool parsePointerReaction(const nlohmann::json &v, PointerReaction &out) {
  if (v.is_number_integer() && !v.is_boolean()) {
    const int64_t n = v.get<int64_t>();
    if (n < 0 || n > 3)
      return false;
    out = PointerReaction(n);
    return true;
  }
  if (!v.is_string())
    return false;
  const std::string s = toLowerAscii(v.get_ref<const std::string &>());
  if (s == "none") { out = PointerReaction::None; return true; }
  if (s == "repel") { out = PointerReaction::Repel; return true; }
  if (s == "attract") { out = PointerReaction::Attract; return true; }
  if (s == "follow") { out = PointerReaction::Follow; return true; }
  return false;
}

const char *pointerReactionName(PointerReaction r) {
  switch (r) {
  case PointerReaction::None: return "none";
  case PointerReaction::Attract: return "attract";
  case PointerReaction::Follow: return "follow";
  case PointerReaction::Repel:
  default: return "repel";
  }
}

std::string base64UrlEncode(const uint8_t *data, size_t size) {
  static constexpr char kAlpha[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string out;
  out.reserve(((size + 2) / 3) * 4);
  for (size_t i = 0; i < size; i += 3) {
    const uint32_t b0 = data[i];
    const bool has1 = (i + 1) < size;
    const bool has2 = (i + 2) < size;
    const uint32_t b1 = has1 ? data[i + 1] : 0u;
    const uint32_t b2 = has2 ? data[i + 2] : 0u;
    const uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
    out.push_back(kAlpha[(triple >> 18) & 0x3Fu]);
    out.push_back(kAlpha[(triple >> 12) & 0x3Fu]);
    if (has1)
      out.push_back(kAlpha[(triple >> 6) & 0x3Fu]);
    if (has2)
      out.push_back(kAlpha[triple & 0x3Fu]);
  }
  return out;
}

bool base64UrlDecode(std::string_view input, std::vector<uint8_t> &out) {
  out.clear();
  if (input.empty())
    return true;
  size_t pad = 0;
  while (!input.empty() && input.back() == '=') {
    ++pad;
    input.remove_suffix(1);
    if (pad > 2)
      return false;
  }
  if (pad > 0 && ((input.size() + pad) % 4) != 0)
    return false;
  if ((input.size() % 4) == 1)
    return false;

  auto decodeChar = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '-') return 62;
    if (c == '_') return 63;
    return -1;
  };

  out.reserve((input.size() * 3) / 4);
  for (size_t i = 0; i < input.size(); i += 4) {
    const size_t rem = std::min<size_t>(4, input.size() - i);
    int v[4]{0, 0, 0, 0};
    for (size_t k = 0; k < rem; ++k) {
      v[k] = decodeChar(input[i + k]);
      if (v[k] < 0) {
        out.clear();
        return false;
      }
    }
    const uint32_t triple = (uint32_t(v[0]) << 18) | (uint32_t(v[1]) << 12) |
                            (uint32_t(v[2]) << 6) | uint32_t(v[3]);
    out.push_back(uint8_t((triple >> 16) & 0xFFu));
    if (rem >= 3)
      out.push_back(uint8_t((triple >> 8) & 0xFFu));
    if (rem == 4)
      out.push_back(uint8_t(triple & 0xFFu));
  }
  return true;
}

struct ZipEntryMeta {
  std::string name;
  uint16_t flags = 0;
  uint16_t method = 0;
  uint32_t crc32 = 0;
  uint32_t compSize = 0;
  uint32_t uncompSize = 0;
  uint32_t localOffset = 0;
  bool isDir = false;
};

bool parseCentralDirectory(const uint8_t *data, size_t size,
                           std::vector<ZipEntryMeta> &outEntries,
                           size_t &outCdOffset, ValidationResult &err) {
  outEntries.clear();
  if (!data || size < 22) {
    err = makeError("INVALID_ZIP", "Archive too small.");
    return false;
  }
  if (size > kMaxArchiveBytes) {
    err = makeError("ARCHIVE_TOO_LARGE", "Theme archive exceeds 20 MB limit.");
    return false;
  }
  if (readLe32(data) != 0x04034B50u) {
    err = makeError("INVALID_MAGIC", "Invalid ZIP archive magic header.");
    return false;
  }

  const size_t searchMax = std::min<size_t>(size, 65536u + 22u);
  const size_t minOffset = size - searchMax;
  size_t eocdOffset = std::string::npos;
  for (size_t pos = size - 22 + 1; pos > minOffset; --pos) {
    const size_t idx = pos - 1;
    if (readLe32(data + idx) == 0x06054B50u) {
      const uint16_t commentLen = readLe16(data + idx + 20);
      if (idx + 22 + commentLen == size) {
        eocdOffset = idx;
        break;
      }
    }
  }
  if (eocdOffset == std::string::npos) {
    err = makeError("INVALID_EOCD", "ZIP end-of-central-directory record missing.");
    return false;
  }

  const uint16_t diskNo = readLe16(data + eocdOffset + 4);
  const uint16_t cdDisk = readLe16(data + eocdOffset + 6);
  const uint16_t entriesOnDisk = readLe16(data + eocdOffset + 8);
  const uint16_t totalEntries = readLe16(data + eocdOffset + 10);
  const uint32_t cdSize = readLe32(data + eocdOffset + 12);
  const uint32_t cdOffset = readLe32(data + eocdOffset + 16);

  if (diskNo != 0 || cdDisk != 0 || entriesOnDisk != totalEntries ||
      totalEntries == 0 || totalEntries == 0xFFFFu ||
      totalEntries > kMaxZipEntries || cdSize == 0xFFFFFFFFu ||
      cdOffset == 0xFFFFFFFFu) {
    err = makeError("INVALID_ZIP_LAYOUT", "Unsupported or empty ZIP layout.");
    return false;
  }
  if (uint64_t(cdOffset) + uint64_t(cdSize) > uint64_t(eocdOffset)) {
    err = makeError("INVALID_CD_RANGE", "ZIP central directory out of bounds.");
    return false;
  }

  outCdOffset = size_t(cdOffset);
  std::unordered_set<std::string> seen;
  uint64_t declaredUnpacked = 0;
  size_t pos = size_t(cdOffset);
  const size_t cdEnd = size_t(cdOffset) + size_t(cdSize);

  for (uint16_t i = 0; i < totalEntries; ++i) {
    if (pos + 46 > cdEnd) {
      err = makeError("TRUNCATED_CD", "Truncated ZIP central directory entry.");
      return false;
    }
    if (readLe32(data + pos) != 0x02014B50u) {
      err = makeError("INVALID_CD_MAGIC", "Invalid ZIP central directory signature.");
      return false;
    }
    const uint16_t versionMadeBy = readLe16(data + pos + 4);
    const uint16_t flags = readLe16(data + pos + 8);
    const uint16_t method = readLe16(data + pos + 10);
    const uint32_t crc = readLe32(data + pos + 16);
    const uint32_t compSize = readLe32(data + pos + 20);
    const uint32_t uncompSize = readLe32(data + pos + 24);
    const uint16_t nameLen = readLe16(data + pos + 28);
    const uint16_t extraLen = readLe16(data + pos + 30);
    const uint16_t commentLen = readLe16(data + pos + 32);
    const uint32_t extAttr = readLe32(data + pos + 38);
    const uint32_t localOff = readLe32(data + pos + 42);

    const size_t nextPos = pos + 46 + size_t(nameLen) + size_t(extraLen) +
                           size_t(commentLen);
    if (nextPos > cdEnd || nameLen == 0) {
      err = makeError("INVALID_CD_ENTRY", "Invalid ZIP entry metadata bounds.");
      return false;
    }

    if ((flags & 0x0001u) != 0) {
      err = makeError("ENCRYPTED_ZIP", "Encrypted ZIP entries are not supported.");
      return false;
    }
    if (method != 0 && method != 8) {
      err = makeError("UNSUPPORTED_METHOD", "Only stored and deflated ZIP entries are supported.");
      return false;
    }

    const uint32_t unixMode = (extAttr >> 16) & 0170000u;
    if (unixMode == 0120000u) {
      err = makeError("SYMLINK_REJECTED", "Symbolic links are rejected in theme archives.");
      return false;
    }
    const uint8_t madeHost = uint8_t(versionMadeBy >> 8);
    if ((madeHost == 0 || madeHost == 10 || madeHost == 14) &&
        (extAttr & 0x00000400u) != 0) {
      err = makeError("SYMLINK_REJECTED", "Reparse points are rejected in theme archives.");
      return false;
    }

    std::string name(reinterpret_cast<const char *>(data + pos + 46), nameLen);
    if (!isSafeZipEntryPath(name, true)) {
      err = makeError("UNSAFE_PATH", "Unsafe entry path rejected.");
      return false;
    }
    if (!seen.insert(name).second) {
      err = makeError("DUPLICATE_ENTRY", "Duplicate entry path in archive.");
      return false;
    }

    const bool isDir = (!name.empty() && name.back() == '/');
    if (isDir && uncompSize != 0) {
      err = makeError("INVALID_DIR_ENTRY", "Directory entry must have zero size.");
      return false;
    }

    if (uint64_t(uncompSize) > kMaxUnpackedBytes ||
        declaredUnpacked + uint64_t(uncompSize) > kMaxUnpackedBytes) {
      err = makeError("UNPACKED_TOO_LARGE", "Theme unpacked size exceeds 64 MB limit.");
      return false;
    }
    declaredUnpacked += uint64_t(uncompSize);

    if (uint64_t(compSize) > uint64_t(cdOffset) ||
        uint64_t(localOff) + 30 > uint64_t(cdOffset)) {
      err = makeError("INVALID_OFFSET", "ZIP entry offset out of bounds.");
      return false;
    }

    outEntries.push_back(ZipEntryMeta{
        std::move(name), flags, method, crc, compSize, uncompSize, localOff, isDir});
    pos = nextPos;
  }
  return true;
}

bool extractZipEntry(const uint8_t *data, size_t cdOffset,
                     const ZipEntryMeta &entry, size_t maxAllowedBytes,
                     size_t &runningUnpacked, std::vector<uint8_t> &outBytes,
                     ValidationResult &err) {
  outBytes.clear();
  if (entry.isDir)
    return true;
  if (uint64_t(entry.localOffset) + 30 > uint64_t(cdOffset)) {
    err = makeError("INVALID_LFH", "Local file header out of bounds.");
    return false;
  }
  const uint8_t *lfh = data + entry.localOffset;
  if (readLe32(lfh) != 0x04034B50u) {
    err = makeError("INVALID_LFH_MAGIC", "Invalid local file header signature.");
    return false;
  }
  const uint16_t nameLen = readLe16(lfh + 26);
  const uint16_t extraLen = readLe16(lfh + 28);
  const uint64_t dataOff =
      uint64_t(entry.localOffset) + 30 + uint64_t(nameLen) + uint64_t(extraLen);
  if (dataOff + uint64_t(entry.compSize) > uint64_t(cdOffset)) {
    err = makeError("TRUNCATED_ENTRY", "ZIP entry payload out of bounds.");
    return false;
  }
  if (entry.uncompSize > maxAllowedBytes ||
      runningUnpacked + entry.uncompSize > kMaxUnpackedBytes) {
    err = makeError("UNPACKED_TOO_LARGE", "Theme unpacked size exceeds budget.");
    return false;
  }

  const uint8_t *payload = data + dataOff;
  if (entry.method == 0) {
    if (entry.compSize != entry.uncompSize) {
      err = makeError("STORED_SIZE_MISMATCH", "Stored entry size mismatch.");
      return false;
    }
    outBytes.assign(payload, payload + entry.uncompSize);
  } else if (entry.method == 8) {
#if defined(COHAVORA_FX_HAS_ZLIB) && COHAVORA_FX_HAS_ZLIB
    z_stream zs{};
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
      err = makeError("ZLIB_INIT_FAILED", "Failed to initialize zlib inflate.");
      return false;
    }
    zs.next_in = const_cast<Bytef *>(reinterpret_cast<const Bytef *>(payload));
    zs.avail_in = static_cast<uInt>(entry.compSize);

    const size_t entryCap =
        std::min(maxAllowedBytes, kMaxUnpackedBytes - runningUnpacked);
    outBytes.reserve(std::min<size_t>(entry.uncompSize, 65536u));
    std::array<uint8_t, 32768> chunk{};

    int rc = Z_OK;
    while (true) {
      zs.next_out = reinterpret_cast<Bytef *>(chunk.data());
      zs.avail_out = static_cast<uInt>(chunk.size());
      rc = inflate(&zs, Z_NO_FLUSH);
      const size_t produced = chunk.size() - size_t(zs.avail_out);
      if (outBytes.size() + produced > entryCap ||
          outBytes.size() + produced > entry.uncompSize) {
        inflateEnd(&zs);
        std::vector<uint8_t>{}.swap(outBytes);
        err = makeError("ZIP_BOMB", "Inflated entry exceeded declared or allowed budget.");
        return false;
      }
      if (produced > 0)
        outBytes.insert(outBytes.end(), chunk.data(), chunk.data() + produced);
      if (rc == Z_STREAM_END)
        break;
      if (rc != Z_OK && rc != Z_BUF_ERROR) {
        inflateEnd(&zs);
        std::vector<uint8_t>{}.swap(outBytes);
        err = makeError("DEFLATE_CORRUPT", "Corrupt deflate stream in theme archive.");
        return false;
      }
      if (zs.avail_in == 0 && produced == 0) {
        inflateEnd(&zs);
        std::vector<uint8_t>{}.swap(outBytes);
        err = makeError("DEFLATE_TRUNCATED", "Truncated deflate stream in theme archive.");
        return false;
      }
    }
    inflateEnd(&zs);
    if (outBytes.size() != entry.uncompSize) {
      std::vector<uint8_t>{}.swap(outBytes);
      err = makeError("SIZE_MISMATCH", "Inflated byte count differs from header.");
      return false;
    }
#else
    (void)payload;
    err = makeError("ZLIB_UNAVAILABLE", "zlib support is disabled.");
    return false;
#endif
  } else {
    err = makeError("UNSUPPORTED_METHOD", "Unsupported ZIP compression method.");
    return false;
  }

#if defined(COHAVORA_FX_HAS_ZLIB) && COHAVORA_FX_HAS_ZLIB
  const uLong actualCrc =
      crc32(0L, outBytes.empty() ? nullptr : outBytes.data(),
            static_cast<uInt>(outBytes.size()));
  if (uint32_t(actualCrc) != entry.crc32) {
    std::vector<uint8_t>{}.swap(outBytes);
    err = makeError("CRC_MISMATCH", "ZIP entry CRC-32 checksum mismatch.");
    return false;
  }
#endif

  runningUnpacked += outBytes.size();
  return true;
}

} // namespace

std::array<uint8_t, 32> computeSha256(const uint8_t *data, size_t size) {
  static constexpr std::array<uint32_t, 64> kK = {
      0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu,
      0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u,
      0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u,
      0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
      0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u,
      0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
      0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
      0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
      0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u,
      0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u,
      0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
      0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
      0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

  std::array<uint32_t, 8> h = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u,
                               0xa54ff53au, 0x510e527fu, 0x9b05688cu,
                               0x1f83d9abu, 0x5be0cd19u};

  auto compressBlock = [&](const uint8_t *blk) {
    uint32_t w[64]{};
    for (int i = 0; i < 16; ++i) {
      w[i] = (uint32_t(blk[i * 4]) << 24) | (uint32_t(blk[i * 4 + 1]) << 16) |
             (uint32_t(blk[i * 4 + 2]) << 8) | uint32_t(blk[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
      const uint32_t s0 =
          rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const uint32_t s1 =
          rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; ++i) {
      const uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
      const uint32_t ch = (e & f) ^ ((~e) & g);
      const uint32_t temp1 = hh + S1 + ch + kK[size_t(i)] + w[i];
      const uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
      const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      const uint32_t temp2 = S0 + maj;
      hh = g;
      g = f;
      f = e;
      e = d + temp1;
      d = c;
      c = b;
      b = a;
      a = temp1 + temp2;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
    h[5] += f;
    h[6] += g;
    h[7] += hh;
  };

  if (!data && size > 0)
    return {};

  size_t fullEnd = (size / 64u) * 64u;
  for (size_t off = 0; off < fullEnd; off += 64u)
    compressBlock(data + off);

  uint8_t tail[128]{};
  const size_t rem = size - fullEnd;
  if (rem > 0)
    std::memcpy(tail, data + fullEnd, rem);
  tail[rem] = 0x80u;
  const size_t totalTailLen = (rem < 56u) ? 64u : 128u;
  const uint64_t bitLen = uint64_t(size) * 8ull;
  for (int i = 0; i < 8; ++i)
    tail[totalTailLen - 8u + size_t(i)] = uint8_t((bitLen >> (56 - i * 8)) & 0xFFu);
  compressBlock(tail);
  if (totalTailLen == 128u)
    compressBlock(tail + 64);

  std::array<uint8_t, 32> digest{};
  for (int i = 0; i < 8; ++i) {
    digest[size_t(i * 4 + 0)] = uint8_t((h[size_t(i)] >> 24) & 0xFFu);
    digest[size_t(i * 4 + 1)] = uint8_t((h[size_t(i)] >> 16) & 0xFFu);
    digest[size_t(i * 4 + 2)] = uint8_t((h[size_t(i)] >> 8) & 0xFFu);
    digest[size_t(i * 4 + 3)] = uint8_t(h[size_t(i)] & 0xFFu);
  }
  return digest;
}

LuminanceStats computeLuminanceStatsRgba(const uint8_t *rgba, int width,
                                         int height) {
  if (!rgba || width <= 0 || height <= 0)
    return LuminanceStats{};
  const uint64_t totalPx = uint64_t(width) * uint64_t(height);
  if (totalPx == 0 || totalPx > uint64_t(kMaxImagePixels))
    return LuminanceStats{};
  double sum = 0.0;
  double sumSq = 0.0;
  const size_t n = size_t(totalPx);
  for (size_t i = 0; i < n; ++i) {
    const uint8_t *px = rgba + i * 4u;
    const double luma =
        (0.2126 * double(px[0]) + 0.7152 * double(px[1]) +
         0.0722 * double(px[2])) /
        255.0;
    sum += luma;
    sumSq += luma * luma;
  }
  const double mean = sum / double(n);
  const double var = std::max(0.0, (sumSq / double(n)) - (mean * mean));
  const float meanF = float(std::clamp(mean, 0.0, 1.0));
  const float varF = float(std::clamp(var, 0.0, 1.0));
  const float scrim =
      std::clamp(meanF * 0.55f + std::sqrt(varF) * 0.35f, 0.0f, 0.80f);
  return LuminanceStats{meanF, varF, scrim};
}

bool decodeWebpToRgbaBounded(const uint8_t *webp, size_t size, int maxW,
                             int maxH, std::vector<uint8_t> &outRgba, int &outW,
                             int &outH) {
  std::vector<uint8_t>{}.swap(outRgba);
  outW = 0;
  outH = 0;
  if (!webp || size == 0 || maxW <= 0 || maxH <= 0)
    return false;
#if defined(COHAVORA_FX_HAS_WEBP) && COHAVORA_FX_HAS_WEBP
  int srcW = 0, srcH = 0;
  if (!WebPGetInfo(webp, size, &srcW, &srcH) || srcW <= 0 || srcH <= 0)
    return false;

  double scale = 1.0;
  if (srcW > maxW)
    scale = std::min(scale, double(maxW) / double(srcW));
  if (srcH > maxH)
    scale = std::min(scale, double(maxH) / double(srcH));
  const double scaledPixels =
      (double(srcW) * scale) * (double(srcH) * scale);
  if (scaledPixels > double(kMaxImagePixels)) {
    const double pixScale =
        std::sqrt(double(kMaxImagePixels) / (double(srcW) * double(srcH)));
    scale = std::min(scale, pixScale);
  }
  int dstW = std::max(1, int(std::floor(double(srcW) * scale)));
  int dstH = std::max(1, int(std::floor(double(srcH) * scale)));
  dstW = std::min(dstW, maxW);
  dstH = std::min(dstH, maxH);
  if (int64_t(dstW) * int64_t(dstH) > int64_t(kMaxImagePixels))
    return false;

  WebPDecoderConfig config;
  if (!WebPInitDecoderConfig(&config))
    return false;

  struct ConfigGuard {
    WebPDecBuffer *buf;
    ~ConfigGuard() { WebPFreeDecBuffer(buf); }
  } guard{&config.output};

  config.output.colorspace = MODE_RGBA;
  if (dstW != srcW || dstH != srcH) {
    config.options.use_scaling = 1;
    config.options.scaled_width = dstW;
    config.options.scaled_height = dstH;
  }

  const size_t stride = size_t(dstW) * 4u;
  const size_t totalBytes = stride * size_t(dstH);
  outRgba.resize(totalBytes);
  config.output.is_external_memory = 1;
  config.output.u.RGBA.rgba = outRgba.data();
  config.output.u.RGBA.stride = int(stride);
  config.output.u.RGBA.size = totalBytes;

  if (WebPDecode(webp, size, &config) != VP8_STATUS_OK) {
    std::vector<uint8_t>{}.swap(outRgba);
    return false;
  }
  outW = config.output.width;
  outH = config.output.height;
  return outW > 0 && outH > 0 &&
         outRgba.size() == size_t(outW) * size_t(outH) * 4u;
#else
  (void)webp;
  (void)size;
  (void)maxW;
  (void)maxH;
  return false;
#endif
}

ValidationResult parseThemePackageFromJson(std::string_view jsonText,
                                           ThemePackage &out) {
  out = ThemePackage{};
  if (jsonText.empty())
    return makeError("EMPTY_JSON", "Theme JSON is empty.");
  if (jsonText.size() > kMaxThemeJsonBytes)
    return makeError("JSON_TOO_LARGE", "Theme JSON exceeds size limit.");

  nlohmann::json doc =
      nlohmann::json::parse(jsonText.begin(), jsonText.end(), nullptr, false);
  if (doc.is_discarded() || !doc.is_object())
    return makeError("INVALID_JSON", "Malformed theme JSON document.");

  if (!doc.contains("version") || !doc["version"].is_number_integer() ||
      doc["version"].is_boolean() || doc["version"].get<int64_t>() != 1) {
    return makeError("INVALID_VERSION", "Unsupported or missing theme version.");
  }
  out.version = 1;

  auto readText = [&](const char *key, size_t maxLen, std::string &dst) -> bool {
    if (!doc.contains(key))
      return true;
    if (!doc[key].is_string())
      return false;
    const auto &s = doc[key].get_ref<const std::string &>();
    if (s.size() > maxLen || hasNullByte(s))
      return false;
    dst = s;
    return true;
  };
  if (!readText("id", 128, out.id) || !readText("name", 128, out.name) ||
      !readText("author", 128, out.author)) {
    return makeError("INVALID_METADATA", "Invalid id, name, or author field.");
  }

  if (doc.contains("tonePolicy")) {
    if (!parseTonePolicy(doc["tonePolicy"], out.tonePolicy))
      return makeError("INVALID_TONE_POLICY", "Invalid tonePolicy value.");
  }

  if (doc.contains("timeline")) {
    const auto &tl = doc["timeline"];
    if (!tl.is_object())
      return makeError("INVALID_TIMELINE", "timeline must be an object.");
    if (tl.contains("durationSec")) {
      float dur = 8.f;
      if (!readFiniteFloat(tl["durationSec"], dur))
        return makeError("INVALID_TIMELINE", "Invalid timeline.durationSec.");
      out.timeline.durationSec =
          std::clamp(dur, kMinTimelineDurationSec, kMaxTimelineDurationSec);
    }
    if (tl.contains("loop")) {
      if (!tl["loop"].is_boolean())
        return makeError("INVALID_TIMELINE", "timeline.loop must be boolean.");
      out.timeline.loop = tl["loop"].get<bool>();
    }
  }

  if (doc.contains("backgroundRgb")) {
    if (!parseColorJson(doc["backgroundRgb"], out.backgroundRgb))
      return makeError("INVALID_COLOR", "Invalid backgroundRgb color.");
  } else if (doc.contains("background")) {
    const auto &bg = doc["background"];
    if (bg.is_object()) {
      if (bg.contains("color") && !parseColorJson(bg["color"], out.backgroundRgb))
        return makeError("INVALID_COLOR", "Invalid background.color value.");
      else if (bg.contains("rgb") && !parseColorJson(bg["rgb"], out.backgroundRgb))
        return makeError("INVALID_COLOR", "Invalid background.rgb value.");
    } else if (!parseColorJson(bg, out.backgroundRgb)) {
      return makeError("INVALID_COLOR", "Invalid background color.");
    }
  }

  if (doc.contains("glass")) {
    const auto &g = doc["glass"];
    if (!g.is_object())
      return makeError("INVALID_GLASS", "glass must be an object.");
    auto readGlass = [&](const char *key, float &dst) -> bool {
      if (!g.contains(key))
        return true;
      float v = -1.f;
      if (!readFiniteFloat(g[key], v))
        return false;
      dst = (v < 0.f) ? -1.f : std::clamp(v, 0.f, 1.f);
      return true;
    };
    if (!readGlass("headerOpacity", out.glass.headerOpacity) ||
        !readGlass("sidebarOpacity", out.glass.sidebarOpacity) ||
        !readGlass("cardOpacity", out.glass.cardOpacity) ||
        !readGlass("bubbleOpacity", out.glass.bubbleOpacity) ||
        !readGlass("inputOpacity", out.glass.inputOpacity) ||
        !readGlass("popupOpacity", out.glass.popupOpacity)) {
      return makeError("INVALID_GLASS", "Invalid glass opacity override.");
    }
  }

  if (doc.contains("luminance")) {
    const auto &lum = doc["luminance"];
    if (!lum.is_object())
      return makeError("INVALID_LUMINANCE", "luminance must be an object.");
    if (lum.contains("meanLuma")) {
      if (!readFiniteFloat(lum["meanLuma"], out.luminance.meanLuma))
        return makeError("INVALID_LUMINANCE", "Invalid meanLuma.");
      if (out.luminance.meanLuma >= 0.f)
        out.luminance.meanLuma = std::clamp(out.luminance.meanLuma, 0.f, 1.f);
    }
    if (lum.contains("variance")) {
      if (!readFiniteFloat(lum["variance"], out.luminance.variance))
        return makeError("INVALID_LUMINANCE", "Invalid variance.");
      out.luminance.variance = std::clamp(out.luminance.variance, 0.f, 1.f);
    }
    if (lum.contains("recommendedMinScrim")) {
      if (!readFiniteFloat(lum["recommendedMinScrim"],
                           out.luminance.recommendedMinScrim))
        return makeError("INVALID_LUMINANCE", "Invalid recommendedMinScrim.");
      out.luminance.recommendedMinScrim =
          std::clamp(out.luminance.recommendedMinScrim, 0.f, 1.f);
    }
  }

  if (doc.contains("layers")) {
    const auto &layersJson = doc["layers"];
    if (!layersJson.is_array())
      return makeError("INVALID_LAYERS", "layers must be an array.");
    if (layersJson.size() > size_t(kMaxLayers))
      return makeError("TOO_MANY_LAYERS", "Theme exceeds maximum of 8 layers.");

    out.layers.reserve(layersJson.size());
    for (const auto &lj : layersJson) {
      if (!lj.is_object())
        return makeError("INVALID_LAYER", "Each layer must be an object.");
      LayerSpec spec;
      if (!lj.contains("type") || !parseLayerType(lj["type"], spec.type))
        return makeError("INVALID_LAYER_TYPE", "Missing or invalid layer type.");

      if (lj.contains("visible")) {
        if (!lj["visible"].is_boolean())
          return makeError("INVALID_LAYER", "visible must be boolean.");
        spec.visible = lj["visible"].get<bool>();
      }
      if (lj.contains("locked")) {
        if (!lj["locked"].is_boolean())
          return makeError("INVALID_LAYER", "locked must be boolean.");
        spec.locked = lj["locked"].get<bool>();
      }
      if (lj.contains("blend") && !parseBlendMode(lj["blend"], spec.blend))
        return makeError("INVALID_BLEND", "Invalid layer blend mode.");
      if (lj.contains("motion") && !parseParticleMotion(lj["motion"], spec.motion))
        return makeError("INVALID_MOTION", "Invalid particle motion.");
      if (lj.contains("shape") && !parseParticleShape(lj["shape"], spec.shape))
        return makeError("INVALID_SHAPE", "Invalid particle shape.");
      if (lj.contains("reaction") &&
          !parsePointerReaction(lj["reaction"], spec.reaction))
        return makeError("INVALID_REACTION", "Invalid pointer reaction.");
      if (lj.contains("colorStart") &&
          !parseColorJson(lj["colorStart"], spec.colorStart))
        return makeError("INVALID_COLOR", "Invalid colorStart hex color.");
      if (lj.contains("colorEnd") &&
          !parseColorJson(lj["colorEnd"], spec.colorEnd))
        return makeError("INVALID_COLOR", "Invalid colorEnd hex color.");

      auto readClampedFloat = [&](const char *key, float lo, float hi,
                                  float &dst) -> bool {
        if (!lj.contains(key))
          return true;
        float v = 0.f;
        if (!readFiniteFloat(lj[key], v))
          return false;
        dst = std::clamp(v, lo, hi);
        return true;
      };
      if (!readClampedFloat("opacity", 0.f, 1.f, spec.opacity) ||
          !readClampedFloat("speed", 0.f, 5.f, spec.speed) ||
          !readClampedFloat("angle", -360.f, 360.f, spec.angle) ||
          !readClampedFloat("scale", 0.05f, 10.f, spec.scale) ||
          !readClampedFloat("offsetX", -2.f, 2.f, spec.offsetX) ||
          !readClampedFloat("offsetY", -2.f, 2.f, spec.offsetY) ||
          !readClampedFloat("blurAmount", 0.f, 64.f, spec.blurAmount) ||
          !readClampedFloat("size", 0.5f, 64.f, spec.size) ||
          !readClampedFloat("glow", 0.f, 2.f, spec.glow) ||
          !readClampedFloat("spread", 0.f, 2.f, spec.spread) ||
          !readClampedFloat("density", 0.f, 4.f, spec.density) ||
          !readClampedFloat("radius", 0.f, 1000.f, spec.radius) ||
          !readClampedFloat("strength", 0.f, 2.f, spec.strength)) {
        return makeError("INVALID_NUMBER", "Invalid or non-finite numeric layer parameter.");
      }

      if (lj.contains("count")) {
        int cnt = 0;
        if (!readBoundedInt(lj["count"], 0, kMaxParticlesDesktop, cnt))
          return makeError("INVALID_COUNT", "Invalid particle count.");
        spec.count = cnt;
      } else {
        switch (spec.type) {
        case LayerType::Gradient:
        case LayerType::Image:
        case LayerType::Ribbon:
        case LayerType::Path:
        case LayerType::Contours:
          spec.count = 0;
          break;
        default:
          break;
        }
      }

      if (lj.contains("reboundMs")) {
        if (!readBoundedInt(lj["reboundMs"], 50, 5000, spec.reboundMs))
          return makeError("INVALID_NUMBER", "Invalid reboundMs.");
      }

      if (lj.contains("bezierPoints")) {
        const auto &bp = lj["bezierPoints"];
        if (!bp.is_array() || bp.size() != 8)
          return makeError("INVALID_BEZIER", "bezierPoints must have 8 numbers.");
        for (size_t i = 0; i < 8; ++i) {
          float pt = 0.f;
          if (!readFiniteFloat(bp[i], pt))
            return makeError("INVALID_BEZIER", "Non-finite bezier point.");
          spec.bezierPoints[i] = std::clamp(pt, -50.f, 150.f);
        }
      }

      if (lj.contains("title")) {
        if (!lj["title"].is_string())
          return makeError("INVALID_LAYER", "title must be string.");
        const auto &t = lj["title"].get_ref<const std::string &>();
        if (t.size() > 128 || hasNullByte(t))
          return makeError("INVALID_LAYER", "Invalid layer title.");
        spec.title = t;
      }

      if (lj.contains("assetPath")) {
        if (!lj["assetPath"].is_string())
          return makeError("INVALID_ASSET_PATH", "assetPath must be string.");
        const auto &ap = lj["assetPath"].get_ref<const std::string &>();
        if (!ap.empty() && !isSafeZipEntryPath(ap, false))
          return makeError("UNSAFE_ASSET_PATH", "Unsafe layer assetPath rejected.");
        spec.assetPath = ap;
      }

      if (lj.contains("gradientStops")) {
        const auto &gs = lj["gradientStops"];
        if (!gs.is_array() || gs.size() > size_t(kMaxGradientStops))
          return makeError("INVALID_GRADIENT_STOPS",
                           "gradientStops must be an array of at most 6 stops.");
        spec.gradientStops.reserve(gs.size());
        float prevPos = 0.f;
        for (const auto &sj : gs) {
          if (!sj.is_object() || !sj.contains("pos") || !sj.contains("color"))
            return makeError("INVALID_GRADIENT_STOPS",
                             "Each gradient stop requires pos and color.");
          GradientStop stop;
          if (!readFiniteFloat(sj["pos"], stop.pos) || stop.pos <= 0.f ||
              stop.pos >= 100.f || stop.pos <= prevPos) {
            return makeError("INVALID_GRADIENT_STOPS",
                             "Gradient stop pos must be strictly ascending in (0, 100).");
          }
          if (!parseColorJson(sj["color"], stop.color))
            return makeError("INVALID_GRADIENT_STOPS",
                             "Invalid gradient stop color.");
          prevPos = stop.pos;
          spec.gradientStops.push_back(stop);
        }
      }

      if (lj.contains("keyframes")) {
        const auto &kfs = lj["keyframes"];
        if (!kfs.is_array() || kfs.size() > size_t(kMaxKeyframesPerLayer))
          return makeError("INVALID_KEYFRAMES",
                           "keyframes must be an array of at most 64 items.");
        spec.keyframes.reserve(kfs.size());
        int prevAt = -1;
        for (const auto &kj : kfs) {
          if (!kj.is_object() || !kj.contains("at"))
            return makeError("INVALID_KEYFRAMES",
                             "Each keyframe must be an object with integer at.");
          LayerKeyframe kf;
          const auto &atNode = kj["at"];
          if (!atNode.is_number_integer() || atNode.is_boolean()) {
            return makeError("INVALID_KEYFRAMES",
                             "Keyframe at must be an integer in [0, 1000].");
          }
          const int64_t atVal = atNode.get<int64_t>();
          if (atVal < 0 || atVal > 1000 || atVal <= prevAt) {
            return makeError("INVALID_KEYFRAMES",
                             "Keyframe at must be strictly ascending in [0, 1000].");
          }
          kf.at = int(atVal);
          if (kj.contains("ease") && !parseKeyframeEase(kj["ease"], kf.ease)) {
            return makeError("INVALID_KEYFRAMES", "Invalid keyframe ease.");
          }
          kf.opacity = spec.opacity;
          kf.scale = spec.scale;
          kf.offsetX = spec.offsetX;
          kf.offsetY = spec.offsetY;
          kf.angle = spec.angle;
          kf.size = spec.size;
          kf.glow = spec.glow;
          kf.bezierPoints = spec.bezierPoints;
          auto readKfFloat = [&](const char *key, float lo, float hi,
                                 float &dst) -> bool {
            if (!kj.contains(key))
              return true;
            float v = 0.f;
            if (!readFiniteFloat(kj[key], v))
              return false;
            dst = std::clamp(v, lo, hi);
            return true;
          };
          if (!readKfFloat("opacity", 0.f, 1.f, kf.opacity) ||
              !readKfFloat("scale", 0.05f, 10.f, kf.scale) ||
              !readKfFloat("offsetX", -2.f, 2.f, kf.offsetX) ||
              !readKfFloat("offsetY", -2.f, 2.f, kf.offsetY) ||
              !readKfFloat("angle", -360.f, 360.f, kf.angle) ||
              !readKfFloat("size", 0.5f, 64.f, kf.size) ||
              !readKfFloat("glow", 0.f, 2.f, kf.glow)) {
            return makeError("INVALID_KEYFRAMES",
                             "Invalid numeric keyframe property.");
          }
          if (kj.contains("bezierPoints")) {
            const auto &kbp = kj["bezierPoints"];
            if (!kbp.is_array() || kbp.size() != 8)
              return makeError("INVALID_KEYFRAMES",
                               "Keyframe bezierPoints must have 8 numbers.");
            for (size_t bi = 0; bi < 8; ++bi) {
              float pt = 0.f;
              if (!readFiniteFloat(kbp[bi], pt))
                return makeError("INVALID_KEYFRAMES",
                                 "Non-finite keyframe bezier point.");
              kf.bezierPoints[bi] = std::clamp(pt, -50.f, 150.f);
            }
          }
          prevAt = kf.at;
          spec.keyframes.push_back(kf);
        }
      }

      out.layers.push_back(std::move(spec));
    }
  }

  out.sha256 = computeSha256(reinterpret_cast<const uint8_t *>(jsonText.data()),
                             jsonText.size());
  return ValidationResult{true, "", ""};
}

ValidationResult parseThemePackageFromZip(const uint8_t *data, size_t size,
                                          ThemePackage &out) {
  out = ThemePackage{};
  std::vector<ZipEntryMeta> entries;
  size_t cdOffset = 0;
  ValidationResult err;
  if (!parseCentralDirectory(data, size, entries, cdOffset, err))
    return err;

  std::unordered_map<std::string, size_t> indexByName;
  indexByName.reserve(entries.size());
  for (size_t i = 0; i < entries.size(); ++i)
    indexByName.emplace(entries[i].name, i);

  auto themeIt = indexByName.find("theme.json");
  if (themeIt == indexByName.end() || entries[themeIt->second].isDir)
    return makeError("MISSING_THEME_JSON", "Archive missing theme.json.");

  size_t runningUnpacked = 0;
  std::vector<uint8_t> themeJsonBytes;
  if (!extractZipEntry(data, cdOffset, entries[themeIt->second],
                       kMaxThemeJsonBytes, runningUnpacked, themeJsonBytes, err)) {
    return err;
  }

  if (auto manifestIt = indexByName.find("manifest.json");
      manifestIt != indexByName.end() && !entries[manifestIt->second].isDir) {
    std::vector<uint8_t> manifestBytes;
    if (!extractZipEntry(data, cdOffset, entries[manifestIt->second],
                         256u * 1024u, runningUnpacked, manifestBytes, err)) {
      return err;
    }
    const auto mDoc = nlohmann::json::parse(manifestBytes.begin(),
                                            manifestBytes.end(), nullptr, false);
    if (mDoc.is_discarded() || !mDoc.is_object())
      return makeError("INVALID_MANIFEST", "Invalid manifest.json.");
    if (mDoc.contains("version") &&
        (!mDoc["version"].is_number_integer() || mDoc["version"].is_boolean() ||
         mDoc["version"].get<int64_t>() != 1)) {
      return makeError("INVALID_MANIFEST_VERSION", "Unsupported manifest version.");
    }
  }

  const std::string_view jsonView(
      reinterpret_cast<const char *>(themeJsonBytes.data()),
      themeJsonBytes.size());
  err = parseThemePackageFromJson(jsonView, out);
  if (!err.ok)
    return err;

  auto extractOptionalWebp = [&](const char *path,
                                 std::vector<uint8_t> &dst,
                                 LuminanceStats *lumaOut) -> bool {
    auto it = indexByName.find(path);
    if (it == indexByName.end() || entries[it->second].isDir)
      return true;
    if (!extractZipEntry(data, cdOffset, entries[it->second], kMaxArchiveBytes,
                         runningUnpacked, dst, err)) {
      return false;
    }
#if defined(COHAVORA_FX_HAS_WEBP) && COHAVORA_FX_HAS_WEBP
    int w = 0, h = 0;
    if (!WebPGetInfo(dst.data(), dst.size(), &w, &h) || w <= 0 || h <= 0) {
      std::vector<uint8_t>{}.swap(dst);
      err = makeError("INVALID_WEBP", "Invalid WebP image asset.");
      return false;
    }
    std::vector<uint8_t> tmpRgba;
    int dw = 0, dh = 0;
    if (!decodeWebpToRgbaBounded(dst.data(), dst.size(), 256, 256, tmpRgba, dw,
                                 dh) ||
        dw <= 0 || dh <= 0) {
      std::vector<uint8_t>{}.swap(dst);
      std::vector<uint8_t>{}.swap(tmpRgba);
      err = makeError("INVALID_WEBP", "Corrupt WebP image asset.");
      return false;
    }
    if (lumaOut && lumaOut->meanLuma < 0.f) {
      *lumaOut = computeLuminanceStatsRgba(tmpRgba.data(), dw, dh);
    }
    std::vector<uint8_t>{}.swap(tmpRgba);
#else
    (void)lumaOut;
    std::vector<uint8_t>{}.swap(dst);
    err = makeError("WEBP_UNSUPPORTED",
                    "WebP image decoding is not enabled in this build.");
    return false;
#endif
    return true;
  };

  if (!extractOptionalWebp("assets/bg_desktop.webp", out.bgDesktopWebp,
                           &out.luminance) ||
      !extractOptionalWebp("assets/bg_mobile.webp", out.bgMobileWebp,
                           &out.luminance) ||
      !extractOptionalWebp("assets/poster.webp", out.posterWebp, nullptr)) {
    out = ThemePackage{};
    return err;
  }

  for (const auto &layer : out.layers) {
    if (!layer.assetPath.empty()) {
      const bool supportedSlot =
          (layer.assetPath == "assets/bg_desktop.webp" ||
           layer.assetPath == "assets/bg_mobile.webp" ||
           layer.assetPath == "assets/poster.webp");
      if (!supportedSlot) {
        out = ThemePackage{};
        return makeError("UNSUPPORTED_ASSET_PATH",
                         "Unsupported layer assetPath.");
      }
      auto it = indexByName.find(layer.assetPath);
      if (it == indexByName.end() || entries[it->second].isDir) {
        out = ThemePackage{};
        return makeError("MISSING_ASSET", "Layer assetPath missing from archive.");
      }
    }
  }

  out.sha256 = computeSha256(data, size);
  return ValidationResult{true, "", ""};
}

std::string serializeThemeJsonString(const ThemePackage &pkg, bool includeLuminance,
                                     size_t maxBytes) {
  nlohmann::json doc = nlohmann::json::object();
  doc["version"] = 1;
  if (!pkg.id.empty())
    doc["id"] = pkg.id;
  if (!pkg.name.empty())
    doc["name"] = pkg.name;
  if (!pkg.author.empty())
    doc["author"] = pkg.author;
  doc["tonePolicy"] = tonePolicyName(pkg.tonePolicy);
  doc["background"] = formatHexColor(pkg.backgroundRgb);

  const bool hasAnyKeyframes = std::any_of(
      pkg.layers.begin(), pkg.layers.end(),
      [](const LayerSpec &layer) { return !layer.keyframes.empty(); });
  if (hasAnyKeyframes || pkg.timeline.durationSec != 8.f ||
      !pkg.timeline.loop) {
    nlohmann::json tl = nlohmann::json::object();
    tl["durationSec"] = std::clamp(pkg.timeline.durationSec,
                                   kMinTimelineDurationSec,
                                   kMaxTimelineDurationSec);
    tl["loop"] = pkg.timeline.loop;
    doc["timeline"] = std::move(tl);
  }

  nlohmann::json glass = nlohmann::json::object();
  if (pkg.glass.headerOpacity >= 0.f)
    glass["headerOpacity"] = pkg.glass.headerOpacity;
  if (pkg.glass.sidebarOpacity >= 0.f)
    glass["sidebarOpacity"] = pkg.glass.sidebarOpacity;
  if (pkg.glass.cardOpacity >= 0.f)
    glass["cardOpacity"] = pkg.glass.cardOpacity;
  if (pkg.glass.bubbleOpacity >= 0.f)
    glass["bubbleOpacity"] = pkg.glass.bubbleOpacity;
  if (pkg.glass.inputOpacity >= 0.f)
    glass["inputOpacity"] = pkg.glass.inputOpacity;
  if (pkg.glass.popupOpacity >= 0.f)
    glass["popupOpacity"] = pkg.glass.popupOpacity;
  if (!glass.empty())
    doc["glass"] = std::move(glass);

  if (includeLuminance && pkg.luminance.meanLuma >= 0.f) {
    nlohmann::json lum = nlohmann::json::object();
    lum["meanLuma"] = pkg.luminance.meanLuma;
    lum["variance"] = pkg.luminance.variance;
    lum["recommendedMinScrim"] = pkg.luminance.recommendedMinScrim;
    doc["luminance"] = std::move(lum);
  }

  nlohmann::json layers = nlohmann::json::array();
  const size_t nLayers = std::min(pkg.layers.size(), size_t(kMaxLayers));
  for (size_t i = 0; i < nLayers; ++i) {
    const auto &l = pkg.layers[i];
    nlohmann::json lj = nlohmann::json::object();
    lj["type"] = layerTypeName(l.type);
    lj["visible"] = l.visible;
    lj["locked"] = l.locked;
    lj["opacity"] = l.opacity;
    lj["blend"] = blendModeName(l.blend);
    lj["speed"] = l.speed;
    lj["colorStart"] = formatHexColor(l.colorStart);
    lj["colorEnd"] = formatHexColor(l.colorEnd);
    lj["angle"] = l.angle;
    lj["scale"] = l.scale;
    lj["offsetX"] = l.offsetX;
    lj["offsetY"] = l.offsetY;
    lj["blurAmount"] = l.blurAmount;
    lj["count"] = std::clamp(l.count, 0, kMaxParticlesDesktop);
    lj["size"] = l.size;
    lj["glow"] = l.glow;
    lj["spread"] = l.spread;
    lj["density"] = l.density;
    lj["motion"] = particleMotionName(l.motion);
    lj["shape"] = particleShapeName(l.shape);
    lj["reaction"] = pointerReactionName(l.reaction);
    lj["radius"] = l.radius;
    lj["strength"] = l.strength;
    lj["reboundMs"] = l.reboundMs;
    lj["bezierPoints"] = l.bezierPoints;
    if (!l.title.empty())
      lj["title"] = l.title;
    if (!l.assetPath.empty())
      lj["assetPath"] = l.assetPath;
    if (!l.gradientStops.empty()) {
      nlohmann::json stops = nlohmann::json::array();
      const size_t nStops =
          std::min(l.gradientStops.size(), size_t(kMaxGradientStops));
      for (size_t si = 0; si < nStops; ++si) {
        nlohmann::json sj = nlohmann::json::object();
        sj["pos"] = l.gradientStops[si].pos;
        sj["color"] = formatHexColor(l.gradientStops[si].color);
        stops.push_back(std::move(sj));
      }
      lj["gradientStops"] = std::move(stops);
    }
    if (!l.keyframes.empty()) {
      nlohmann::json kfs = nlohmann::json::array();
      const size_t nKfs =
          std::min(l.keyframes.size(), size_t(kMaxKeyframesPerLayer));
      const bool needsBezier =
          (l.type == LayerType::Ribbon || l.type == LayerType::Path ||
           l.type == LayerType::Particles);
      for (size_t ki = 0; ki < nKfs; ++ki) {
        const auto &kf = l.keyframes[ki];
        nlohmann::json kj = nlohmann::json::object();
        kj["at"] = kf.at;
        kj["ease"] = keyframeEaseName(kf.ease);
        kj["opacity"] = kf.opacity;
        kj["scale"] = kf.scale;
        kj["offsetX"] = kf.offsetX;
        kj["offsetY"] = kf.offsetY;
        kj["angle"] = kf.angle;
        kj["size"] = kf.size;
        kj["glow"] = kf.glow;
        if (needsBezier || kf.bezierPoints != l.bezierPoints)
          kj["bezierPoints"] = kf.bezierPoints;
        kfs.push_back(std::move(kj));
      }
      lj["keyframes"] = std::move(kfs);
    }
    layers.push_back(std::move(lj));
  }
  doc["layers"] = std::move(layers);

  const std::string jsonStr = doc.dump();
  if (jsonStr.size() > maxBytes)
    return {};
  return jsonStr;
}

std::string encodeThemeShareCode(const ThemePackage &pkg) {
#if defined(COHAVORA_FX_HAS_ZLIB) && COHAVORA_FX_HAS_ZLIB
  const std::string jsonStr =
      serializeThemeJsonString(pkg, false, kMaxShareJsonBytes);
  if (jsonStr.empty())
    return {};

  uLongf compCap = compressBound(uLong(jsonStr.size()));
  std::vector<uint8_t> comp(compCap);
  if (compress2(comp.data(), &compCap,
                reinterpret_cast<const Bytef *>(jsonStr.data()),
                uLong(jsonStr.size()), Z_BEST_COMPRESSION) != Z_OK) {
    return {};
  }
  comp.resize(size_t(compCap));

  std::string code =
      std::string(kSharePrefix) + base64UrlEncode(comp.data(), comp.size());
  if (code.size() > kMaxShareCodeChars)
    return {};
  return code;
#else
  (void)pkg;
  return {};
#endif
}

ValidationResult parseThemeShareCode(std::string_view shareCode,
                                     ThemePackage &out) {
  out = ThemePackage{};
  if (shareCode.empty())
    return makeError("EMPTY_SHARE_CODE", "Share code is empty.");
  if (shareCode.size() > kMaxShareCodeChars)
    return makeError("SHARE_CODE_TOO_LONG", "Share code exceeds 16384 character limit.");
  if (!shareCode.starts_with(kSharePrefix))
    return makeError("INVALID_PREFIX", "Share code must start with cohatheme1:.");

  const std::string_view payload = shareCode.substr(kSharePrefix.size());
  if (payload.empty())
    return makeError("EMPTY_PAYLOAD", "Share code payload is empty.");

  std::vector<uint8_t> comp;
  if (!base64UrlDecode(payload, comp))
    return makeError("INVALID_BASE64URL", "Share code contains invalid base64url.");

#if defined(COHAVORA_FX_HAS_ZLIB) && COHAVORA_FX_HAS_ZLIB
  z_stream zs{};
  if (inflateInit(&zs) != Z_OK)
    return makeError("ZLIB_INIT_FAILED", "Failed to initialize zlib inflate.");
  zs.next_in = comp.empty() ? nullptr : comp.data();
  zs.avail_in = static_cast<uInt>(comp.size());

  std::string jsonStr;
  std::array<char, 16384> chunk{};
  int rc = Z_OK;
  while (true) {
    zs.next_out = reinterpret_cast<Bytef *>(chunk.data());
    zs.avail_out = static_cast<uInt>(chunk.size());
    rc = inflate(&zs, Z_NO_FLUSH);
    const size_t produced = chunk.size() - size_t(zs.avail_out);
    if (jsonStr.size() + produced > kMaxShareJsonBytes) {
      inflateEnd(&zs);
      return makeError("SHARE_BOMB", "Decompressed share code exceeds limit.");
    }
    if (produced > 0)
      jsonStr.append(chunk.data(), produced);
    if (rc == Z_STREAM_END)
      break;
    if (rc != Z_OK && rc != Z_BUF_ERROR) {
      inflateEnd(&zs);
      return makeError("ZLIB_CORRUPT", "Share code zlib payload is corrupt.");
    }
    if (zs.avail_in == 0 && produced == 0) {
      inflateEnd(&zs);
      return makeError("ZLIB_TRUNCATED", "Share code zlib payload is truncated.");
    }
  }
  const bool trailingInput = (zs.avail_in != 0);
  inflateEnd(&zs);
  if (trailingInput)
    return makeError("ZLIB_TRAILING", "Unexpected trailing bytes in share code.");

  return parseThemePackageFromJson(jsonStr, out);
#else
  return makeError("ZLIB_UNAVAILABLE", "zlib support is disabled.");
#endif
}

bool encodeRgbaToWebp(const uint8_t *rgba, int width, int height,
                      int strideBytes, float quality,
                      std::vector<uint8_t> &outWebp) {
  outWebp.clear();
#if defined(COHAVORA_FX_HAS_WEBP) && COHAVORA_FX_HAS_WEBP
  if (!rgba || width <= 0 || height <= 0 || strideBytes < width * 4)
    return false;
  if (uint64_t(width) * uint64_t(height) > uint64_t(kMaxImagePixels))
    return false;
  const float q = std::clamp(quality, 10.f, 100.f);
  uint8_t *encoded = nullptr;
  const size_t encodedSize =
      WebPEncodeRGBA(rgba, width, height, strideBytes, q, &encoded);
  if (encodedSize == 0 || !encoded) {
    if (encoded)
      WebPFree(encoded);
    return false;
  }
  outWebp.assign(encoded, encoded + encodedSize);
  WebPFree(encoded);
  return true;
#else
  (void)rgba;
  (void)width;
  (void)height;
  (void)strideBytes;
  (void)quality;
  return false;
#endif
}

ValidationResult encodeThemePackageToZip(const ThemePackage &pkg,
                                         std::vector<uint8_t> &outZip) {
  outZip.clear();
#if defined(COHAVORA_FX_HAS_ZLIB) && COHAVORA_FX_HAS_ZLIB
  const std::string themeJson =
      serializeThemeJsonString(pkg, true, kMaxThemeJsonBytes);
  if (themeJson.empty())
    return makeError("JSON_TOO_LARGE", "Serialized theme JSON exceeds limit.");

  nlohmann::json manifest = nlohmann::json::object();
  manifest["version"] = 1;
  if (!pkg.id.empty())
    manifest["id"] = pkg.id;
  if (!pkg.name.empty())
    manifest["name"] = pkg.name;
  if (!pkg.author.empty())
    manifest["author"] = pkg.author;
  const std::string manifestJson = manifest.dump();

  struct ZipWriteEntry {
    std::string name;
    const uint8_t *data = nullptr;
    size_t size = 0;
    bool deflateCompress = false;
  };
  std::vector<ZipWriteEntry> inputs;
  inputs.reserve(5);
  inputs.push_back({"manifest.json",
                    reinterpret_cast<const uint8_t *>(manifestJson.data()),
                    manifestJson.size(), true});
  inputs.push_back({"theme.json",
                    reinterpret_cast<const uint8_t *>(themeJson.data()),
                    themeJson.size(), true});
  if (!pkg.bgDesktopWebp.empty()) {
    inputs.push_back({"assets/bg_desktop.webp", pkg.bgDesktopWebp.data(),
                      pkg.bgDesktopWebp.size(), false});
  }
  if (!pkg.bgMobileWebp.empty()) {
    inputs.push_back({"assets/bg_mobile.webp", pkg.bgMobileWebp.data(),
                      pkg.bgMobileWebp.size(), false});
  }
  if (!pkg.posterWebp.empty()) {
    inputs.push_back({"assets/poster.webp", pkg.posterWebp.data(),
                      pkg.posterWebp.size(), false});
  }

  auto pushLe16 = [](std::vector<uint8_t> &dst, uint16_t v) {
    dst.push_back(uint8_t(v & 0xFFu));
    dst.push_back(uint8_t((v >> 8) & 0xFFu));
  };
  auto pushLe32 = [](std::vector<uint8_t> &dst, uint32_t v) {
    dst.push_back(uint8_t(v & 0xFFu));
    dst.push_back(uint8_t((v >> 8) & 0xFFu));
    dst.push_back(uint8_t((v >> 16) & 0xFFu));
    dst.push_back(uint8_t((v >> 24) & 0xFFu));
  };

  struct CentralRecord {
    std::string name;
    uint16_t method = 0;
    uint32_t crc = 0;
    uint32_t compSize = 0;
    uint32_t uncompSize = 0;
    uint32_t localOffset = 0;
  };
  std::vector<CentralRecord> records;
  records.reserve(inputs.size());
  size_t totalUnpacked = 0;

  for (const auto &in : inputs) {
    if (!isSafeZipEntryPath(in.name, false))
      return makeError("UNSAFE_PATH", "Invalid archive path.");
    totalUnpacked += in.size;
    if (totalUnpacked > kMaxUnpackedBytes)
      return makeError("UNPACKED_TOO_LARGE", "Theme unpacked payload exceeds limit.");

    const uint32_t crc = static_cast<uint32_t>(
        crc32(0L, in.data, static_cast<uInt>(in.size)));
    std::vector<uint8_t> compressed;
    uint16_t method = 0;
    const uint8_t *payloadPtr = in.data;
    size_t payloadSize = in.size;

    if (in.deflateCompress && in.size > 0) {
      z_stream zs{};
      if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8,
                       Z_DEFAULT_STRATEGY) == Z_OK) {
        compressed.resize(deflateBound(&zs, static_cast<uLong>(in.size)));
        zs.next_in = const_cast<Bytef *>(in.data);
        zs.avail_in = static_cast<uInt>(in.size);
        zs.next_out = compressed.data();
        zs.avail_out = static_cast<uInt>(compressed.size());
        const int rc = deflate(&zs, Z_FINISH);
        const size_t outLen = size_t(zs.total_out);
        deflateEnd(&zs);
        if (rc == Z_STREAM_END && outLen < in.size) {
          compressed.resize(outLen);
          method = 8;
          payloadPtr = compressed.data();
          payloadSize = compressed.size();
        }
      }
    }

    if (outZip.size() + 30 + in.name.size() + payloadSize > kMaxArchiveBytes)
      return makeError("ARCHIVE_TOO_LARGE", "Encoded theme exceeds archive limit.");

    CentralRecord rec;
    rec.name = in.name;
    rec.method = method;
    rec.crc = crc;
    rec.compSize = static_cast<uint32_t>(payloadSize);
    rec.uncompSize = static_cast<uint32_t>(in.size);
    rec.localOffset = static_cast<uint32_t>(outZip.size());

    pushLe32(outZip, 0x04034B50u);
    pushLe16(outZip, 20u);
    pushLe16(outZip, 0u);
    pushLe16(outZip, method);
    pushLe16(outZip, 0u);
    pushLe16(outZip, 0u);
    pushLe32(outZip, crc);
    pushLe32(outZip, rec.compSize);
    pushLe32(outZip, rec.uncompSize);
    pushLe16(outZip, static_cast<uint16_t>(in.name.size()));
    pushLe16(outZip, 0u);
    outZip.insert(outZip.end(), in.name.begin(), in.name.end());
    if (payloadSize > 0)
      outZip.insert(outZip.end(), payloadPtr, payloadPtr + payloadSize);

    records.push_back(std::move(rec));
  }

  const uint32_t cdOffset = static_cast<uint32_t>(outZip.size());
  for (const auto &rec : records) {
    pushLe32(outZip, 0x02014B50u);
    pushLe16(outZip, 20u);
    pushLe16(outZip, 20u);
    pushLe16(outZip, 0u);
    pushLe16(outZip, rec.method);
    pushLe16(outZip, 0u);
    pushLe16(outZip, 0u);
    pushLe32(outZip, rec.crc);
    pushLe32(outZip, rec.compSize);
    pushLe32(outZip, rec.uncompSize);
    pushLe16(outZip, static_cast<uint16_t>(rec.name.size()));
    pushLe16(outZip, 0u);
    pushLe16(outZip, 0u);
    pushLe16(outZip, 0u);
    pushLe16(outZip, 0u);
    pushLe32(outZip, 0u);
    pushLe32(outZip, rec.localOffset);
    outZip.insert(outZip.end(), rec.name.begin(), rec.name.end());
  }
  const uint32_t cdSize = static_cast<uint32_t>(outZip.size()) - cdOffset;

  pushLe32(outZip, 0x06054B50u);
  pushLe16(outZip, 0u);
  pushLe16(outZip, 0u);
  pushLe16(outZip, static_cast<uint16_t>(records.size()));
  pushLe16(outZip, static_cast<uint16_t>(records.size()));
  pushLe32(outZip, cdSize);
  pushLe32(outZip, cdOffset);
  pushLe16(outZip, 0u);

  if (outZip.size() > kMaxArchiveBytes) {
    outZip.clear();
    return makeError("ARCHIVE_TOO_LARGE", "Encoded theme exceeds 20MB limit.");
  }
  return ValidationResult{true, "", ""};
#else
  (void)pkg;
  return makeError("ZLIB_UNAVAILABLE", "zlib support is disabled.");
#endif
}

std::array<uint8_t, 32> effectivePackageHash(const ThemePackage &pkg) {
  for (uint8_t b : pkg.sha256) {
    if (b != 0)
      return pkg.sha256;
  }
  std::string seed = pkg.id + "|" + pkg.name + "|" +
                     std::to_string(pkg.version) + "|" +
                     std::to_string(pkg.backgroundRgb) + "|" +
                     std::to_string(pkg.timeline.durationSec) + "|" +
                     (pkg.timeline.loop ? "1" : "0") + "|" +
                     std::to_string(pkg.layers.size());
  for (const auto &l : pkg.layers) {
    seed += "|" + std::to_string(l.gradientStops.size()) + ":" +
            std::to_string(l.keyframes.size());
  }
  return computeSha256(reinterpret_cast<const uint8_t *>(seed.data()),
                       seed.size());
}

EvaluatedLayerParams evaluateLayerAtTime(const LayerSpec &layer,
                                         float timeSec,
                                         float durationSec,
                                         bool loop) {
  EvaluatedLayerParams out;
  out.opacity = layer.opacity;
  out.scale = layer.scale;
  out.offsetX = layer.offsetX;
  out.offsetY = layer.offsetY;
  out.angle = layer.angle;
  out.size = layer.size;
  out.glow = layer.glow;
  out.bezierPoints = layer.bezierPoints;
  if (layer.keyframes.empty())
    return out;

  const float dur =
      std::clamp(durationSec, kMinTimelineDurationSec, kMaxTimelineDurationSec);
  const float safeTime = std::isfinite(timeSec) ? timeSec : 0.f;
  const float phase =
      loop ? std::fmod(std::max(0.f, safeTime), dur) : std::clamp(safeTime, 0.f, dur);
  const float tickF = (phase / dur) * 1000.f;

  const auto &kfs = layer.keyframes;
  size_t rightIdx = kfs.size();
  for (size_t i = 0; i < kfs.size(); ++i) {
    if (float(kfs[i].at) >= tickF) {
      rightIdx = i;
      break;
    }
  }
  const LayerKeyframe *a = nullptr;
  const LayerKeyframe *b = nullptr;
  if (rightIdx >= kfs.size()) {
    a = &kfs.back();
    b = &kfs.back();
  } else if (rightIdx == 0) {
    a = &kfs.front();
    b = &kfs.front();
  } else {
    a = &kfs[rightIdx - 1];
    b = &kfs[rightIdx];
  }

  float f = (a == b || tickF >= float(b->at))
                ? 1.f
                : std::clamp((tickF - float(a->at)) / float(b->at - a->at), 0.f, 1.f);
  if (a->ease == KeyframeEase::Smooth) {
    f = f * f * (3.f - 2.f * f);
  } else if (a->ease == KeyframeEase::Hold && f < 1.f) {
    f = 0.f;
  }

  out.opacity = a->opacity + (b->opacity - a->opacity) * f;
  out.scale = a->scale + (b->scale - a->scale) * f;
  out.offsetX = a->offsetX + (b->offsetX - a->offsetX) * f;
  out.offsetY = a->offsetY + (b->offsetY - a->offsetY) * f;
  out.angle = a->angle + (b->angle - a->angle) * f;
  out.size = a->size + (b->size - a->size) * f;
  out.glow = a->glow + (b->glow - a->glow) * f;
  for (size_t i = 0; i < 8; ++i) {
    out.bezierPoints[i] =
        a->bezierPoints[i] + (b->bezierPoints[i] - a->bezierPoints[i]) * f;
  }
  return out;
}

EffectiveTone resolveEffectiveTone(EffectiveTone userPreferred,
                                   TonePolicy policy,
                                   uint32_t backgroundRgb,
                                   float meanLuma) {
  switch (policy) {
  case TonePolicy::ForceLight:
    return EffectiveTone::Light;
  case TonePolicy::ForceDark:
    return EffectiveTone::Dark;
  case TonePolicy::ForceTeal:
    return EffectiveTone::Teal;
  case TonePolicy::Auto:
  default:
    break;
  }
  float luma = meanLuma;
  if (luma < 0.f) {
    const float r = float((backgroundRgb >> 16) & 0xFFu);
    const float g = float((backgroundRgb >> 8) & 0xFFu);
    const float b = float(backgroundRgb & 0xFFu);
    luma = (0.2126f * r + 0.7152f * g + 0.0722f * b) / 255.f;
  }
  if (userPreferred != EffectiveTone::Dark && luma < 0.28f)
    return EffectiveTone::Dark;
  return userPreferred;
}

} // namespace Cohavora::Effects

extern "C" {
int cohavora_fx_validate_zip(const uint8_t *data, size_t size, char *err_buf,
                             size_t err_cap) {
  Cohavora::Effects::ThemePackage pkg;
  const auto res = Cohavora::Effects::parseThemePackageFromZip(data, size, pkg);
  Cohavora::Effects::copySafeError(err_buf, err_cap, res);
  return res.ok ? 1 : 0;
}

int cohavora_fx_validate_share_code(const char *code_utf8, char *err_buf,
                                    size_t err_cap) {
  if (!code_utf8) {
    const auto res =
        Cohavora::Effects::makeError("NULL_INPUT", "Share code pointer is null.");
    Cohavora::Effects::copySafeError(err_buf, err_cap, res);
    return 0;
  }
  Cohavora::Effects::ThemePackage pkg;
  const auto res = Cohavora::Effects::parseThemeShareCode(
      std::string_view(code_utf8), pkg);
  Cohavora::Effects::copySafeError(err_buf, err_cap, res);
  return res.ok ? 1 : 0;
}
}
