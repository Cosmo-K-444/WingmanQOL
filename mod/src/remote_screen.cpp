// Remote Screen auto-login mirror: see remote_screen.hpp for the
// protocol credit, Reference-mod deviation note, and security rules.
#include "wingman/remote_screen.hpp"
#include "wingman/wingman.hpp"
#include <arpa/inet.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

namespace wingman {
namespace {

int64_t nowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
uint16_t readU16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}
uint32_t readU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
void appendU16(std::string& out, uint16_t v) {
  out += static_cast<char>(v & 0xff);
  out += static_cast<char>((v >> 8) & 0xff);
}
void appendU32(std::string& out, uint32_t v) {
  for (int i = 0; i < 4; ++i) out += static_cast<char>((v >> (8 * i)) & 0xff);
}
void appendU64(std::string& out, uint64_t v) {
  for (int i = 0; i < 8; ++i) out += static_cast<char>((v >> (8 * i)) & 0xff);
}

}  // namespace

void secureClear(void* p, size_t len) {
  volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
  for (size_t i = 0; i < len; ++i) v[i] = 0;
}
bool constantTimeEqual(const uint8_t* a, const uint8_t* b, size_t len) {
  uint8_t diff = 0;
  for (size_t i = 0; i < len; ++i) diff |= static_cast<uint8_t>(a[i] ^ b[i]);
  return diff == 0;
}

// ------------------------------------------------------------ SHA-256
namespace {
struct Sha256Ctx {
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  uint64_t total = 0;
  uint8_t block[64] = {0};
  size_t blockLen = 0;
};
const uint32_t kShaK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
    0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
    0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
void sha256Block(Sha256Ctx& c, const uint8_t* p) {
  uint32_t w[64];
  for (int i = 0; i < 16; ++i)
    w[i] = (static_cast<uint32_t>(p[4 * i]) << 24) |
           (static_cast<uint32_t>(p[4 * i + 1]) << 16) |
           (static_cast<uint32_t>(p[4 * i + 2]) << 8) | p[4 * i + 3];
  for (int i = 16; i < 64; ++i) {
    uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = c.h[0], b = c.h[1], cc = c.h[2], d = c.h[3], e = c.h[4],
           f = c.h[5], g = c.h[6], h = c.h[7];
  for (int i = 0; i < 64; ++i) {
    uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
    uint32_t ch = (e & f) ^ (~e & g);
    uint32_t t1 = h + s1 + ch + kShaK[i] + w[i];
    uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
    uint32_t maj = (a & b) ^ (a & cc) ^ (b & cc);
    uint32_t t2 = s0 + maj;
    h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
  }
  c.h[0] += a; c.h[1] += b; c.h[2] += cc; c.h[3] += d;
  c.h[4] += e; c.h[5] += f; c.h[6] += g; c.h[7] += h;
  secureClear(w, sizeof(w));
}
void sha256Update(Sha256Ctx& c, const uint8_t* data, size_t len) {
  c.total += len;
  while (len > 0) {
    size_t take = std::min(len, 64 - c.blockLen);
    std::memcpy(c.block + c.blockLen, data, take);
    c.blockLen += take;
    data += take;
    len -= take;
    if (c.blockLen == 64) {
      sha256Block(c, c.block);
      c.blockLen = 0;
    }
  }
}
void sha256Final(Sha256Ctx& c, uint8_t out[32]) {
  uint64_t bits = c.total * 8;
  uint8_t pad = 0x80;
  sha256Update(c, &pad, 1);
  uint8_t zero = 0;
  while (c.blockLen != 56) sha256Update(c, &zero, 1);
  uint8_t lenBuf[8];
  for (int i = 0; i < 8; ++i) lenBuf[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
  // Feed length without disturbing the bit count bookkeeping.
  for (int i = 0; i < 8; ++i) {
    c.block[c.blockLen++] = lenBuf[i];
    if (c.blockLen == 64) {
      sha256Block(c, c.block);
      c.blockLen = 0;
    }
  }
  for (int i = 0; i < 8; ++i) {
    out[4 * i] = static_cast<uint8_t>(c.h[i] >> 24);
    out[4 * i + 1] = static_cast<uint8_t>(c.h[i] >> 16);
    out[4 * i + 2] = static_cast<uint8_t>(c.h[i] >> 8);
    out[4 * i + 3] = static_cast<uint8_t>(c.h[i]);
  }
  secureClear(&c, sizeof(c));
}
}  // namespace

void sha256(const uint8_t* data, size_t len, uint8_t out[32]) {
  Sha256Ctx c;
  if (len) sha256Update(c, data, len);
  sha256Final(c, out);
}
void hmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* data,
                size_t dataLen, uint8_t out[32]) {
  uint8_t keyBlock[64] = {0};
  if (keyLen > 64) {
    sha256(key, keyLen, keyBlock);
  } else if (keyLen) {
    std::memcpy(keyBlock, key, keyLen);
  }
  uint8_t pad[64];
  for (int i = 0; i < 64; ++i) pad[i] = static_cast<uint8_t>(keyBlock[i] ^ 0x36);
  Sha256Ctx inner;
  sha256Update(inner, pad, 64);
  if (dataLen) sha256Update(inner, data, dataLen);
  uint8_t innerHash[32];
  sha256Final(inner, innerHash);
  for (int i = 0; i < 64; ++i) pad[i] = static_cast<uint8_t>(keyBlock[i] ^ 0x5c);
  Sha256Ctx outer;
  sha256Update(outer, pad, 64);
  sha256Update(outer, innerHash, 32);
  sha256Final(outer, out);
  secureClear(keyBlock, sizeof(keyBlock));
  secureClear(pad, sizeof(pad));
  secureClear(innerHash, sizeof(innerHash));
}
void pbkdf2Sha256(const uint8_t* password, size_t passwordLen,
                  const uint8_t* salt, size_t saltLen, int iterations,
                  uint8_t* out, size_t outLen) {
  uint32_t blockIndex = 1;
  size_t done = 0;
  std::vector<uint8_t> msg(salt, salt + saltLen);
  msg.resize(saltLen + 4);
  while (done < outLen) {
    msg[saltLen] = static_cast<uint8_t>(blockIndex >> 24);
    msg[saltLen + 1] = static_cast<uint8_t>(blockIndex >> 16);
    msg[saltLen + 2] = static_cast<uint8_t>(blockIndex >> 8);
    msg[saltLen + 3] = static_cast<uint8_t>(blockIndex);
    uint8_t u[32], t[32];
    hmacSha256(password, passwordLen, msg.data(), msg.size(), u);
    std::memcpy(t, u, 32);
    for (int i = 1; i < iterations; ++i) {
      hmacSha256(password, passwordLen, u, 32, u);
      for (int j = 0; j < 32; ++j) t[j] ^= u[j];
    }
    size_t take = std::min(outLen - done, static_cast<size_t>(32));
    std::memcpy(out + done, t, take);
    secureClear(u, sizeof(u));
    secureClear(t, sizeof(t));
    done += take;
    ++blockIndex;
  }
  if (!msg.empty()) secureClear(msg.data(), msg.size());
}

// ------------------------------------------------- settings credential
namespace {
std::string xmlUnescape(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size();) {
    if (s[i] == '&') {
      size_t semi = s.find(';', i);
      if (semi != std::string::npos && semi - i <= 10) {
        std::string ent = s.substr(i + 1, semi - i - 1);
        if (ent == "amp") { out += '&'; i = semi + 1; continue; }
        if (ent == "lt") { out += '<'; i = semi + 1; continue; }
        if (ent == "gt") { out += '>'; i = semi + 1; continue; }
        if (ent == "quot") { out += '"'; i = semi + 1; continue; }
        if (ent == "apos") { out += '\''; i = semi + 1; continue; }
        if (ent.size() > 1 && ent[0] == '#') {
          int code = std::atoi(ent.c_str() + 1);
          if (code > 0 && code < 128) {
            out += static_cast<char>(code);
            i = semi + 1;
            continue;
          }
        }
      }
    }
    out += s[i++];
  }
  return out;
}
std::string settingsPath() {
  const char* env = std::getenv("WINGMAN_REMOTE_SCREEN_SETTINGS");
  return (env && *env) ? env : kRemoteScreenSettingsPath;
}
bool readBoundedFile(const std::string& path, std::string& out) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  char buf[8192];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
    out.append(buf, n);
    if (out.size() > 256 * 1024) {
      std::fclose(f);
      secureClear(&out[0], out.size());
      out.clear();
      return false;
    }
  }
  std::fclose(f);
  return true;
}
}  // namespace

std::optional<std::string> parseStockSettingsValue(
    const std::string& content, const std::string& key) {
  // JUCE XML property-set shape: <VALUE name="key" val="value"/>
  std::string needle = "name=\"" + key + "\"";
  size_t pos = content.find(needle);
  if (pos != std::string::npos) {
    size_t tagEnd = content.find('>', pos);
    size_t valPos = content.find("val=\"", pos);
    if (valPos != std::string::npos &&
        (tagEnd == std::string::npos || valPos < tagEnd)) {
      size_t start = valPos + 5;
      size_t end = content.find('"', start);
      if (end != std::string::npos)
        return xmlUnescape(content.substr(start, end - start));
    }
    return std::nullopt;
  }
  // Plain key=value lines (last occurrence wins, like WingmanQOL's
  // own settings parser).
  std::optional<std::string> found;
  size_t lineStart = 0;
  while (lineStart < content.size()) {
    size_t lineEnd = content.find('\n', lineStart);
    if (lineEnd == std::string::npos) lineEnd = content.size();
    std::string line = content.substr(lineStart, lineEnd - lineStart);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    size_t eq = line.find('=');
    if (eq != std::string::npos && trim(line.substr(0, eq)) == key)
      found = trim(line.substr(eq + 1));
    lineStart = lineEnd + 1;
  }
  return found;
}

std::optional<std::string> readRemoteScreenPassword(
    std::string* errorClass) {
  std::string content;
  if (!readBoundedFile(settingsPath(), content)) {
    if (errorClass) *errorClass = "settings-source-missing";
    return std::nullopt;
  }
  auto value = parseStockSettingsValue(content, kRemoteScreenPasswordKey);
  if (!content.empty()) secureClear(&content[0], content.size());
  if (!value || value->empty()) {
    if (errorClass) *errorClass = "settings-key-missing-or-empty";
    return std::nullopt;
  }
  return value;
}

std::optional<bool> readRemoteScreenEnabled() {
  std::string content;
  if (!readBoundedFile(settingsPath(), content)) return std::nullopt;
  auto enabled = parseStockSettingsValue(content, "Enhancements.Enabled");
  auto remote = parseStockSettingsValue(content, "Enhancements.RemoteScreen");
  if (!content.empty()) secureClear(&content[0], content.size());
  if (!enabled && !remote) return std::nullopt;
  auto truthy = [](const std::optional<std::string>& v, bool dflt) {
    if (!v) return dflt;
    return *v == "1" || *v == "true" || *v == "True" || *v == "on";
  };
  return truthy(enabled, true) && truthy(remote, false);
}

// ------------------------------------------------------------- decoders
bool lz4BlockDecompress(const uint8_t* src, size_t srcLen, uint8_t* dst,
                        size_t dstCapacity) {
  size_t ip = 0, op = 0;
  while (ip < srcLen) {
    uint8_t token = src[ip++];
    size_t literalLen = token >> 4;
    if (literalLen == 15) {
      uint8_t extra;
      do {
        if (ip >= srcLen) return false;
        extra = src[ip++];
        literalLen += extra;
        if (literalLen > dstCapacity) return false;
      } while (extra == 255);
    }
    if (ip + literalLen > srcLen || op + literalLen > dstCapacity)
      return false;
    std::memcpy(dst + op, src + ip, literalLen);
    ip += literalLen;
    op += literalLen;
    if (ip >= srcLen) break;  // last sequence is literals only
    if (ip + 2 > srcLen) return false;
    size_t offset = readU16(src + ip);
    ip += 2;
    if (offset == 0 || offset > op) return false;
    size_t matchLen = token & 0x0f;
    if (matchLen == 15) {
      uint8_t extra;
      do {
        if (ip >= srcLen) return false;
        extra = src[ip++];
        matchLen += extra;
        if (matchLen > dstCapacity) return false;
      } while (extra == 255);
    }
    matchLen += 4;
    if (op + matchLen > dstCapacity) return false;
    for (size_t i = 0; i < matchLen; ++i) {
      dst[op] = dst[op - offset];
      ++op;
    }
  }
  return op == dstCapacity;
}

namespace {
struct ZstdApi {
  using DecompressFn = size_t (*)(void*, size_t, const void*, size_t);
  using IsErrorFn = unsigned (*)(size_t);
  DecompressFn decompress = nullptr;
  IsErrorFn isError = nullptr;
  bool tried = false;
};
ZstdApi& zstdApi() {
  static ZstdApi api;
  if (!api.tried) {
    api.tried = true;
    for (const char* name : {"libzstd.so.1", "libzstd.so"}) {
      void* handle = ::dlopen(name, RTLD_NOW | RTLD_LOCAL);
      if (!handle) continue;
      api.decompress = reinterpret_cast<ZstdApi::DecompressFn>(
          ::dlsym(handle, "ZSTD_decompress"));
      api.isError = reinterpret_cast<ZstdApi::IsErrorFn>(
          ::dlsym(handle, "ZSTD_isError"));
      if (api.decompress && api.isError) break;
      api.decompress = nullptr;
      api.isError = nullptr;
    }
  }
  return api;
}
}  // namespace
bool zstdDecoderAvailable() { return zstdApi().decompress != nullptr; }
bool zstdDecompress(const uint8_t* src, size_t srcLen, uint8_t* dst,
                    size_t dstCapacity) {
  ZstdApi& api = zstdApi();
  if (!api.decompress) return false;
  size_t rc = api.decompress(dst, dstCapacity, src, srcLen);
  return !api.isError(rc) && rc == dstCapacity;
}
bool zstdDecompressBounded(const uint8_t* src, size_t srcLen,
                           size_t maxOutput, std::vector<uint8_t>* out) {
  ZstdApi& api = zstdApi();
  if (!api.decompress || !out || maxOutput == 0) return false;
  out->assign(maxOutput, 0);
  size_t rc = api.decompress(out->data(), maxOutput, src, srcLen);
  if (api.isError(rc) || rc > maxOutput) { out->clear(); return false; }
  out->resize(rc);
  return true;
}

// ------------------------------------------------------ JPEG decoder
namespace {
struct JpegHuffman {
  uint8_t counts[16] = {0};
  uint8_t symbols[256] = {0};
  int total = 0;
  bool present = false;
};
struct JpegComponent {
  int id = 0, h = 1, v = 1, quant = 0, dcTable = 0, acTable = 0;
  int dcPred = 0;
  int width = 0, height = 0;
  int planeWidth = 0, planeHeight = 0;
  std::vector<uint8_t> plane;
};
struct JpegBitReader {
  const uint8_t* data;
  size_t len;
  size_t pos = 0;
  uint32_t acc = 0;
  int bits = 0;
  bool ok = true;
  int nextByte() {
    if (pos >= len) { ok = false; return 0xff; }
    uint8_t b = data[pos++];
    if (b == 0xff) {
      if (pos < len && data[pos] == 0x00) ++pos;
      else if (pos < len && data[pos] >= 0xd0 && data[pos] <= 0xd7) {
        // Restart marker inside entropy data is handled by caller
        // resetting the reader; treat unexpected marker as padding.
        ok = false;
      }
    }
    return b;
  }
  int bit() {
    if (bits == 0) {
      acc = static_cast<uint32_t>(nextByte());
      bits = 8;
    }
    int v = static_cast<int>((acc >> 7) & 1);
    acc <<= 1;
    --bits;
    return v;
  }
  int receive(int n) {
    int v = 0;
    for (int i = 0; i < n; ++i) v = (v << 1) | bit();
    return v;
  }
  void align() { bits = 0; acc = 0; }
};
int jpegExtend(int v, int n) {
  if (n == 0) return 0;
  return v < (1 << (n - 1)) ? v - ((1 << n) - 1) : v;
}
int jpegDecodeSymbol(JpegBitReader& br, const JpegHuffman& table) {
  int code = 0, first = 0, index = 0;
  for (int len = 1; len <= 16; ++len) {
    code = (code << 1) | br.bit();
    int count = table.counts[len - 1];
    if (code - first < count) return table.symbols[index + code - first];
    index += count;
    first = (first + count) << 1;
  }
  br.ok = false;
  return 0;
}
const int kJpegZigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
void jpegIdctBlock(const int coeff[64], uint8_t out[64]) {
  // Direct float IDCT: tiles are at most full-screen, and clarity
  // plus bounds matter more here than squeezing the last cycle.
  static const double kPi = 3.14159265358979323846;
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      double sum = 0;
      for (int v = 0; v < 8; ++v) {
        double cv = v == 0 ? 0.7071067811865476 : 1.0;
        double cosY = std::cos((2 * y + 1) * v * kPi / 16.0);
        for (int u = 0; u < 8; ++u) {
          double cu = u == 0 ? 0.7071067811865476 : 1.0;
          sum += cu * cv * coeff[v * 8 + u] *
                 std::cos((2 * x + 1) * u * kPi / 16.0) * cosY;
        }
      }
      int value = static_cast<int>(std::lround(sum / 4.0 + 128.0));
      out[y * 8 + x] = static_cast<uint8_t>(
          std::max(0, std::min(255, value)));
    }
  }
}
}  // namespace

bool jpegDecodeToBgra(const uint8_t* src, size_t srcLen, uint16_t width,
                      uint16_t height, std::vector<uint8_t>* out) {
  if (!src || !out || width == 0 || height == 0 || srcLen < 4 ||
      src[0] != 0xff || src[1] != 0xd8)
    return false;
  uint16_t quant[4][64] = {};
  bool quantPresent[4] = {};
  JpegHuffman dcTables[4], acTables[4];
  std::vector<JpegComponent> comps;
  int restartInterval = 0;
  size_t pos = 2;
  auto readMarker = [&](uint8_t& marker) -> bool {
    while (pos < srcLen && src[pos] != 0xff) ++pos;
    while (pos < srcLen && src[pos] == 0xff) ++pos;
    if (pos >= srcLen) return false;
    marker = src[pos++];
    return marker != 0x00;
  };
  while (pos < srcLen) {
    uint8_t marker = 0;
    if (!readMarker(marker)) return false;
    if (marker == 0xd9) break;
    if (marker >= 0xd0 && marker <= 0xd8) continue;
    if (pos + 2 > srcLen) return false;
    size_t segLen = (static_cast<size_t>(src[pos]) << 8) | src[pos + 1];
    if (segLen < 2 || pos + segLen > srcLen) return false;
    const uint8_t* seg = src + pos + 2;
    size_t segBytes = segLen - 2;
    if (marker == 0xdb) {  // DQT
      size_t p = 0;
      while (p < segBytes) {
        int precision = seg[p] >> 4;
        int id = seg[p] & 0x0f;
        ++p;
        if (id > 3 || precision > 1) return false;
        size_t bytes = precision ? 128 : 64;
        if (p + bytes > segBytes) return false;
        for (int i = 0; i < 64; ++i) {
          quant[id][kJpegZigzag[i]] = precision
              ? static_cast<uint16_t>((seg[p + 2 * i] << 8) |
                                      seg[p + 2 * i + 1])
              : seg[p + i];
        }
        quantPresent[id] = true;
        p += bytes;
      }
    } else if (marker == 0xc4) {  // DHT
      size_t p = 0;
      while (p < segBytes) {
        int cls = seg[p] >> 4;
        int id = seg[p] & 0x0f;
        ++p;
        if (cls > 1 || id > 3 || p + 16 > segBytes) return false;
        JpegHuffman& table = cls ? acTables[id] : dcTables[id];
        table = JpegHuffman{};
        table.total = 0;
        for (int i = 0; i < 16; ++i) {
          table.counts[i] = seg[p + i];
          table.total += table.counts[i];
        }
        p += 16;
        if (table.total > 256 || p + table.total > segBytes) return false;
        std::memcpy(table.symbols, seg + p, table.total);
        table.present = true;
        p += table.total;
      }
    } else if (marker == 0xc0 || marker == 0xc1) {  // SOF0/SOF1
      if (segBytes < 6 || seg[0] != 8) return false;
      int h = (seg[1] << 8) | seg[2];
      int w = (seg[3] << 8) | seg[4];
      int count = seg[5];
      if (w != width || h != height || (count != 1 && count != 3) ||
          segBytes < 6 + static_cast<size_t>(count) * 3)
        return false;
      comps.clear();
      int maxH = 1, maxV = 1;
      for (int i = 0; i < count; ++i) {
        JpegComponent c;
        c.id = seg[6 + i * 3];
        c.h = seg[7 + i * 3] >> 4;
        c.v = seg[7 + i * 3] & 0x0f;
        c.quant = seg[8 + i * 3];
        if (c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4 || c.quant > 3)
          return false;
        maxH = std::max(maxH, c.h);
        maxV = std::max(maxV, c.v);
        comps.push_back(c);
      }
      for (auto& c : comps) {
        c.width = (width * c.h + maxH - 1) / maxH;
        c.height = (height * c.v + maxV - 1) / maxV;
        c.planeWidth = ((width + maxH * 8 - 1) / (maxH * 8)) * c.h * 8;
        c.planeHeight = ((height + maxV * 8 - 1) / (maxV * 8)) * c.v * 8;
        c.plane.assign(static_cast<size_t>(c.planeWidth) * c.planeHeight,
                       128);
      }
      // Stash maxima in restartInterval-adjacent locals via statics
      // is avoided; recompute in SOS from component factors.
      (void)maxH; (void)maxV;
    } else if (marker == 0xdd) {  // DRI
      if (segBytes != 2) return false;
      restartInterval = (seg[0] << 8) | seg[1];
    } else if (marker == 0xda) {  // SOS
      if (comps.empty() || segBytes < 1) return false;
      int count = seg[0];
      if (count != static_cast<int>(comps.size()) ||
          segBytes < 1 + static_cast<size_t>(count) * 2 + 3)
        return false;
      for (int i = 0; i < count; ++i) {
        int id = seg[1 + i * 2];
        auto it = std::find_if(comps.begin(), comps.end(),
                               [&](const JpegComponent& c) {
                                 return c.id == id;
                               });
        if (it == comps.end()) return false;
        it->dcTable = seg[2 + i * 2] >> 4;
        it->acTable = seg[2 + i * 2] & 0x0f;
        if (it->dcTable > 3 || it->acTable > 3 ||
            !dcTables[it->dcTable].present ||
            !acTables[it->acTable].present ||
            !quantPresent[it->quant])
          return false;
      }
      int maxH = 1, maxV = 1;
      for (const auto& c : comps) {
        maxH = std::max(maxH, c.h);
        maxV = std::max(maxV, c.v);
      }
      int mcusX = (width + maxH * 8 - 1) / (maxH * 8);
      int mcusY = (height + maxV * 8 - 1) / (maxV * 8);
      JpegBitReader br{src + pos + segLen, srcLen - pos - segLen};
      int restartCountdown = restartInterval;
      int restartIndex = 0;
      for (int my = 0; my < mcusY; ++my) {
        for (int mx = 0; mx < mcusX; ++mx) {
          if (restartInterval > 0 && restartCountdown == 0) {
            br.align();
            // Skip stuffed bytes / padding to the restart marker.
            size_t scanPos = pos + segLen + br.pos;
            while (scanPos + 1 < srcLen &&
                   !(src[scanPos] == 0xff &&
                     src[scanPos + 1] ==
                         static_cast<uint8_t>(0xd0 + restartIndex)))
              ++scanPos;
            if (scanPos + 1 >= srcLen) return false;
            br.pos = scanPos - (pos + segLen) + 2;
            restartIndex = (restartIndex + 1) & 7;
            restartCountdown = restartInterval;
            for (auto& c : comps) c.dcPred = 0;
          }
          for (auto& c : comps) {
            for (int by = 0; by < c.v; ++by) {
              for (int bx = 0; bx < c.h; ++bx) {
                int coeff[64] = {0};
                int t = jpegDecodeSymbol(br, dcTables[c.dcTable]);
                if (!br.ok || t > 15) return false;
                c.dcPred += jpegExtend(br.receive(t), t);
                coeff[0] = c.dcPred * quant[c.quant][0];
                int k = 1;
                while (k < 64) {
                  int rs = jpegDecodeSymbol(br, acTables[c.acTable]);
                  if (!br.ok) return false;
                  int run = rs >> 4;
                  int size = rs & 0x0f;
                  if (size == 0) {
                    if (run != 15) break;
                    k += 16;
                  } else {
                    k += run;
                    if (k >= 64 || size > 15) return false;
                    int value = jpegExtend(br.receive(size), size);
                    coeff[kJpegZigzag[k]] =
                        value * quant[c.quant][kJpegZigzag[k]];
                    ++k;
                  }
                }
                uint8_t block[64];
                jpegIdctBlock(coeff, block);
                int planeW = c.planeWidth;
                int blockX = (mx * c.h + bx) * 8;
                int blockY = (my * c.v + by) * 8;
                for (int yy = 0; yy < 8; ++yy)
                  std::memcpy(c.plane.data() +
                                  (blockY + yy) * planeW + blockX,
                              block + yy * 8, 8);
              }
            }
          }
          if (!br.ok) return false;
          if (restartInterval > 0) --restartCountdown;
        }
      }
      out->assign(static_cast<size_t>(width) * height * 4, 255);
      for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
          auto sample = [&](const JpegComponent& c) {
            int sx = std::min(c.width - 1, x * c.width / width);
            int sy = std::min(c.height - 1, y * c.height / height);
            int planeW = c.planeWidth;
            return static_cast<double>(c.plane[sy * planeW + sx]);
          };
          double r, g, b;
          if (comps.size() == 1) {
            r = g = b = sample(comps[0]);
          } else {
            double yy = sample(comps[0]);
            double cb = sample(comps[1]) - 128.0;
            double cr = sample(comps[2]) - 128.0;
            r = yy + 1.402 * cr;
            g = yy - 0.344136 * cb - 0.714136 * cr;
            b = yy + 1.772 * cb;
          }
          size_t o = (static_cast<size_t>(y) * width + x) * 4;
          (*out)[o] = static_cast<uint8_t>(
              std::max(0.0, std::min(255.0, static_cast<double>(std::lround(b)))));
          (*out)[o + 1] = static_cast<uint8_t>(
              std::max(0.0, std::min(255.0, static_cast<double>(std::lround(g)))));
          (*out)[o + 2] = static_cast<uint8_t>(
              std::max(0.0, std::min(255.0, static_cast<double>(std::lround(r)))));
          (*out)[o + 3] = 255;
        }
      }
      return true;
    }
    pos += segLen;
  }
  return false;
}

// ------------------------------------------------------------ framebuffer
bool parseMirrorGeometry(const uint8_t* payload, size_t len,
                         uint16_t* width, uint16_t* height,
                         uint8_t* bytesPerPixel,
                         uint8_t* pixelFormatCode) {
  if (!payload || len < 4 || !width || !height || !bytesPerPixel ||
      !pixelFormatCode)
    return false;
  uint16_t w = readU16(payload);
  uint16_t h = readU16(payload + 2);
  if (w == 0 || h == 0 || w > 1024 || h > 1024 ||
      static_cast<size_t>(w) * h * 4 > 4 * 1024 * 1024)
    return false;
  uint8_t code = len >= 5 ? payload[4] : 0x20;
  uint8_t bpp = 4;
  if (code == 0x10) bpp = 2;
  else if (code == 0x18) bpp = 3;
  else if (code == 0x20) bpp = 4;
  else return false;
  *width = w; *height = h; *bytesPerPixel = bpp;
  *pixelFormatCode = code;
  return true;
}
namespace {
bool convertPixelsToBgra(const uint8_t* src, size_t pixels, uint8_t bpp,
                         std::vector<uint8_t>* out) {
  if (!src || !out || (bpp != 2 && bpp != 3 && bpp != 4)) return false;
  out->assign(pixels * 4, 255);
  for (size_t i = 0; i < pixels; ++i) {
    const uint8_t* px = src + i * bpp;
    uint8_t* dst = out->data() + i * 4;
    if (bpp == 4) {
      std::memcpy(dst, px, 4);
    } else if (bpp == 3) {  // RGB888 -> BGRA
      dst[0] = px[2]; dst[1] = px[1]; dst[2] = px[0]; dst[3] = 255;
    } else {  // RGB565 little-endian -> BGRA
      uint16_t v = readU16(px);
      uint8_t r5 = (v >> 11) & 31, g6 = (v >> 5) & 63, b5 = v & 31;
      dst[0] = static_cast<uint8_t>((b5 << 3) | (b5 >> 2));
      dst[1] = static_cast<uint8_t>((g6 << 2) | (g6 >> 4));
      dst[2] = static_cast<uint8_t>((r5 << 3) | (r5 >> 2));
      dst[3] = 255;
    }
  }
  return true;
}
}  // namespace

bool applyMirrorFramePayload(const uint8_t* payload, size_t len,
                             MirrorFrame& frame,
                             std::vector<MirrorTile>* appliedTiles,
                             std::string* errorClass,
                             MirrorTileDiagnostic* diagnostic) {
  auto fail = [&](const std::string& cls) {
    if (errorClass) *errorClass = cls;
    return false;
  };
  if (frame.width == 0 || frame.height == 0) return fail("no-geometry");
  if (len < 7) return fail("frame-too-short");
  uint32_t seq = readU32(payload);
  uint16_t tileCount = readU16(payload + 5);
  if (tileCount > 4096) return fail("tile-count-unbounded");
  uint8_t bpp = frame.bytesPerPixel;
  if (bpp != 2 && bpp != 3 && bpp != 4) bpp = 4;
  std::vector<uint8_t> next = frame.bgra;
  if (next.size() != static_cast<size_t>(frame.width) * frame.height * 4)
    next.assign(static_cast<size_t>(frame.width) * frame.height * 4, 0);
  std::vector<MirrorTile> decoded;
  size_t pos = 7;
  for (uint16_t t = 0; t < tileCount; ++t) {
    if (pos + 14 > len) return fail("tile-header-truncated");
    uint16_t x = readU16(payload + pos);
    uint16_t y = readU16(payload + pos + 2);
    uint16_t w = readU16(payload + pos + 4);
    uint16_t h = readU16(payload + pos + 6);
    uint8_t kind = payload[pos + 8];
    uint8_t flags = payload[pos + 9];
    uint32_t declaredLen = readU32(payload + pos + 10);
    pos += 14;
    size_t tileLen = declaredLen == 0xffffffffu
        ? (pos <= len ? len - pos : 0)
        : declaredLen;
    if (diagnostic) {
      diagnostic->kind = kind; diagnostic->flags = flags;
      diagnostic->x = x; diagnostic->y = y;
      diagnostic->w = w; diagnostic->h = h;
      diagnostic->length = static_cast<uint32_t>(
          std::min<size_t>(tileLen, 0xffffffffu));
    }
    auto tileFail = [&](const std::string& cls) {
      return fail(cls + "-kind-" + std::to_string(kind) +
                  "-flags-" + std::to_string(flags) +
                  "-length-" + std::to_string(tileLen) +
                  "-rect-" + std::to_string(x) + "," +
                  std::to_string(y) + "," + std::to_string(w) + "x" +
                  std::to_string(h));
    };
    if (w == 0 || h == 0 || x + w > frame.width || y + h > frame.height)
      return tileFail("tile-out-of-bounds");
    if (pos + tileLen > len) return tileFail("tile-data-truncated");
    const uint8_t* data = payload + pos;
    size_t pixels = static_cast<size_t>(w) * h;
    size_t rawLen = pixels * bpp;
    MirrorTile tile;
    tile.x = x; tile.y = y; tile.w = w; tile.h = h;
    if (kind == 0) {  // raw pixels in geometry format
      if (tileLen != rawLen) return tileFail("tile-raw-length-mismatch");
      if (!convertPixelsToBgra(data, pixels, bpp, &tile.bgra))
        return tileFail("tile-raw-convert-failed");
    } else if (kind == 1) {  // LZ4 block
      std::vector<uint8_t> raw(rawLen, 0);
      if (!lz4BlockDecompress(data, tileLen, raw.data(), rawLen))
        return tileFail("lz4-decode-failed");
      if (!convertPixelsToBgra(raw.data(), pixels, bpp, &tile.bgra))
        return tileFail("tile-lz4-convert-failed");
    } else if (kind == 2) {  // JPEG, optionally zstd-wrapped; or raw
      std::vector<uint8_t> inner;
      const uint8_t* innerData = data;
      size_t innerLen = tileLen;
      bool zstdMagic = tileLen >= 4 && data[0] == 0x28 && data[1] == 0xb5 &&
                       data[2] == 0x2f && data[3] == 0xfd;
      if (zstdMagic) {
        if (!zstdDecoderAvailable())
          return tileFail("zstd-decoder-unavailable");
        size_t cap = std::max<size_t>(rawLen, 1024 * 1024);
        cap = std::min<size_t>(cap, 4 * 1024 * 1024);
        if (!zstdDecompressBounded(data, tileLen, cap, &inner))
          return tileFail("zstd-decode-failed");
        innerData = inner.data();
        innerLen = inner.size();
      }
      bool jpegMagic = innerLen >= 2 && innerData[0] == 0xff &&
                       innerData[1] == 0xd8;
      if (jpegMagic) {
        if (!jpegDecodeToBgra(innerData, innerLen, w, h, &tile.bgra))
          return tileFail("jpeg-decode-failed");
      } else if (innerLen == rawLen) {
        if (!convertPixelsToBgra(innerData, pixels, bpp, &tile.bgra))
          return tileFail("tile-kind2-raw-convert-failed");
      } else if (innerLen == pixels * 4 && bpp != 4) {
        tile.bgra.assign(innerData, innerData + innerLen);
      } else {
        return tileFail("tile-kind2-payload-unknown");
      }
    } else if (kind == 3) {  // solid colour, one pixel repeated
      if (tileLen != bpp) return tileFail("tile-solid-length-mismatch");
      std::vector<uint8_t> one;
      if (!convertPixelsToBgra(data, 1, bpp, &one))
        return tileFail("tile-solid-convert-failed");
      tile.bgra.assign(pixels * 4, 255);
      for (size_t i = 0; i < pixels; ++i)
        std::memcpy(tile.bgra.data() + i * 4, one.data(), 4);
    } else if (kind == 4) {  // raw 32-bit pixels
      if (bpp != 4) return tileFail("tile-raw32-requires-32bit-geometry");
      if (tileLen != pixels * 4)
        return tileFail("tile-raw32-length-mismatch");
      tile.bgra.assign(data, data + tileLen);
    } else {
      return tileFail("tile-format-unknown");
    }
    pos += tileLen;
    for (uint16_t row = 0; row < h; ++row) {
      size_t dstOff =
          (static_cast<size_t>(y + row) * frame.width + x) * 4;
      std::memcpy(next.data() + dstOff,
                  tile.bgra.data() + static_cast<size_t>(row) * w * 4,
                  static_cast<size_t>(w) * 4);
    }
    decoded.push_back(std::move(tile));
  }
  if (pos != len) return fail("frame-trailing-bytes");
  frame.bgra = std::move(next);
  frame.seq = seq;
  frame.hasFrame = true;
  if (appliedTiles)
    for (auto& tile : decoded) appliedTiles->push_back(std::move(tile));
  return true;
}

// ------------------------------------------------------------- login
bool parseRemoteScreenGreeting(const uint8_t* payload, size_t len,
                               uint8_t serverNonce[16]) {
  if (len < 24) return false;
  if (std::memcmp(payload, "RSCR", 4) != 0) return false;
  std::memcpy(serverNonce, payload + 8, 16);
  return true;
}
std::vector<uint8_t> buildRemoteScreenLogin(const std::string& password,
                                            const uint8_t serverNonce[16],
                                            const uint8_t clientNonce[16],
                                            RemoteScreenLogin& login) {
  static const char* kSalt = "remote-screen/v1";
  pbkdf2Sha256(reinterpret_cast<const uint8_t*>(password.data()),
               password.size(), reinterpret_cast<const uint8_t*>(kSalt),
               std::strlen(kSalt), 10000, login.key, 32);
  login.hasKey = true;
  std::vector<uint8_t> proofMsg;
  const char* label = "RSCR-client";
  proofMsg.insert(proofMsg.end(), label, label + std::strlen(label));
  proofMsg.insert(proofMsg.end(), serverNonce, serverNonce + 16);
  proofMsg.insert(proofMsg.end(), clientNonce, clientNonce + 16);
  uint8_t proof[32];
  hmacSha256(login.key, 32, proofMsg.data(), proofMsg.size(), proof);
  std::vector<uint8_t> payload;
  payload.insert(payload.end(), clientNonce, clientNonce + 16);
  payload.insert(payload.end(), proof, proof + 32);
  payload.push_back(0x1f);
  payload.push_back(0x01);
  secureClear(proof, sizeof(proof));
  return payload;
}
bool verifyRemoteScreenServerProof(const uint8_t* payload, size_t len,
                                   const uint8_t serverNonce[16],
                                   const uint8_t clientNonce[16],
                                   const RemoteScreenLogin& login) {
  if (!login.hasKey || len < 33 || payload[0] != 0x01) return false;
  std::vector<uint8_t> proofMsg;
  const char* label = "RSCR-server";
  proofMsg.insert(proofMsg.end(), label, label + std::strlen(label));
  proofMsg.insert(proofMsg.end(), serverNonce, serverNonce + 16);
  proofMsg.insert(proofMsg.end(), clientNonce, clientNonce + 16);
  uint8_t expected[32];
  hmacSha256(login.key, 32, proofMsg.data(), proofMsg.size(), expected);
  bool ok = constantTimeEqual(expected, payload + 1, 32);
  secureClear(expected, sizeof(expected));
  return ok;
}

// ------------------------------------------------------------- manager
namespace {
constexpr int64_t kViewerLeaseMs = 4000;
constexpr size_t kMaxMessageBytes = 4 * 1024 * 1024;
// Relay retention bounds (0.3.14 latest-frame-wins). Before this,
// pending tiles were append-only and never cleared on relay, so
// every 100 ms poll re-sent every tile since the last 2 MiB reset:
// during continuous K1 movement each batch grew until the browser
// spent seconds redrawing stale tiles, and main/inspector drifted
// out of step. Now a poll receives only coalesced tiles newer than
// its own generation, retention is bounded three ways, and a
// viewer that lags past the bound gets one latest full frame.
constexpr uint64_t kRetainedGenerations = 90;
constexpr size_t kMaxPendingTiles = 1024;
// Retained tile bytes never exceed one full frame: past that a
// full frame is smaller and always current.
constexpr size_t kMinPendingTileBytes = 64 * 1024;
// No upstream message at all (frames or pong replies to the 2 s
// ping) for this long while nominally live means the stream has
// silently stopped (e.g. unit shutdown without a TCP close):
// status then reports "stale", never "live". A static screen with
// a healthy connection still answers pings, so frame age alone
// never marks the mirror stale.
constexpr int64_t kStreamSilenceStaleMs = 15000;

bool sendAllFd(int fd, const uint8_t* data, size_t len) {
  size_t sent = 0;
  while (sent < len) {
    ssize_t n = ::send(fd, data + sent, len - sent, MSG_NOSIGNAL);
    if (n <= 0) return false;
    sent += static_cast<size_t>(n);
  }
  return true;
}
bool sendMessage(int fd, uint8_t type, const uint8_t* payload, size_t len) {
  uint8_t header[5] = {type, static_cast<uint8_t>(len & 0xff),
                       static_cast<uint8_t>((len >> 8) & 0xff),
                       static_cast<uint8_t>((len >> 16) & 0xff),
                       static_cast<uint8_t>((len >> 24) & 0xff)};
  return sendAllFd(fd, header, 5) &&
         (len == 0 || sendAllFd(fd, payload, len));
}
// Read exactly len bytes, waking every 250 ms so the caller can
// notice viewer leases expiring. Returns 1 ok, 0 closed/error,
// -1 should-stop (no fresh viewer or manager stopping).
int readExact(int fd, uint8_t* dst, size_t len,
              const std::function<bool()>& shouldContinue) {
  size_t got = 0;
  while (got < len) {
    if (!shouldContinue()) return -1;
    pollfd p{fd, POLLIN, 0};
    int rc = ::poll(&p, 1, 250);
    if (rc < 0) return 0;
    if (rc == 0) continue;
    ssize_t n = ::recv(fd, dst + got, len - got, 0);
    if (n <= 0) return 0;
    got += static_cast<size_t>(n);
  }
  return 1;
}
}  // namespace

void MirrorManager::setStatus(const std::string& state,
                              const std::string& detail) {
  std::lock_guard<std::mutex> lock(mutex_);
  state_ = state;
  detail_ = detail;
}
bool MirrorManager::anyViewerFreshLocked() const {
  int64_t now = nowMs();
  for (const auto& [id, last] : viewers_)
    if (now - last <= kViewerLeaseMs) return true;
  return false;
}
void MirrorManager::touchViewer(const std::string& viewerId) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    viewers_[viewerId.empty() ? "default" : viewerId] = nowMs();
    // Prune long-dead leases so the map stays bounded.
    int64_t now = nowMs();
    for (auto it = viewers_.begin(); it != viewers_.end();) {
      if (now - it->second > 60000) it = viewers_.erase(it);
      else ++it;
    }
  }
  if (!running_.exchange(true)) {
    if (thread_.joinable()) thread_.join();
    thread_ = std::thread([this] { runLoop(); });
  }
}
void MirrorManager::stop() {
  running_ = false;
  if (thread_.joinable()) thread_.join();
  std::lock_guard<std::mutex> lock(mutex_);
  if (frame_.hasFrame || upstreamConnected_)
    noteStreamEndedLocked("idle", "mirror stopped; upstream disconnected");
}
Json MirrorManager::statusJson() {
  std::lock_guard<std::mutex> lock(mutex_);
  int64_t now = nowMs();
  int64_t frameAgeMs = lastFrameAtMs_ ? now - lastFrameAtMs_ : -1;
  int64_t messageAgeMs = lastMessageAtMs_ ? now - lastMessageAtMs_ : -1;
  // Honest live/stale derivation (0.3.14): live only while the
  // upstream connection is up, a frame from this connection
  // exists, and the stream has not gone silent. Anything else is
  // stale/idle/disconnected so the companion overlay triggers and
  // the last frame is never presented as current. Frame age alone
  // does not stale a static screen (see kStreamSilenceStaleMs).
  bool silent = state_ == "live" && messageAgeMs > kStreamSilenceStaleMs;
  bool live = state_ == "live" && upstreamConnected_ && frame_.hasFrame &&
              !silent;
  std::string effectiveState = silent ? "stale" : state_;
  if (effectiveState == "live" && !live) effectiveState = "idle";
  bool stale = !live && (frameAgeMs >= 0 || streamEndedAtMs_ != 0 ||
                         effectiveState != "idle");
  size_t pendingBytes = 0;
  for (const auto& p : pendingTiles_) pendingBytes += p.tile.bgra.size();
  int freshViewers = 0;
  for (const auto& [id, last] : viewers_)
    if (now - last <= kViewerLeaseMs) ++freshViewers;
  Json out = Json::makeObject();
  out.set("ok", Json::makeBool(true));
  out.set("state", Json::makeString(effectiveState));
  out.set("detail", Json::makeString(
                        silent ? detail_ +
                                     "; no upstream message for " +
                                     std::to_string(messageAgeMs) +
                                     " ms, stream treated as stopped"
                               : detail_));
  out.set("live", Json::makeBool(live));
  out.set("stale", Json::makeBool(stale));
  out.set("upstreamConnected", Json::makeBool(upstreamConnected_));
  out.set("viewers", Json::makeNumber(
                          static_cast<double>(viewers_.size())));
  out.set("viewersFresh", Json::makeNumber(freshViewers));
  out.set("width", Json::makeNumber(frame_.width));
  out.set("height", Json::makeNumber(frame_.height));
  out.set("seq", Json::makeNumber(frame_.seq));
  // hasFrame means "a frame from the current live stream exists";
  // it is cleared the moment the stream ends.
  out.set("hasFrame", Json::makeBool(frame_.hasFrame && upstreamConnected_));
  out.set("frameAgeMs", Json::makeNumber(static_cast<double>(frameAgeMs)));
  out.set("lastFrameAgeMs",
          Json::makeNumber(static_cast<double>(frameAgeMs)));
  out.set("messageAgeMs",
          Json::makeNumber(static_cast<double>(messageAgeMs)));
  out.set("timeSinceLastMessageMs",
          Json::makeNumber(static_cast<double>(messageAgeMs)));
  out.set("streamEndedAgeMs",
          Json::makeNumber(streamEndedAtMs_
                               ? static_cast<double>(now - streamEndedAtMs_)
                               : -1));
  out.set("pendingTiles",
          Json::makeNumber(static_cast<double>(pendingTiles_.size())));
  out.set("pendingTileBytes",
          Json::makeNumber(static_cast<double>(pendingBytes)));
  out.set("tilesCoalesced",
          Json::makeNumber(static_cast<double>(diagnostics_.tilesCoalesced)));
  out.set("tilesDropped",
          Json::makeNumber(static_cast<double>(diagnostics_.tilesDropped)));
  out.set("fullFramesServed", Json::makeNumber(
                                  static_cast<double>(
                                      diagnostics_.fullFramesServed)));
  out.set("tileBatchesServed", Json::makeNumber(
                                   static_cast<double>(
                                       diagnostics_.tileBatchesServed)));
  out.set("relayPolicy", Json::makeString("latest-frame-wins"));
  out.set("framesReceived",
          Json::makeNumber(static_cast<double>(framesReceived_)));
  out.set("generation",
          Json::makeNumber(static_cast<double>(generation_)));
  out.set("lz4Decoder", Json::makeString("built-in"));
  out.set("zstdDecoder",
          Json::makeString(zstdDecoderAvailable() ? "libzstd"
                                                   : "unavailable"));
  out.set("autoLogin", Json::makeBool(true));
  out.set("loginAttempts", Json::makeNumber(static_cast<double>(diagnostics_.loginAttempts)));
  out.set("loginSuccesses", Json::makeNumber(static_cast<double>(diagnostics_.loginSuccesses)));
  out.set("disconnects", Json::makeNumber(static_cast<double>(diagnostics_.disconnects)));
  out.set("framesLastConnection", Json::makeNumber(static_cast<double>(diagnostics_.framesLastConnection)));
  out.set("unknownMessagesSkipped", Json::makeNumber(static_cast<double>(diagnostics_.unknownMessagesSkipped)));
  out.set("lastMessageType", Json::makeNumber(diagnostics_.lastMessageType));
  out.set("lastMessageLength", Json::makeNumber(diagnostics_.lastMessageLength));
  out.set("lastUnknownMessageType", Json::makeNumber(diagnostics_.lastUnknownMessageType));
  out.set("lastUnknownMessageLength", Json::makeNumber(diagnostics_.lastUnknownMessageLength));
  out.set("geometrySeenLastConnection", Json::makeBool(diagnostics_.geometrySeenLastConnection));
  out.set("bytesPerPixel", Json::makeNumber(frame_.bytesPerPixel));
  out.set("pixelFormatCode", Json::makeNumber(frame_.pixelFormatCode));
  out.set("lastTileKind", Json::makeNumber(diagnostics_.lastTile.kind));
  out.set("lastTileFlags", Json::makeNumber(diagnostics_.lastTile.flags));
  out.set("lastTileX", Json::makeNumber(diagnostics_.lastTile.x));
  out.set("lastTileY", Json::makeNumber(diagnostics_.lastTile.y));
  out.set("lastTileWidth", Json::makeNumber(diagnostics_.lastTile.w));
  out.set("lastTileHeight", Json::makeNumber(diagnostics_.lastTile.h));
  out.set("lastTileLength", Json::makeNumber(diagnostics_.lastTile.length));
  out.set("jpegDecoder", Json::makeString("built-in-baseline"));
  out.set("lastConnectionDurationMs", Json::makeNumber(static_cast<double>(diagnostics_.lastConnectionDurationMs)));
  out.set("lastStreamEndReason", Json::makeString(diagnostics_.lastStreamEndReason));
  out.set("reconnectDelayMs", Json::makeNumber(static_cast<double>(diagnostics_.reconnectDelayMs)));
  int64_t nextIn = nextAttemptAtMs_ > nowMs() ? nextAttemptAtMs_ - nowMs() : 0;
  out.set("nextAttemptInMs", Json::makeNumber(static_cast<double>(nextIn)));
  out.set("timeSinceLastFrameMs", Json::makeNumber(lastFrameAtMs_ ? static_cast<double>(nowMs() - lastFrameAtMs_) : -1));
  out.set("decoderState", Json::makeString(zstdDecoderAvailable() ? "raw+lz4+jpeg+solid+zstd-libzstd" : "raw+lz4+jpeg+solid+zstd-unavailable"));
  out.set("note", Json::makeString(
                      "view-only relay; password read from stock "
                      "settings in memory only, never stored or "
                      "logged; diagnostics carry counters and end "
                      "reason only"));
  return out;
}
void MirrorManager::noteStreamEndedLocked(const std::string& state,
                                          const std::string& detail) {
  upstreamConnected_ = false;
  frame_.hasFrame = false;
  pendingTiles_.clear();
  ++generation_;
  fullRequiredThrough_ = generation_;
  streamEndedAtMs_ = nowMs();
  state_ = state;
  detail_ = detail;
}
void MirrorManager::noteStreamEnded(const std::string& state,
                                    const std::string& detail) {
  std::lock_guard<std::mutex> lock(mutex_);
  noteStreamEndedLocked(state, detail);
}
void MirrorManager::setMirrorGeometry(uint16_t width, uint16_t height,
                                      uint8_t bytesPerPixel,
                                      uint8_t pixelFormatCode) {
  std::lock_guard<std::mutex> lock(mutex_);
  diagnostics_.geometrySeenLastConnection = true;
  lastMessageAtMs_ = nowMs();
  if (frame_.width != width || frame_.height != height ||
      frame_.bytesPerPixel != bytesPerPixel ||
      frame_.pixelFormatCode != pixelFormatCode) {
    frame_.width = width;
    frame_.height = height;
    frame_.bytesPerPixel = bytesPerPixel;
    frame_.pixelFormatCode = pixelFormatCode;
    frame_.bgra.assign(static_cast<size_t>(width) * height * 4, 0);
    frame_.hasFrame = false;
    pendingTiles_.clear();
    ++generation_;
    fullRequiredThrough_ = generation_;
  }
}
bool MirrorManager::ingestFramePayload(const uint8_t* payload, size_t len,
                                       std::string* errorClass) {
  // Decode/apply on a snapshot outside the relay mutex: a slow
  // LZ4/JPEG tile must not block companion polls or status.
  MirrorFrame snapshot;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot = frame_;
  }
  std::vector<MirrorTile> tiles;
  MirrorTileDiagnostic tileDiag;
  std::string applyError;
  bool applied = applyMirrorFramePayload(payload, len, snapshot, &tiles,
                                         &applyError, &tileDiag);
  std::lock_guard<std::mutex> lock(mutex_);
  if (tileDiag.kind >= 0) diagnostics_.lastTile = tileDiag;
  if (!applied) {
    if (errorClass) *errorClass = applyError;
    return false;
  }
  if (snapshot.width != frame_.width || snapshot.height != frame_.height ||
      snapshot.bytesPerPixel != frame_.bytesPerPixel ||
      snapshot.pixelFormatCode != frame_.pixelFormatCode) {
    if (errorClass) *errorClass = "geometry-changed-during-frame";
    return false;
  }
  frame_ = std::move(snapshot);
  ++framesReceived_;
  ++currentConnectionFrames_;
  diagnostics_.framesLastConnection = currentConnectionFrames_;
  lastFrameAtMs_ = nowMs();
  lastMessageAtMs_ = lastFrameAtMs_;
  ++generation_;
  // Latest-frame-wins coalescing: a newer tile for the same
  // rectangle replaces the pending older one, so continuous K1
  // movement keeps one current tile per region instead of a
  // replay backlog of every intermediate position.
  for (auto& tile : tiles) {
    for (auto it = pendingTiles_.begin(); it != pendingTiles_.end();) {
      const MirrorTile& old = it->tile;
      if (old.x == tile.x && old.y == tile.y && old.w == tile.w &&
          old.h == tile.h) {
        it = pendingTiles_.erase(it);
        ++diagnostics_.tilesCoalesced;
      } else {
        ++it;
      }
    }
    pendingTiles_.push_back(PendingTile{generation_, std::move(tile)});
  }
  // Generation-window bound: drop tiles too old to be worth
  // replaying; viewers that lagged past them take a full frame.
  if (generation_ > kRetainedGenerations) {
    uint64_t threshold = generation_ - kRetainedGenerations;
    size_t before = pendingTiles_.size();
    pendingTiles_.erase(
        std::remove_if(pendingTiles_.begin(), pendingTiles_.end(),
                       [threshold](const PendingTile& p) {
                         return p.generation <= threshold;
                       }),
        pendingTiles_.end());
    diagnostics_.tilesDropped += before - pendingTiles_.size();
    if (threshold > fullRequiredThrough_)
      fullRequiredThrough_ = threshold;
  }
  // Count/byte bounds: past one full frame of retained tiles, a
  // latest full frame is smaller and always current.
  size_t pendingBytes = 0;
  for (const auto& p : pendingTiles_) pendingBytes += p.tile.bgra.size();
  size_t fullBytes = static_cast<size_t>(frame_.width) * frame_.height * 4;
  size_t byteCap = std::max(fullBytes, kMinPendingTileBytes);
  if (pendingTiles_.size() > kMaxPendingTiles || pendingBytes > byteCap) {
    diagnostics_.tilesDropped += pendingTiles_.size();
    pendingTiles_.clear();
    fullRequiredThrough_ = generation_;
  }
  upstreamConnected_ = true;  // a frame arrived from upstream
  state_ = "live";
  detail_ = "live frames via automatic login";
  return true;
}
std::string MirrorManager::relayBatch(uint64_t since,
                                      uint64_t* generationOut) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (generationOut) *generationOut = generation_;
  if (!frame_.hasFrame || !upstreamConnected_ || since == generation_)
    return "";
  bool anyNewer = false;
  for (const auto& p : pendingTiles_)
    if (p.generation > since) { anyNewer = true; break; }
  bool full = since == 0 || since > generation_ ||
              since < fullRequiredThrough_ || !anyNewer;
  std::string out;
  if (full) {
    ++diagnostics_.fullFramesServed;
    out += "WQMF";
    appendU64(out, generation_);
    appendU16(out, frame_.width);
    appendU16(out, frame_.height);
    appendU32(out, frame_.seq);
    out.append(reinterpret_cast<const char*>(frame_.bgra.data()),
               frame_.bgra.size());
    return out;
  }
  ++diagnostics_.tileBatchesServed;
  out += "WQMT";
  appendU64(out, generation_);
  appendU16(out, frame_.width);
  appendU16(out, frame_.height);
  appendU32(out, frame_.seq);
  size_t count = 0;
  for (const auto& p : pendingTiles_)
    if (p.generation > since) ++count;
  appendU16(out, static_cast<uint16_t>(std::min<size_t>(count, 0xffff)));
  for (const auto& p : pendingTiles_) {
    if (p.generation <= since) continue;
    const MirrorTile& tile = p.tile;
    appendU16(out, tile.x);
    appendU16(out, tile.y);
    appendU16(out, tile.w);
    appendU16(out, tile.h);
    appendU32(out, static_cast<uint32_t>(tile.bgra.size()));
    out.append(reinterpret_cast<const char*>(tile.bgra.data()),
               tile.bgra.size());
  }
  return out;
}

void MirrorManager::runLoop() {
  auto shouldContinue = [this] {
    if (!running_) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    return anyViewerFreshLocked();
  };
  auto waitReconnect = [&](int64_t delayMs) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      diagnostics_.reconnectDelayMs = delayMs;
      nextAttemptAtMs_ = nowMs() + delayMs;
    }
    int64_t until = nowMs() + delayMs;
    while (shouldContinue() && nowMs() < until)
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    std::lock_guard<std::mutex> lock(mutex_);
    nextAttemptAtMs_ = 0;
  };
  auto recordFailureAndWait = [&](const std::string& state,
                                  const std::string& reason,
                                  const std::string& detail) {
    int64_t delay = backoff_.nextDelayMs(false);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      diagnostics_.lastStreamEndReason = reason;
      diagnostics_.reconnectDelayMs = delay;
      // Clear any live frame: a failed attempt must never leave a
      // stale screen reported or relayed as current.
      noteStreamEndedLocked(state, detail + "; retry in " +
                                       std::to_string(delay) + " ms");
    }
    if (logger_)
      logger_->warn("mirror attempt ended reason=" + reason +
                    " retryDelayMs=" + std::to_string(delay));
    waitReconnect(delay);
  };
  while (shouldContinue()) {
    // Fresh credential read on every (re)connect so a rotated
    // password is picked up without storing anything.
    auto enabled = readRemoteScreenEnabled();
    if (enabled && !*enabled) {
      recordFailureAndWait("remote-screen-off", "remote-screen-off",
          "Remote Screen is off in stock settings; turn it on in "
          "Dev Enhancements, mirror stays placeholder");
      continue;
    }
    std::string errorClass;
    auto password = readRemoteScreenPassword(&errorClass);
    if (!password) {
      recordFailureAndWait("credential-unavailable", errorClass,
          "stock settings credential unavailable (" + errorClass +
              "); mirror stays placeholder");
      continue;
    }
    const char* hostEnv = std::getenv("WINGMAN_MIRROR_HOST");
    const char* portEnv = std::getenv("WINGMAN_MIRROR_PORT");
    std::string host = (hostEnv && *hostEnv) ? hostEnv : "127.0.0.1";
    int port = portEnv ? std::atoi(portEnv) : 7447;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      ++diagnostics_.loginAttempts;
      diagnostics_.geometrySeenLastConnection = false;
      diagnostics_.framesLastConnection = 0;
    }
    int64_t attemptStartedMs = nowMs();
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    bool connected = false;
    if (fd >= 0) {
      sockaddr_in addr{};
      addr.sin_family = AF_INET;
      addr.sin_port = htons(static_cast<uint16_t>(port));
      ::inet_pton(AF_INET, host.c_str(), &addr.sin_addr);
      int flags = ::fcntl(fd, F_GETFL, 0);
      ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
      int rc = ::connect(fd, reinterpret_cast<sockaddr*>(&addr),
                         sizeof(addr));
      if (rc == 0) {
        connected = true;
      } else {
        pollfd p{fd, POLLOUT, 0};
        if (::poll(&p, 1, 1500) > 0) {
          int err = 0;
          socklen_t errLen = sizeof(err);
          ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &errLen);
          connected = err == 0;
        }
      }
      ::fcntl(fd, F_SETFL, flags);
      if (connected) {
        int one = 1;
        ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
      }
    }
    if (!connected) {
      if (fd >= 0) ::close(fd);
      secureClear(&(*password)[0], password->size());
      recordFailureAndWait("service-unreachable", "service-unreachable",
          "Remote Screen service unreachable; is Remote Screen on? "
          "mirror stays placeholder");
      continue;
    }
    setStatus("logging-in", "automatic login from stock settings");
    std::string failClass;
    bool loggedIn = false;
    {
      uint8_t header[5];
      int rc = readExact(fd, header, 5, shouldContinue);
      std::vector<uint8_t> payload;
      uint32_t len = rc == 1 ? readU32(header + 1) : 0;
      if (rc == 1) {
        std::lock_guard<std::mutex> lock(mutex_);
        diagnostics_.lastMessageType = header[0];
        diagnostics_.lastMessageLength = len;
      }
      if (rc == 1 && header[0] == 1 && len <= kMaxMessageBytes) {
        payload.resize(len);
        rc = readExact(fd, payload.data(), len, shouldContinue);
      } else {
        rc = 0;
      }
      uint8_t serverNonce[16] = {0}, clientNonce[16] = {0};
      if (rc == 1 &&
          parseRemoteScreenGreeting(payload.data(), payload.size(),
                                    serverNonce)) {
        std::random_device rd;
        for (int i = 0; i < 16; ++i)
          clientNonce[i] = static_cast<uint8_t>(rd());
        RemoteScreenLogin login;
        auto loginPayload =
            buildRemoteScreenLogin(*password, serverNonce, clientNonce,
                                   login);
        secureClear(&(*password)[0], password->size());
        password.reset();
        bool sent = sendMessage(fd, 2, loginPayload.data(),
                                loginPayload.size());
        secureClear(loginPayload.data(), loginPayload.size());
        if (sent) {
          rc = readExact(fd, header, 5, shouldContinue);
          len = rc == 1 ? readU32(header + 1) : 0;
          if (rc == 1) {
            std::lock_guard<std::mutex> lock(mutex_);
            diagnostics_.lastMessageType = header[0];
            diagnostics_.lastMessageLength = len;
          }
          if (rc == 1 && header[0] == 3 && len <= kMaxMessageBytes) {
            payload.assign(len, 0);
            rc = readExact(fd, payload.data(), len, shouldContinue);
            loggedIn = rc == 1 &&
                       verifyRemoteScreenServerProof(
                           payload.data(), payload.size(), serverNonce,
                           clientNonce, login);
            if (!loggedIn) failClass = "login-rejected";
          } else {
            failClass = "login-response-malformed";
          }
        } else {
          failClass = "login-send-failed";
        }
        login.clear();
      } else {
        failClass = "greeting-malformed";
      }
      secureClear(serverNonce, sizeof(serverNonce));
      secureClear(clientNonce, sizeof(clientNonce));
    }
    if (password) {
      secureClear(&(*password)[0], password->size());
      password.reset();
    }
    if (!loggedIn) {
      ::close(fd);
      if (shouldContinue())
        recordFailureAndWait("login-failed", failClass,
            "automatic login failed (" + failClass +
                "); mirror stays placeholder");
      continue;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      upstreamConnected_ = true;
      ++diagnostics_.loginSuccesses;
      currentConnectionStartedMs_ = attemptStartedMs;
      currentConnectionFrames_ = 0;
      lastMessageAtMs_ = nowMs();
      state_ = "connected";
      detail_ = "automatic login succeeded; waiting for frames";
    }
    if (logger_)
      logger_->info("mirror auto-login succeeded (source: stock "
                    "settings, view-only)");
    int64_t lastPing = nowMs();
    std::string streamFail;
    uint64_t unknownSkippedThisConnection = 0;
    bool unknownLoggedThisConnection = false;
    while (shouldContinue()) {
      int64_t now = nowMs();
      if (now - lastPing >= 2000) {
        uint8_t stamp[8];
        uint64_t v = static_cast<uint64_t>(now);
        for (int i = 0; i < 8; ++i)
          stamp[i] = static_cast<uint8_t>(v >> (8 * i));
        if (!sendMessage(fd, 9, stamp, 8)) {
          streamFail = "ping-send-failed";
          break;
        }
        lastPing = now;
      }
      pollfd p{fd, POLLIN, 0};
      int prc = ::poll(&p, 1, 250);
      if (prc < 0) {
        streamFail = "poll-failed";
        break;
      }
      if (prc == 0) continue;
      uint8_t header[5];
      int rc = readExact(fd, header, 5, shouldContinue);
      if (rc == -1) break;
      if (rc == 0) {
        streamFail = "connection-closed";
        break;
      }
      uint32_t len = readU32(header + 1);
      {
        std::lock_guard<std::mutex> lock(mutex_);
        diagnostics_.lastMessageType = header[0];
        diagnostics_.lastMessageLength = len;
        lastMessageAtMs_ = nowMs();
      }
      if (len > kMaxMessageBytes) {
        streamFail = "message-unbounded";
        break;
      }
      std::vector<uint8_t> payload(len);
      rc = readExact(fd, payload.data(), len, shouldContinue);
      if (rc == -1) break;
      if (rc == 0) {
        streamFail = "connection-closed";
        break;
      }
      uint8_t type = header[0];
      if (type == 10) continue;  // pong
      if (type == 4) {           // geometry / screen description
        uint16_t w = 0, h = 0;
        uint8_t bpp = 4, formatCode = 0x20;
        if (!parseMirrorGeometry(payload.data(), payload.size(), &w, &h,
                                 &bpp, &formatCode)) {
          streamFail = "geometry-malformed-or-unbounded";
          break;
        }
        setMirrorGeometry(w, h, bpp, formatCode);
        continue;
      }
      if (type == 5) {  // frame
        std::string applyError;
        bool applied = ingestFramePayload(payload.data(), payload.size(),
                                          &applyError);
        if (!applied) {
          streamFail = applyError.empty() ? "frame-malformed" : applyError;
          break;
        }
        uint32_t seq = payload.size() >= 4 ? readU32(payload.data()) : 0;
        uint8_t ack[4] = {static_cast<uint8_t>(seq & 0xff),
                          static_cast<uint8_t>((seq >> 8) & 0xff),
                          static_cast<uint8_t>((seq >> 16) & 0xff),
                          static_cast<uint8_t>((seq >> 24) & 0xff)};
        if (!sendMessage(fd, 6, ack, 4)) {
          streamFail = "ack-send-failed";
          break;
        }
        continue;
      }
      if (mirrorUnknownMessageSkippable(type, len,
                                         unknownSkippedThisConnection)) {
        ++unknownSkippedThisConnection;
        {
          std::lock_guard<std::mutex> lock(mutex_);
          ++diagnostics_.unknownMessagesSkipped;
          diagnostics_.lastUnknownMessageType = type;
          diagnostics_.lastUnknownMessageLength = len;
        }
        if (logger_ && !unknownLoggedThisConnection) {
          unknownLoggedThisConnection = true;
          logger_->warn("mirror unknown message skipped type=" +
                        std::to_string(type) + " length=" +
                        std::to_string(len) +
                        " (payload not logged)");
        }
        continue;
      }
      streamFail = "unexpected-message-type-" + std::to_string(type) +
                   "-length-" + std::to_string(len);
      break;
    }
    ::close(fd);
    bool keepGoing = shouldContinue();
    int64_t durationMs = nowMs() - attemptStartedMs;
    uint64_t framesThisConnection = 0;
    int lastType = -1;
    uint32_t lastLen = 0;
    bool geometrySeen = false;
    MirrorTileDiagnostic lastTile;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      framesThisConnection = currentConnectionFrames_;
      lastType = diagnostics_.lastMessageType;
      lastLen = diagnostics_.lastMessageLength;
      geometrySeen = diagnostics_.geometrySeenLastConnection;
      lastTile = diagnostics_.lastTile;
    }
    if (!keepGoing && streamFail.empty()) {
      // Viewer lease expiry is a clean close, not a failure loop:
      // preserve the previous end reason and do not count/back off.
      std::lock_guard<std::mutex> lock(mutex_);
      diagnostics_.lastConnectionDurationMs = durationMs;
      diagnostics_.framesLastConnection = framesThisConnection;
      noteStreamEndedLocked("idle",
                            "mirror closed; upstream disconnected");
      continue;
    }
    std::string reason = streamFail.empty() ? "viewer-closed" : streamFail;
    bool stable = mirrorConnectionWasStable(durationMs, framesThisConnection);
    int64_t delay = backoff_.nextDelayMs(stable);
    uint64_t attempts = 0, successes = 0, disconnects = 0;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      ++diagnostics_.disconnects;
      diagnostics_.lastStreamEndReason = reason;
      diagnostics_.lastConnectionDurationMs = durationMs;
      diagnostics_.framesLastConnection = framesThisConnection;
      diagnostics_.reconnectDelayMs = delay;
      attempts = diagnostics_.loginAttempts;
      successes = diagnostics_.loginSuccesses;
      disconnects = diagnostics_.disconnects;
      if (keepGoing) {
        noteStreamEndedLocked(
            "reconnecting",
            "mirror stream ended (" + reason +
                "); last frame cleared, retry in " +
                std::to_string(delay) + " ms");
      } else {
        noteStreamEndedLocked("idle",
                              "mirror closed; upstream disconnected");
      }
    }
    if (logger_)
      logger_->warn(
          "mirror stream ended reason=" + reason +
          " durationMs=" + std::to_string(durationMs) +
          " framesThisConnection=" + std::to_string(framesThisConnection) +
          " geometrySeen=" + std::string(geometrySeen ? "true" : "false") +
          " lastMessageType=" + std::to_string(lastType) +
          " lastMessageLength=" + std::to_string(lastLen) +
          " lastTileKind=" + std::to_string(lastTile.kind) +
          " lastTileFlags=" + std::to_string(lastTile.flags) +
          " lastTileLength=" + std::to_string(lastTile.length) +
          " lastTileRect=" + std::to_string(lastTile.x) + "," +
          std::to_string(lastTile.y) + "," + std::to_string(lastTile.w) +
          "x" + std::to_string(lastTile.h) +
          " loginAttempts=" + std::to_string(attempts) +
          " loginSuccesses=" + std::to_string(successes) +
          " disconnects=" + std::to_string(disconnects) +
          " retryDelayMs=" + std::to_string(delay));
    if (keepGoing) waitReconnect(delay);
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != "idle" || frame_.hasFrame)
      noteStreamEndedLocked("idle",
                            "mirror closed; upstream disconnected");
    else
      upstreamConnected_ = false;
  }
  running_ = false;
}

}  // namespace wingman
