// WingmanQOL in-process helper (LD_PRELOAD shim) — skeleton.
//
// Plain terms: a small helper inside the stock app that can pretend
// to be a finger on the physical controls. This skeleton is
// pass-through only by default:
//   1. Physical control bytes are never altered, delayed or swallowed.
//   2. Synthetic injection needs ALL of: firmware fingerprint match,
//      explicit enable flag, a measured control ID (never guessed),
//      and a fresh companion heartbeat (watchdog).
//   3. Watchdog expiry releases every synthetic press (note-offs)
//      and clears the queue, so nothing can stay stuck down.
//   4. Double-stop and device sequence flash are interfaces only,
//      honestly not pinned, until measured on hardware.
//   5. Capture increment (0.7.0): when capture is on, surface bytes
//      are logged (hex, timestamped) and passed through unchanged
//      in both directions. Capture never alters, delays or
//      swallows a byte.
//   6. Synthetic surface control (0.10.0): every identity in the
//      table below was measured on Kramer's unit 13 Dec 2026 via
//      the capture log, one cued physical movement at a time.
//      B2 pretend-press is hardware-proven (Tune page); every
//      other control still needs its own hardware proof, so the
//      service reports applied:false / verify pending for all of
//      them. One action at a time, triggered by a fresh trigger
//      file; every gate above still applies.
//   7. Ask-once (0.3.18, independent implementation): the stock
//      process relaunched by the supervisor asks the autorun
//      question a second time. Only that relaunched process has
//      this helper preloaded, so only it is told the exact
//      card-root autorun.sh does not exist (open/stat/access
//      family answers ENOENT). The file itself is never renamed,
//      hidden, moved or touched: after a crash or improper
//      shutdown the next boot's original stock (no preload)
//      still sees it and asks as usual, and the duplicate
//      supervisor guard stays as the second line of defence.
//      Gated by WINGMAN_HELPER_ASK_ONCE=1 (supervisor sets it
//      from helper.ask_once, absent/true = on, false/invalid =
//      off) AND the exact firmware fingerprint AND a known card
//      root. Any doubt = the real call, prompt included.
//   8. True held SHIFT + synthetic pads (0.3.19): companion
//      SHIFT lock/hold sends a real SHIFT press (ch1 note 49)
//      held under a short lease renewed by companion
//      heartbeat; lease/heartbeat expiry, unlock, page hide
//      or disconnect queues the release, so SHIFT can never
//      stay stuck. While held, safe buttons, K1-K3, fader
//      and encoder pass through as themselves (stock applies
//      its own SHIFT meaning, labels included). Physical pads
//      measured 15 Dec 2026 are
//      channel 10 notes (table below), press 99 / pressure
//      a9 / release 89; companion pad press sends that
//      surface press instead of the old channel 1 MIDI note,
//      so the sample plays once and stock selection switches.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace wingman::helper {

// Firmware identity captured on Kramer's unit (12 Dec 2026):
// stock binary first-4096-bytes SHA-256. Fingerprint must match
// exactly or injection stays off (pass-through still works).
inline const char* kExpectedFirmware = "1.4.0.8";
inline const char* kExpectedStockHashPrefix =
    "2b1ce171e951c90bf08cf375d7db9065f1782745b07a436bb2d22fdaabba0af0";

// Measured surface identities (capture log, 13 Dec 2026).
// Channel 1 (0-based 0) for every control. Buttons are notes;
// K1-K3 and the fader are absolute control changes; the encoder
// turn is a relative control change (clockwise value 1,
// counter-clockwise value 127, one message per click).
inline constexpr int kMeasuredB2Note = 13;
inline constexpr int kMeasuredB2Channel = 0;
inline constexpr int64_t kB2HoldMs = 120;  // measured about 119 ms
inline constexpr int64_t kButtonHoldMs = 120;
inline constexpr int kShiftNote = 49;
inline constexpr int kPadBankNote = 35;  // measured 15 Dec 2026 ch1
inline constexpr int kBankLetterFirstCc = 57;  // A; H=64
inline int measuredButtonNote(const std::string& key) {
  if (key == "b1") return 12;
  if (key == "b2") return 13;
  if (key == "b3") return 14;
  if (key == "shift") return 49;
  if (key == "pad_fx") return 1;
  if (key == "knob_fx") return 0;
  if (key == "sample") return 6;
  if (key == "seq") return 7;
  if (key == "mute") return 43;
  if (key == "stop") return 81;
  if (key == "play") return 82;
  if (key == "encoder_push") return 111;
  if (key == "pad_bank") return 35;
  // Measured 16 Dec 2026 short capture (0.3.32).
  if (key == "minus") return 55;
  if (key == "plus") return 54;
  if (key == "chop") return 75;
  if (key == "loop") return 74;
  if (key == "sixteen_levels") return 40;
  if (key == "sample_select") return 36;
  if (key == "note_repeat") return 11;
  if (key == "tap_tempo") return 53;
  if (key == "erase") return 9;
  if (key == "sample_record") return 73;
  if (key == "seq_record") return 80;
  return -1;
}
inline int measuredControlNumber(const std::string& key) {
  if (key == "k1") return 16;
  if (key == "k2") return 17;
  if (key == "k3") return 18;
  if (key == "fader") return 20;
  if (key == "main_volume") return 19;  // measured 16 Dec 2026
  return -1;
}
inline constexpr int kEncoderControl = 100;
// Measured physical pads (capture log, 15 Dec 2026, all 16,
// empty pads still switch selection): channel 10 (0-based 9),
// press status 0x99, pressure 0xa9, release 0x89 velocity 0.
// Notes are scattered (PAD 4 is 82); never guess a pattern.
inline constexpr int kPadChannel = 9;
inline int measuredPadNote(int pad) {
  static const int kNotes[17] = {-1, 37, 36, 42, 82, 40, 38, 46, 44,
                                 48, 47, 45, 43, 49, 55, 51, 53};
  return (pad >= 1 && pad <= 16) ? kNotes[pad] : -1;
}
inline int padForMeasuredNote(int note) {
  for (int p = 1; p <= 16; ++p) {
    if (measuredPadNote(p) == note) return p;
  }
  return 0;
}
// Panel buttons captured 16 Dec 2026; list kept as observed-note
// mask order for surface telemetry. Identities are measured:
// ERASE9 NOTE_REPEAT11 SAMPLE_SELECT36 16LEVELS40 TAP53 PLUS54
// MINUS55 SAMPLE_RECORD73 LOOP74 CHOP75 SEQ_RECORD80.
inline const std::vector<int>& unmeasuredButtonNotes() {
  static const std::vector<int> kNotes = {9, 11, 36, 40, 53, 54, 55, 73, 74, 75, 80};
  return kNotes;
}
inline int unmeasuredButtonIndex(int note) {
  const auto& notes = unmeasuredButtonNotes();
  for (size_t i = 0; i < notes.size(); ++i) {
    if (notes[i] == note) return static_cast<int>(i);
  }
  return -1;
}

struct Config {
  bool enabled = false;          // WINGMAN_HELPER_ENABLE=1
  bool syntheticB2 = false;      // WINGMAN_HELPER_SYNTH_B2=1 (legacy)
  bool syntheticSurface = false; // WINGMAN_HELPER_SYNTH_SURFACE=1
  bool capture = false;          // WINGMAN_HELPER_CAPTURE=1
  std::string captureLogPath;    // WINGMAN_HELPER_CAPTURE_LOG
  size_t captureMaxBytes = 4 * 1024 * 1024;
  int b2Note = -1;               // measured B2 note ID; -1 = unmeasured
  int b2Channel = 0;             // 0-based; panel buttons are ch1
  std::string firmware;          // WINGMAN_FIRMWARE
  std::string stockHash;         // WINGMAN_STOCK_BINARY_HASH
  int64_t heartbeatTimeoutMs = 3000;
  std::string triggerPath;       // WINGMAN_HELPER_TRIGGER_PATH
  std::string cardRoot;          // WINGMAN_CARD_ROOT (0.3.16)
  std::string modDir;            // WINGMAN_MOD_DIR: actual mod dir,
                                 // <card>/WingmanQOL or
                                 // <card>/autorun/WingmanQOL
  bool askOnce = false;          // WINGMAN_HELPER_ASK_ONCE=1
  bool popupRead = false;        // WINGMAN_HELPER_POPUP_READ=1
  std::string powerEvdevPath = "/dev/input/event0";
  std::string powerEvdevMatch = "1:116:1";
};

struct EvdevEventRecord {
  uint64_t tvSec = 0;
  uint64_t tvUsec = 0;
  uint16_t type = 0;
  uint16_t code = 0;
  int32_t value = 0;
};
static_assert(sizeof(EvdevEventRecord) == 24, "LP64 input_event layout");

struct PowerEvdevMatch {
  bool valid = false;
  uint16_t type = 0;
  uint16_t code = 0;
  int32_t value = 0;
};

inline const char* evdevValueName(int32_t value) {
  if (value == 0) return "release";
  if (value == 1) return "press";
  if (value == 2) return "repeat";
  return "other";
}

inline constexpr const char* kMeasuredPowerEvdevMatch = "1:116:1";

inline PowerEvdevMatch parsePowerEvdevMatch(const std::string& spec) {
  PowerEvdevMatch m;
  if (spec.empty() || spec == "off" || spec == "none" ||
      spec == "disabled" || spec == "0") {
    return m;
  }
  size_t c1 = spec.find(':');
  if (c1 == std::string::npos || c1 == 0) return m;
  size_t c2 = spec.find(':', c1 + 1);
  if (c2 == std::string::npos || c2 == c1 + 1 || c2 + 1 >= spec.size()) return m;
  if (spec.find(':', c2 + 1) != std::string::npos) return m;
  auto parseUint = [](const std::string& s, uint32_t maxVal, uint32_t& out) -> bool {
    if (s.empty()) return false;
    uint64_t v = 0;
    for (char ch : s) {
      if (ch < '0' || ch > '9') return false;
      v = v * 10 + static_cast<uint64_t>(ch - '0');
      if (v > maxVal) return false;
    }
    out = static_cast<uint32_t>(v);
    return true;
  };
  auto parseInt = [](const std::string& s, int32_t& out) -> bool {
    if (s.empty()) return false;
    size_t i = 0;
    bool neg = false;
    if (s[0] == '-') {
      neg = true;
      i = 1;
      if (i >= s.size()) return false;
    }
    uint64_t v = 0;
    for (; i < s.size(); ++i) {
      char ch = s[i];
      if (ch < '0' || ch > '9') return false;
      v = v * 10 + static_cast<uint64_t>(ch - '0');
      if ((!neg && v > 2147483647ULL) || (neg && v > 2147483648ULL)) return false;
    }
    out = neg ? static_cast<int32_t>(-static_cast<int64_t>(v))
              : static_cast<int32_t>(v);
    return true;
  };
  uint32_t t = 0;
  uint32_t c = 0;
  int32_t v = 0;
  if (!parseUint(spec.substr(0, c1), 65535u, t)) return m;
  if (!parseUint(spec.substr(c1 + 1, c2 - c1 - 1), 65535u, c)) return m;
  if (!parseInt(spec.substr(c2 + 1), v)) return m;
  m.valid = true;
  m.type = static_cast<uint16_t>(t);
  m.code = static_cast<uint16_t>(c);
  m.value = v;
  return m;
}

inline bool evdevMatchesPowerExit(const PowerEvdevMatch& match,
                                  uint16_t type,
                                  uint16_t code,
                                  int32_t value) {
  return match.valid && match.type == type &&
         match.code == code && match.value == value;
}

inline std::string formatEvdevCaptureLine(const char* src,
                                          int fd,
                                          const EvdevEventRecord& ev,
                                          bool overlayOpen) {
  char buf[192];
  std::snprintf(buf, sizeof(buf),
                "evdev src=%s fd=%d ev_sec=%llu ev_usec=%llu "
                "type=%u code=%u value=%d kind=%s overlay=%d",
                src ? src : "unknown",
                fd,
                static_cast<unsigned long long>(ev.tvSec),
                static_cast<unsigned long long>(ev.tvUsec),
                static_cast<unsigned>(ev.type),
                static_cast<unsigned>(ev.code),
                ev.value,
                evdevValueName(ev.value),
                overlayOpen ? 1 : 0);
  return std::string(buf);
}

// Ask-once arming: supervisor env flag AND exact firmware
// fingerprint. Ask-once additionally needs the card root,
// because only <card-root>/autorun.sh may be hidden.
inline bool fingerprintMatches(const Config& cfg) {
  return cfg.firmware == kExpectedFirmware &&
         cfg.stockHash == kExpectedStockHashPrefix;
}
inline bool askOnceArmed(const Config& cfg) {
  return cfg.askOnce && fingerprintMatches(cfg) && !cfg.cardRoot.empty();
}
// Helper popup-read (0.3.31 consolidated crash-evidence build,
// opt-in route): read-only
// committed-popup following for Time Correct / Project Save /
// Sample Save only. One call-site redirect at a start-up call
// captures the stock screen-state object pointer (arguments
// forwarded unchanged), then a helper thread polls the
// committed popup identity read-only and publishes claimed
// names only. Every gate below fails closed to unknown:
// exact fingerprint, expected instruction word at the site,
// pointer alignment, identity ranges, registration sanity.
// Memory scan is rejected by design. Hardware following is
// unproven until Mirror + API agree per claimed popup, so
// the service keeps applied:false / popupRouteProven:false.
// 0.3.28 hardware result: armed route crashed stock at
// startup twice (plain-stock fallback, double prompt);
// popup_read=false isolation booted clean, so the patch /
// capture route is the isolated cause, exact faulting
// instruction unknown. 0.3.29 defaulted OFF in the
// supervisor (explicit true opts in for proof only) and
// hardened safe reads / patch window / BTI pads, but the
// 0.3.29 proof boot still crashed stock twice (rc=135),
// so hardening alone was not the fix. 0.3.31 removes the
// two remaining trampoline hazards the crash evidence
// cannot exclude: (1) no indirect branch into stock --
// the exit veneer direct-branches to the original target,
// so a BTI-enforced entry that is not an indirect landing
// pad is never reached indirectly; (2) no stack shift --
// the trampoline restores SP and x30 exactly and tail-
// exits, so any stack-passed arguments keep their original
// offsets. Default stays OFF, explicit true opts in only,
// and the route is still unproven until hardware proof.
// Constants below are the measured firmware 1.4.0.8 values.
inline bool popupReadArmed(const Config& cfg) {
  return cfg.popupRead && fingerprintMatches(cfg);
}
inline constexpr uintptr_t kPopupCaptureSiteOffset = 0x1b8b5a4;
inline constexpr uintptr_t kPopupWrapperOffset = 0x1e05190;
inline constexpr uintptr_t kPopupCommittedOffset = 0xd8;
inline constexpr uintptr_t kOverlayCommittedOffset = 0x110;
inline constexpr uintptr_t kModeCommittedOffset = 0x80;
inline constexpr uintptr_t kPopupRegistryOffset = 0x130;
inline constexpr uintptr_t kPopupRegistryStride = 0x28;
inline constexpr uint32_t kPopupIdNone = 0x3080;
inline constexpr uint32_t kPopupIdProjectSave = 0x30fb;
inline constexpr uint32_t kPopupIdSampleSave = 0x30fc;
inline constexpr uint32_t kPopupIdTimeCorrect = 0x3100;
inline constexpr uint32_t kPopupIdFirst = 0x3080;
inline constexpr uint32_t kPopupIdLast = 0x311f;
inline constexpr uint32_t kModeIdFirst = 0x2080;
inline constexpr uint32_t kModeIdLast = 0x20ff;
// ARM64 BL encoding from site to target (both load-base
// relative); 0 when the branch cannot reach (out of range or
// unaligned), which callers treat as fail-closed.
inline constexpr uint32_t blInstructionWord(uintptr_t site,
                                            uintptr_t target) {
  int64_t delta = static_cast<int64_t>(target) -
                  static_cast<int64_t>(site);
  if (delta % 4 != 0) return 0;
  int64_t words = delta / 4;
  if (words < -(1LL << 25) || words >= (1LL << 25)) return 0;
  return 0x94000000u |
         (static_cast<uint32_t>(words) & 0x03ffffffu);
}
inline constexpr uint32_t kPopupCaptureSiteWord =
    blInstructionWord(kPopupCaptureSiteOffset, kPopupWrapperOffset);
// ARM64 direct B encoding (0.3.31 exit veneer); 0 when out
// of range or unaligned, fail-closed like the BL encoder.
inline constexpr uint32_t bInstructionWord(uintptr_t site,
                                           uintptr_t target) {
  int64_t delta = static_cast<int64_t>(target) -
                  static_cast<int64_t>(site);
  if (delta % 4 != 0) return 0;
  int64_t words = delta / 4;
  if (words < -(1LL << 25) || words >= (1LL << 25)) return 0;
  return 0x14000000u |
         (static_cast<uint32_t>(words) & 0x03ffffffu);
}
// Exit veneer layout (0.3.31): bti c; b <original target>.
// The direct branch is encoded at install time from the two
// runtime addresses; word 1 is bInstructionWord(veneer+4,
// target). Reached only by indirect branch from the
// trampoline, hence the bti c landing pad first.
inline constexpr uint32_t kPopupExitVeneerBtiWord = 0xd503245fu;
// ARM64 LDR Xt, #label (64-bit literal load for x16); 0 when
// misaligned or out of +/-1 MB range. Decoded offset is
// insnOffset + sign_extend(imm19) * 4.
inline constexpr uint32_t ldrLiteralX16Word(int32_t pcRelBytes) {
  if (pcRelBytes % 4 != 0) return 0;
  int32_t words = pcRelBytes / 4;
  if (words < -(1 << 18) || words >= (1 << 18)) return 0;
  return 0x58000010u |
         ((static_cast<uint32_t>(words) & 0x7ffffu) << 5);
}
inline constexpr int64_t ldrLiteralTargetOffset(uint32_t insn,
                                                uintptr_t insnOffset) {
  int32_t imm19 = static_cast<int32_t>(insn << 8) >> 13;
  return static_cast<int64_t>(insnOffset) +
         static_cast<int64_t>(imm19) * 4;
}
// Veneer layout: bti c; ldr x16, #12 (from +4 -> +16); br x16;
// nop; .quad trampoline at +16 (8-aligned literal). Note:
// prior 0x58000090 encoded PC + 16 = +20, reading the upper 32
// bits + zeros instead of the full 64-bit trampoline pointer.
inline constexpr uintptr_t kPopupVeneerLiteralOffset = 16;
inline constexpr uint32_t kPopupVeneerWords[4] = {
    0xd503245fu,  // bti c
    ldrLiteralX16Word(static_cast<int32_t>(kPopupVeneerLiteralOffset) - 4),
    0xd61f0200u,  // br x16
    0xd503201fu,  // nop (literal alignment padding)
};
inline bool popupIdentityInRange(uint32_t id) {
  return id >= kPopupIdFirst && id <= kPopupIdLast;
}
inline bool modeIdentityInRange(uint32_t id) {
  return id >= kModeIdFirst && id <= kModeIdLast;
}
// Claimed-only mapping: none plus the three claimed popups;
// every other identity (in range or not) is unknown.
inline const char* mapPopupIdentity(uint32_t id) {
  if (id == kPopupIdNone) return "none";
  if (id == kPopupIdTimeCorrect) return "time-correct";
  if (id == kPopupIdProjectSave) return "project-save";
  if (id == kPopupIdSampleSave) return "sample-save";
  return "unknown";
}
// Raw firmware popup identity telemetry (non-claimed IDs formatted
// honestly as popup-0xXXXX rather than guessed).
inline std::string mapRawPopupIdentity(uint32_t id) {
  const char* claimed = mapPopupIdentity(id);
  if (std::string(claimed) != "unknown") return claimed;
  if (!popupIdentityInRange(id)) return "unknown";
  char buf[24];
  std::snprintf(buf, sizeof(buf), "popup-0x%04x", id);
  return buf;
}
// Stock firmware 1.4.0.8 mode IDs (0x20a4..0x20ae).
inline const char* mapModeIdentity(uint32_t id) {
  switch (id) {
    case 0x20a4: return "compressor";
    case 0x20a5: return "fx-select";
    case 0x20a6: return "pad-fx";
    case 0x20a7: return "file-save";
    case 0x20a8: return "sample-mode";
    case 0x20a9: return "sample-record";
    case 0x20aa: return "file-load";
    case 0x20ab: return "playing-pads";
    case 0x20ac: return "sequence-mode";
    case 0x20ad: return "song";
    case 0x20ae: return "step-edit";
    default: return "unknown";
  }
}
inline const char* mapModeToCompanionPage(uint32_t id) {
  switch (id) {
    case 0x20a8:
    case 0x20a9: return "sample";
    case 0x20ac:
    case 0x20ab:
    case 0x20a4:
    case 0x20a5: return "tracks";
    case 0x20ae: return "step-edit";
    case 0x20a7:
    case 0x20aa: return "file";
    default: return "";
  }
}
inline const char* mapOverlayIdentity(uint32_t id) {
  switch (id) {
    case 0: return "none";
    case 1: return "note-repeat";
    case 2: return "knob-fx";
    default: return "unknown";
  }
}
// Registration vector sanity: begin <= end, whole entries,
// count within the identity space. Pointers as integers so
// host tests can use fake memory values.
inline bool popupRegistrySane(uintptr_t begin, uintptr_t end) {
  if (begin == 0 || end < begin) return false;
  uintptr_t bytes = end - begin;
  if (bytes % kPopupRegistryStride != 0) return false;
  return bytes / kPopupRegistryStride <=
         (kPopupIdLast - kPopupIdFirst + 1);
}
// Full first-capture validation from field values read out of
// the captured object. Any doubt rejects the capture.
inline bool popupCaptureSane(uintptr_t object, uint32_t popupId,
                             uint32_t modeId, uintptr_t regBegin,
                             uintptr_t regEnd) {
  return object != 0 && (object & 0xf) == 0 &&
         popupIdentityInRange(popupId) &&
         modeIdentityInRange(modeId) &&
         popupRegistrySane(regBegin, regEnd);
}
inline const char* mapHelperPopup(const char* popup) {
  if (!popup) return "unknown";
  std::string p(popup);
  if (p == "none" || p == "time-correct" || p == "project-save" ||
      p == "sample-save") return popup;
  return "unknown";
}
// Lexical path normalisation for exact-path matching only:
// collapses duplicate slashes and "." components, resolves ".."
// lexically, drops a trailing slash. No filesystem access, so
// it can never be fooled by (or disturb) the real card.
inline std::string normalizePathLexical(const std::string& path) {
  bool absolute = !path.empty() && path[0] == '/';
  std::vector<std::string> parts;
  size_t pos = 0;
  while (pos <= path.size()) {
    size_t slash = path.find('/', pos);
    if (slash == std::string::npos) slash = path.size();
    std::string part = path.substr(pos, slash - pos);
    if (part == "..") {
      if (!parts.empty() && parts.back() != "..") parts.pop_back();
      else if (!absolute) parts.push_back(part);
    } else if (!part.empty() && part != ".") {
      parts.push_back(part);
    }
    if (slash == path.size()) break;
    pos = slash + 1;
  }
  std::string out = absolute ? "/" : "";
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i) out += "/";
    out += parts[i];
  }
  if (out.empty()) out = absolute ? "/" : ".";
  return out;
}
inline std::string pathBasename(const std::string& path) {
  size_t slash = path.find_last_of('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}
inline std::string pathDirname(const std::string& path) {
  size_t slash = path.find_last_of('/');
  if (slash == std::string::npos) return ".";
  if (slash == 0) return "/";
  return path.substr(0, slash);
}
// True only for the exact card-root autorun.sh. `path` may be
// relative, resolved against `baseDir` (cwd or openat dirfd,
// supplied by the shim). A same-named file anywhere else --
// mod dir, autorun subfolder, backup -- is never hidden, and
// neither is a differently-cased or suffixed name.
inline bool isCardRootAutorunPath(const std::string& path,
                                  const std::string& baseDir,
                                  const std::string& cardRoot) {
  if (path.empty() || cardRoot.empty()) return false;
  if (pathBasename(path) != "autorun.sh") return false;
  std::string joined = path;
  if (joined[0] != '/') {
    if (baseDir.empty()) return false;
    joined = baseDir + "/" + joined;
  }
  return normalizePathLexical(pathDirname(joined)) ==
         normalizePathLexical(cardRoot);
}

// One 32-byte panel record, exact shape captured 13 Dec 2026:
//   bytes 0-1   00 03        (payload length 3, big-endian)
//   bytes 2-3   00 00
//   bytes 4-11  monotonic timestamp, nanoseconds, little-endian
//               (press/release timestamps differed by 119 ms,
//               matching the physical hold)
//   bytes 12-15 00 00 00 00
//   bytes 16-18 MIDI status, note, velocity
//               (press 90 0d 7f, release 80 0d 00 for B2)
//   bytes 19-31 zero padding
inline std::vector<uint8_t> makeSurfaceRecord(uint8_t status,
                                              uint8_t note,
                                              uint8_t velocity,
                                              int64_t timestampNs) {
  std::vector<uint8_t> rec(32, 0);
  rec[1] = 3;
  uint64_t ts = static_cast<uint64_t>(timestampNs);
  for (int i = 0; i < 8; ++i)
    rec[4 + i] = static_cast<uint8_t>((ts >> (8 * i)) & 0xFF);
  rec[16] = status;
  rec[17] = note;
  rec[18] = velocity;
  return rec;
}

struct Result {
  bool applied = false;
  std::string reason;
};

// One capture log line, plain and greppable:
//   t=<monotonic ms> dir=<rx|tx|open|close|synthetic> fd=<n>
//   len=<bytes> hex=<space-separated hex, capped at 256 bytes>
// rx = panel to stock (read), tx = stock to panel (write, LED
// repaint). len is the true byte count even when hex is capped.
inline std::string formatCaptureLine(int64_t nowMs, const char* dir,
                                     int fd, const uint8_t* data,
                                     size_t len) {
  char head[128];
  std::snprintf(head, sizeof(head), "t=%lld dir=%s fd=%d len=%zu hex=",
                static_cast<long long>(nowMs), dir, fd, len);
  std::string out(head);
  size_t shown = len < 256 ? len : 256;
  char byte[4];
  for (size_t i = 0; i < shown; ++i) {
    std::snprintf(byte, sizeof(byte), "%s%02x", i ? " " : "", data[i]);
    out += byte;
  }
  if (len > shown) out += " truncated";
  out += "\n";
  return out;
}

// Parse surface bytes into MIDI triples. Measured transport is
// 32-byte records (00 03 header, MIDI at offset 16); raw MIDI
// byte streams are also accepted, because the tx LED format was
// inferred, not byte-measured. Observation only: callers pass
// the original bytes through unchanged either way.
struct SurfaceEvent { uint8_t status, data1, data2; size_t offset = 0; size_t recordOffset = 0; bool framed = false; };
inline std::vector<SurfaceEvent> parseSurfaceEvents(
    const uint8_t* data, size_t len) {
  std::vector<SurfaceEvent> out;
  if (!data || len == 0) return out;
  if (len % 32 == 0) {
    bool records = true;
    for (size_t off = 0; off < len; off += 32) {
      uint8_t plen = data[off + 1];
      if (data[off] != 0x00 || data[off + 2] != 0x00 || data[off + 3] != 0x00 ||
          plen == 0 || plen > 16) {
        records = false;
        break;
      }
    }
    if (records) {
      // Framed 32-byte records: bytes [off+0 .. off+15] are header/timestamp
      // and must never be scanned as MIDI. Parse only [off+16 .. off+16+plen).
      for (size_t off = 0; off < len; off += 32) {
        size_t plen = static_cast<size_t>(data[off + 1]);
        size_t end = off + 16 + plen;
        for (size_t i = off + 16; i + 2 < end; i += 3) {
          if (data[i] < 0x80 || data[i] >= 0xF0 ||
              data[i + 1] >= 0x80 || data[i + 2] >= 0x80)
            break;
          out.push_back({data[i], data[i + 1], data[i + 2], i, off, true});
        }
      }
      return out;
    }
  }
  for (size_t i = 0; i + 2 < len; ++i) {
    uint8_t s = data[i];
    if (s >= 0x80 && s < 0xF0 && data[i + 1] < 0x80 &&
        data[i + 2] < 0x80) {
      out.push_back({s, data[i + 1], data[i + 2], i, i, false});
      i += 2;
    }
  }
  return out;
}

// Akai Pad RGB SysEx parser: F0 47 7F <ch> 65 04 <pad_0..15> <r7> <g7> <b7> F7
// Accepts both raw MIDI streams and 32-byte surface frames wrapping SysEx.
struct PadRgbEvent {
  int pad = 0;     // 0-based 0..15
  uint8_t r = 0;   // 8-bit 0..255
  uint8_t g = 0;
  uint8_t b = 0;
};
inline uint8_t scale7To8Bit(uint8_t v7) {
  uint8_t v = static_cast<uint8_t>(v7 & 0x7F);
  return static_cast<uint8_t>((v << 1) | (v >> 6));
}
inline std::vector<PadRgbEvent> parseSysExPadRgb(const uint8_t* data,
                                                 size_t len) {
  std::vector<PadRgbEvent> out;
  if (!data || len < 11) return out;
  auto scanRange = [&](const uint8_t* p, size_t n) {
    for (size_t i = 0; i + 10 < n; ++i) {
      if (p[i] == 0xF0 && p[i + 1] == 0x47 && p[i + 2] == 0x7F &&
          p[i + 4] == 0x65 && p[i + 5] == 0x04 && p[i + 6] < 16 &&
          p[i + 7] < 0x80 && p[i + 8] < 0x80 && p[i + 9] < 0x80 &&
          p[i + 10] == 0xF7) {
        out.push_back({static_cast<int>(p[i + 6]),
                       scale7To8Bit(p[i + 7]),
                       scale7To8Bit(p[i + 8]),
                       scale7To8Bit(p[i + 9])});
        i += 10;
      }
    }
  };
  if (len % 32 == 0) {
    bool has32SysEx = false;
    for (size_t off = 0; off < len; off += 32) {
      if (data[off] == 0x00 && data[off + 1] >= 11 &&
          data[off + 1] <= 16 && data[off + 16] == 0xF0) {
        has32SysEx = true;
        scanRange(data + off + 16, static_cast<size_t>(data[off + 1]));
      }
    }
    if (has32SysEx) return out;
  }
  scanRange(data, len);
  return out;
}

// Pass-through surface telemetry snapshot (panel <-> stock):
// populated for every boot; observation only, never alters bytes.
struct SurfaceSnapshot {
  int txLeds[128];
  bool padRgbSeen[16];
  uint8_t padRgb[16][3];
  int ccValues[128];
  int selectedPad = 0;  // 1..16 on Ch10 pad press, 0 if unseen
  bool shiftHeldSurface = false;
  int lastRxChannel = -1;
  int lastRxNote = -1;
  int lastRxVelocity = 0;
  bool lastRxPressed = false;
  int64_t lastRxMs = 0;
  uint32_t unmeasuredNoteMask = 0;
  bool cc19Seen = false;
  // Generic unknown-CC capture (0.3.32): last Ch1 CC outside the
  // measured set, so REC GAIN can be identified if it sends CC.
  int lastUnknownCc = -1;
  int lastUnknownCcValue = -1;
  int unknownCcCount = 0;
  int64_t seq = 0;
  int64_t stopPressSeq = 0;
  int64_t songComboSeq = 0;
  SurfaceSnapshot() {
    for (int i = 0; i < 128; ++i) {
      txLeds[i] = -1;
      ccValues[i] = -1;
    }
    for (int i = 0; i < 16; ++i) {
      padRgbSeen[i] = false;
      padRgb[i][0] = padRgb[i][1] = padRgb[i][2] = 0;
    }
  }
};

class Helper {
 public:
  explicit Helper(Config cfg) : cfg_(cfg) {}

  bool fingerprintOk() const {
    return cfg_.firmware == kExpectedFirmware &&
           cfg_.stockHash == kExpectedStockHashPrefix;
  }
  bool injectionArmed(int64_t nowMs) const {
    return cfg_.enabled && fingerprintOk() && heartbeatFresh(nowMs);
  }
  void heartbeat(int64_t nowMs) { lastHeartbeatMs_ = nowMs; }
  bool heartbeatFresh(int64_t nowMs) const {
    return lastHeartbeatMs_ >= 0 &&
           nowMs - lastHeartbeatMs_ <= cfg_.heartbeatTimeoutMs;
  }

  bool surfaceArmedFlag() const {
    return cfg_.syntheticSurface || cfg_.syntheticB2;
  }
  Result gateCheck(int64_t nowMs) const {
    if (!cfg_.enabled) return {false, "helper disabled (flag off)"};
    if (!fingerprintOk())
      return {false, "firmware fingerprint mismatch; helper fail-closed"};
    if (!surfaceArmedFlag())
      return {false, "synthetic surface control behind flag, flag off"};
    if (!heartbeatFresh(nowMs))
      return {false, "watchdog: no fresh companion heartbeat"};
    return {true, "gates pass"};
  }
  void queueRecord(uint8_t status, uint8_t data1, uint8_t data2,
                   int64_t nowNs) {
    auto rec = makeSurfaceRecord(status, data1, data2, nowNs);
    queue_.insert(queue_.end(), rec.begin(), rec.end());
  }
  // One pretend button press. With shift=true the SHIFT press is
  // queued first and released last, so stock sees a held SHIFT
  // around the button, exactly as a finger would do it. Shift
  // combinations were not measured as combinations on hardware,
  // so callers must report verify pending for them.
  Result queueButton(const std::string& key, bool shift,
                     int64_t nowMs, int64_t nowNs = 0) {
    Result gate = gateCheck(nowMs);
    if (!gate.applied) return gate;
    int note = measuredButtonNote(key);
    if (note < 0)
      return {false, "unknown surface button '" + key +
                         "'; identity unmeasured, refusing to guess"};
    if (!held_.empty())
      return {false, "synthetic press already held; one action only"};
    if (key == "shift" && shiftHeld_)
      return {false, "SHIFT already held synthetically; unlock first"};
    // True held SHIFT (0.3.19): SHIFT is already down on the
    // unit, so the button goes as itself and stock applies
    // its SHIFT meaning. Legacy short wrap only when SHIFT
    // is not truly held (proven SHIFT+SEQ/SAMPLE route).
    bool wrap = shift && key != "shift" && !shiftHeld_;
    if (wrap) {
      queueRecord(0x90, kShiftNote, 127, nowNs);
      held_.push_back({0x90, kShiftNote, nowMs + kButtonHoldMs + 40});
    }
    queueRecord(0x90, static_cast<uint8_t>(note), 127, nowNs);
    held_.push_back({0x90, note, nowMs + kButtonHoldMs});
    return {true, "synthetic " + key +
                      (shiftHeld_ ? " with SHIFT truly held"
                                  : wrap ? " with SHIFT held" : "") +
                      " press queued via helper (hardware verify pending)"};
  }
  // Absolute knob/fader value, measured controllers 16/17/18/20.
  Result queueControl(const std::string& key, int value,
                      int64_t nowMs, int64_t nowNs = 0) {
    Result gate = gateCheck(nowMs);
    if (!gate.applied) return gate;
    int cc = measuredControlNumber(key);
    if (cc < 0)
      return {false, "unknown surface control '" + key +
                         "'; identity unmeasured, refusing to guess"};
    if (value < 0 || value > 127)
      return {false, "surface control value must be 0-127"};
    if (!held_.empty())
      return {false, "synthetic press already held; one action only"};
    queueRecord(0xB0, static_cast<uint8_t>(cc),
                static_cast<uint8_t>(value), nowNs);
    return {true, "synthetic " + key + " value " + std::to_string(value) +
                      " queued via helper (hardware verify pending)"};
  }
  // Relative encoder clicks, measured controller 100.
  Result queueEncoder(int steps, int64_t nowMs, int64_t nowNs = 0) {
    Result gate = gateCheck(nowMs);
    if (!gate.applied) return gate;
    if (steps == 0 || steps < -32 || steps > 32)
      return {false, "encoder steps must be -32..32 and non-zero"};
    if (!held_.empty())
      return {false, "synthetic press already held; one action only"};
    uint8_t value = steps > 0 ? 1 : 127;
    int count = steps > 0 ? steps : -steps;
    for (int i = 0; i < count; ++i)
      queueRecord(0xB0, kEncoderControl, value, nowNs);
    return {true, "synthetic encoder " + std::to_string(steps) +
                      " clicks queued via helper (hardware verify pending)"};
  }
  // Legacy single B2 entry, kept for the proven path and tests.
  // The measured-note settings gate still applies exactly.
  Result queueSyntheticB2(int64_t nowMs, int64_t nowNs = 0) {
    if (!cfg_.enabled) return {false, "helper disabled (flag off)"};
    if (!fingerprintOk())
      return {false, "firmware fingerprint mismatch; helper fail-closed"};
    if (!surfaceArmedFlag())
      return {false, "synthetic B2 behind flag, flag off"};
    if (cfg_.b2Note != kMeasuredB2Note ||
        cfg_.b2Channel != kMeasuredB2Channel)
      return {false,
              "B2 identity mismatch: measured channel 1 note 13; "
              "refusing to guess"};
    Result r = queueButton("b2", false, nowMs, nowNs);
    if (r.applied)
      r.reason = "synthetic B2 press queued via helper "
                 "(hardware verify pending)";
    return r;
  }
  // Advance time: queue each release when its hold elapsed, or
  // every release immediately when the watchdog heartbeat
  // expired, so a synthetic press can never stay stuck down.
  bool tick(int64_t nowMs, int64_t nowNs = 0) {
    if (!pendingMuteSteps_.empty()) {
      heartbeat(nowMs);  // bounded sequence: keep lease alive
      std::vector<MuteStep> keep;
      for (const MuteStep& s : pendingMuteSteps_) {
        if (nowMs >= s.dueMs)
          queueRecord(s.status, static_cast<uint8_t>(s.note),
                      static_cast<uint8_t>(s.vel), nowNs);
        else keep.push_back(s);
      }
      pendingMuteSteps_ = keep;
    }
    if (pendingMuteSteps_.empty() && held_.empty() && !queuedMuteBatches_.empty()) {
      QueuedMuteBatch next = std::move(queuedMuteBatches_.front());
      queuedMuteBatches_.erase(queuedMuteBatches_.begin());
      if (!next.pads.empty()) enqueueMuteStepsLocked(next.pads, nowMs, next.bankLetter);
    }
    if (pendingDoubleStopMs_ >= 0 && heartbeatFresh(nowMs) &&
        nowMs >= pendingDoubleStopMs_) {
      pendingDoubleStopMs_ = -1;
      queueRecord(0x90, 81, 127, nowNs);
      held_.push_back({0x90, 81, nowMs + kButtonHoldMs});
    } else if (pendingDoubleStopMs_ >= 0 && !heartbeatFresh(nowMs)) {
      pendingDoubleStopMs_ = -1;  // watchdog: never fire stale
    }
    bool queued = false;
    // True held SHIFT watchdog: lease or heartbeat expiry
    // queues the release at once; SHIFT never stays stuck.
    if (shiftHeld_ &&
        (!heartbeatFresh(nowMs) || nowMs > shiftLeaseUntilMs_)) {
      queueRecord(0x80, kShiftNote, 0, nowNs);
      shiftHeld_ = false;
      shiftLeaseUntilMs_ = -1;
      shiftWatchdogReleased_ = true;
      queued = true;
    }
    if (padBankHeld_ && (!heartbeatFresh(nowMs) || nowMs > padBankLeaseUntilMs_)) {
      if (held_.empty()) { queueRecord(0x80,kPadBankNote,0,nowNs); padBankHeld_=false; padBankLeaseUntilMs_=-1; padBankWatchdogReleased_=true; queued=true; }
      else padBankUpPending_=true;
    }
    if (held_.empty()) {
      if (padBankHeld_ && padBankUpPending_) { queueRecord(0x80,kPadBankNote,0,nowNs); padBankHeld_=false; padBankLeaseUntilMs_=-1; padBankUpPending_=false; queued=true; }
      return queued || !queue_.empty();
    }
    bool expired = !heartbeatFresh(nowMs);
    std::vector<Held> keep;
    for (const Held& h : held_) {
      if (expired || nowMs >= h.releaseDueMs) {
        // Channel-aware: release status is press status - 0x10
        // (buttons 0x90->0x80 ch1, pads 0x99->0x89 ch10), so
        // PAD 13 (ch10 note 49) can never release SHIFT
        // (ch1 note 49) or the reverse.
        queueRecord(static_cast<uint8_t>(h.status - 0x10),
                    static_cast<uint8_t>(h.note), 0, nowNs);
        queued = true;
      } else {
        keep.push_back(h);
      }
    }
    held_ = keep;
    if(held_.empty()&&padBankHeld_&&padBankUpPending_){queueRecord(0x80,kPadBankNote,0,nowNs);padBankHeld_=false;padBankLeaseUntilMs_=-1;padBankUpPending_=false;queued=true;}
    return queued || !queue_.empty();
  }
  bool syntheticHeld() const { return !held_.empty() || shiftHeld_ || padBankHeld_ || !pendingMuteSteps_.empty(); }
  bool padBankHeld() const { return padBankHeld_; }
  bool padBankWatchdogReleased() const { return padBankWatchdogReleased_; }
  char bankLetter() const { return bankLetter_; }
  bool shiftHeld() const { return shiftHeld_; }
  bool shiftWatchdogReleased() const { return shiftWatchdogReleased_; }
  static constexpr int64_t kShiftLeaseMs = 2500;
  // True held SHIFT down (0.3.19). Idempotent renew: a second
  // down while held only extends the lease, never re-presses.
  Result queueShiftDown(int64_t nowMs, int64_t nowNs = 0) {
    Result gate = gateCheck(nowMs);
    if (!gate.applied) return gate;
    shiftLeaseUntilMs_ = nowMs + kShiftLeaseMs;
    if (shiftHeld_)
      return {true, "SHIFT already held; lease renewed"};
    if (!held_.empty())
      return {false, "synthetic press already held; one action only"};
    queueRecord(0x90, kShiftNote, 127, nowNs);
    shiftHeld_ = true;
    shiftWatchdogReleased_ = false;
    return {true, "SHIFT down queued and held under lease "
                  "(hardware verify pending)"};
  }
  Result queueShiftHeartbeat(int64_t nowMs) {
    if (!shiftHeld_) return {false, "SHIFT not held; nothing to renew"};
    shiftLeaseUntilMs_ = nowMs + kShiftLeaseMs;
    return {true, "SHIFT lease renewed"};
  }
  Result queueShiftUp(int64_t nowMs, int64_t nowNs = 0) {
    (void)nowMs;
    if (!shiftHeld_) return {true, "SHIFT not held; already released"};
    queueRecord(0x80, kShiftNote, 0, nowNs);
    shiftHeld_ = false;
    shiftLeaseUntilMs_ = -1;
    return {true, "SHIFT release queued"};
  }
  static constexpr int64_t kPadBankLeaseMs = 2500;
  static constexpr int64_t kPadBankSettleMs = 400;
  Result queuePadBankDown(int64_t nowMs,int64_t nowNs=0){
    Result gate=gateCheck(nowMs); if(!gate.applied)return gate;
    padBankLeaseUntilMs_=nowMs+kPadBankLeaseMs;
    if(padBankHeld_) return {true,"PAD BANK already held; lease renewed"};
    if(!held_.empty()) return {false,"synthetic press already held; one action only"};
    queueRecord(0x90,kPadBankNote,127,nowNs); padBankHeld_=true; padBankDownMs_=nowMs; padBankUpPending_=false; padBankWatchdogReleased_=false;
    return {true,"PAD BANK down queued and held under lease (measured ch1 note 35; hardware verify pending)"};
  }
  Result queuePadBankHeartbeat(int64_t nowMs){ if(!padBankHeld_)return{false,"PAD BANK not held; nothing to renew"}; padBankLeaseUntilMs_=nowMs+kPadBankLeaseMs; return{true,"PAD BANK lease renewed"}; }
  Result queuePadBankUp(int64_t nowMs,int64_t nowNs=0){(void)nowMs; if(!padBankHeld_)return{true,"PAD BANK not held; already released"}; if(!held_.empty()){padBankUpPending_=true;return{true,"PAD BANK release queued after pad release"};} queueRecord(0x80,kPadBankNote,0,nowNs);padBankHeld_=false;padBankLeaseUntilMs_=-1;return{true,"PAD BANK release queued"};}
  // Synthetic physical pad (0.3.19): measured ch10 note,
  // press 0x99, release 0x89 after the tap hold (physical
  // holds measured 47-132 ms; 120 ms matches buttons).
  // SHIFT+PAD and PAD BANK pads 9-16 are sent as-is (no block).
  Result queuePad(int pad, int velocity, int64_t nowMs,
                  int64_t nowNs = 0) {
    Result gate = gateCheck(nowMs);
    if (!gate.applied) return gate;
    int note = measuredPadNote(pad);
    if (note < 0) return {false, "pad must be 1-16"};
    if (padBankHeld_ && nowMs - padBankDownMs_ < kPadBankSettleMs)
      return {false, "PAD BANK held: wait 400 ms for bank-choice display before pad"};
    if (!held_.empty())
      return {false, "synthetic press already held; one action only"};
    int vel = velocity < 1 ? 1 : velocity > 127 ? 127 : velocity;
    queueRecord(0x99, static_cast<uint8_t>(note),
                static_cast<uint8_t>(vel), nowNs);
    held_.push_back({0x99, note, nowMs + kButtonHoldMs});
    return {true, "synthetic PAD " + std::to_string(pad) +
                      (padBankHeld_ ? " bank-choice press queued via helper (bank commits on pad press; hardware verify pending)"
                                    : " surface press queued via helper (hardware verify pending)")};
  }


  // 0.3.70 Item 1: restored conservative 160 ms spacing proven on FW 1.4.0.8
  // plus explicit bank-switch settle gap so PAD BANK transitions never drop
  // MUTE entry or leave pads stuck physically muted.
  static constexpr int64_t kMuteStepMs = 160;
  static constexpr int64_t kBankSwitchGapMs = 120;

  // Stock mute-mode sequence (0.3.55/0.3.70): MUTE press/release, pad
  // press/release per track, MUTE press/release to leave mute mode.
  // SHIFT release first so a held SHIFT cannot turn synthetic MUTE into
  // stock UNMUTE ALL. Uses a FIFO multi-bank queue so Bank A unmute followed
  // by Bank B mute never overwrites or drops either bank.
  Result queueMuteTracks(const std::vector<int>& pads, int64_t nowMs,
                         int64_t nowNs = 0, char bankLetter = 0) {
    (void)nowNs;
    Result gate = gateCheck(nowMs);
    if (!gate.applied) return gate;
    if (pads.empty() || pads.size() > 16) return {false, "mute tracks must be 1-16 pads"};
    for (int pad : pads) if (measuredPadNote(pad) < 0) return {false, "pad must be 1-16"};
    if (!held_.empty() || !pendingMuteSteps_.empty()) {
      // Coalesce if the tail batch is for the exact same bank; otherwise append
      // so Bank A and Bank B transitions execute in order without overwriting.
      if (!queuedMuteBatches_.empty() && queuedMuteBatches_.back().bankLetter == bankLetter) {
        queuedMuteBatches_.back().pads = pads;
      } else {
        queuedMuteBatches_.push_back({bankLetter, pads});
      }
      return {true, "mute update queued behind active synthetic sequence (" +
                        std::to_string(pads.size()) + " track(s))"};
    }
    enqueueMuteStepsLocked(pads, nowMs, bankLetter);
    return {true, "synthetic stock mute sequence queued for " +
                      std::to_string(pads.size()) + " track(s)"};
  }
  void enqueueMuteStepsLocked(const std::vector<int>& pads, int64_t nowMs,
                              char bankLetter) {
    int64_t at = nowMs;
    auto step = [&](uint8_t status, int note, int vel) {
      pendingMuteSteps_.push_back({at, status, note, vel}); at += kMuteStepMs;
    };
    if (surface_.shiftHeldSurface || shiftHeld_) step(0x80, kShiftNote, 0);
    if (bankLetter >= 'A' && bankLetter <= 'H') {
      int bankNote = measuredButtonNote("pad_bank");
      int bankPad = measuredPadNote((bankLetter - 'A') + 1);
      if (bankNote >= 0 && bankPad >= 0) {
        step(0x90, bankNote, 127);
        step(0x99, bankPad, 100);
        step(0x89, bankPad, 0);
        step(0x80, bankNote, 0);
        at += kBankSwitchGapMs;
      }
    }
    int mute = measuredButtonNote("mute");
    step(0x90, mute, 127); step(0x80, mute, 0);
    for (int pad : pads) {
      int note = measuredPadNote(pad);
      step(0x99, note, 100); step(0x89, note, 0);
    }
    step(0x90, mute, 127); step(0x80, mute, 0);
  }
  bool muteSequencePending() const { return !pendingMuteSteps_.empty() || !queuedMuteBatches_.empty(); }
  // Double STOP (0.12.0): STOP note 81 and the 230 ms interval
  // between press starts were measured on hardware. First press
  // queues now; tick() queues the second press 230 ms after the
  // first press started. Silence from the synthetic pair is not
  // hardware-proven yet, so callers report verify pending.
  Result queueDoubleStop(int64_t nowMs, int64_t nowNs = 0) {
    Result gate = gateCheck(nowMs);
    if (!gate.applied) return gate;
    if (!held_.empty() || pendingDoubleStopMs_ >= 0)
      return {false, "synthetic press already held; one action only"};
    queueRecord(0x90, 81, 127, nowNs);
    held_.push_back({0x90, 81, nowMs + kButtonHoldMs});
    pendingDoubleStopMs_ = nowMs + 230;
    return {true, "synthetic double STOP queued via helper "
                  "(230 ms measured interval; hardware verify pending)"};
  }
  // Device sequence flash route (0.3.34): publish the sequence
  // name to the wingman sequence-flash state file so the unit-side
  // screen/companion can show it. No display takeover is guessed.
  Result queueSequenceFlash(const std::string& name) {
    const char* env = std::getenv("WINGMAN_SEQUENCE_FLASH_PATH");
    std::string path = (env && *env) ? env : "/tmp/wingman-sequence-flash";
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f)
      return {false, "sequence flash state file could not be written: " + path};
    std::fprintf(f, "%s\n", name.c_str());
    std::fclose(f);
    return {true, "device sequence flash route sent (name=" + name + ")"};
  }

  // Watchdog tick (kept for callers/tests): on heartbeat expiry
  // queue the release record and report queued bytes count via
  // tick(); physical input is never touched.
  bool watchdogTick(int64_t nowMs, int64_t nowNs = 0) {
    if (heartbeatFresh(nowMs)) return false;
    return tick(nowMs, nowNs);
  }

  // Drain whole 32-byte records only (read() path): a partial
  // record could corrupt stock parsing, so a read buffer smaller
  // than one record gets no synthetic bytes.
  std::vector<uint8_t> drain(size_t maxBytes) {
    size_t whole = (queue_.size() / 32) * 32;
    size_t cap = (maxBytes / 32) * 32;
    size_t n = whole < cap ? whole : cap;
    std::vector<uint8_t> out(queue_.begin(), queue_.begin() + n);
    queue_.erase(queue_.begin(), queue_.begin() + n);
    return out;
  }
  bool hasQueued() const { return !queue_.empty(); }
  const Config& config() const { return cfg_; }

  bool askOnceArmed() const { return helper::askOnceArmed(cfg_); }
  // Observe surface bytes passively (TX LEDs, Pad RGB SysEx, RX
  // knobs/fader/pads/buttons). Observation only; never alters bytes.
  const SurfaceSnapshot& surface() const { return surface_; }
  std::string feedSurfaceRx(const uint8_t* data, size_t len,
                            int64_t nowMs) {
    auto events = parseSurfaceEvents(data, len);
    for (const SurfaceEvent& e : events) {
      uint8_t kind = e.status & 0xF0;
      uint8_t ch = e.status & 0x0F;
      if (kind == 0xB0 && e.data1 < 128) {
        if (surface_.ccValues[e.data1] != e.data2) {
          surface_.ccValues[e.data1] = e.data2;
          ++surface_.seq;
        }
        if (ch == 0 && e.data1 == 19 && !surface_.cc19Seen) {
          surface_.cc19Seen = true;
          ++surface_.seq;
        }
        if (ch == 0 && e.data1 != 16 && e.data1 != 17 &&
            e.data1 != 18 && e.data1 != 19 && e.data1 != 20 &&
            e.data1 != 100) {
          surface_.lastUnknownCc = e.data1;
          surface_.lastUnknownCcValue = e.data2;
          ++surface_.unknownCcCount;
          ++surface_.seq;
        }
      } else if (kind == 0x90 || kind == 0x80) {
        bool pressed = (kind == 0x90 && e.data2 > 0);
        surface_.lastRxChannel = static_cast<int>(ch);
        surface_.lastRxNote = static_cast<int>(e.data1);
        surface_.lastRxVelocity = static_cast<int>(e.data2);
        surface_.lastRxPressed = pressed;
        surface_.lastRxMs = nowMs;
        if (ch == 0 && e.data1 == kShiftNote) {
          surface_.shiftHeldSurface = pressed;
        }
        if (ch == 0 && pressed && static_cast<int>(e.data1) == measuredButtonNote("stop")) {
          ++surface_.stopPressSeq;
        }
        if (ch == 0 && pressed) {
          int idx = unmeasuredButtonIndex(static_cast<int>(e.data1));
          if (idx >= 0) {
            surface_.unmeasuredNoteMask |= (1u << idx);
          }
        }
        if (ch == kPadChannel && pressed) {
          int pad = padForMeasuredNote(static_cast<int>(e.data1));
          if (pad >= 1 && pad <= 16) surface_.selectedPad = pad;
          if (pad == 12 && (surface_.shiftHeldSurface || shiftHeld_)) {
            ++surface_.songComboSeq;
          }
        }
        ++surface_.seq;
      }
    }
    (void)nowMs;
    return "";
  }
  std::string feedSurfaceTx(const uint8_t* data, size_t len,
                            int64_t nowMs) {
    // Real bank truth (0.3.24): stock TX bank-letter LEDs
    // b0 39..40 = A..H, value >0 on. Observe only.
    std::string bankTag;
    auto events = parseSurfaceEvents(data, len);
    for (const SurfaceEvent& e : events) {
      uint8_t kind = e.status & 0xF0;
      uint8_t ch = e.status & 0x0F;
      if (kind == 0xB0 && e.data1 < 128) {
        int prev = surface_.txLeds[e.data1];
        surface_.txLeds[e.data1] = static_cast<int>(e.data2);
        // Ignore recurring heartbeat toggle (ch0 CC 0x35) once seen so
        // idle traffic never churns surface snapshot writes.
        if (prev != static_cast<int>(e.data2) &&
            !(ch == 0 && e.data1 == 0x35 && prev >= 0)) {
          ++surface_.seq;
        }
      }
      if (kind == 0xB0 && ch == 0 && e.data1 >= kBankLetterFirstCc &&
          e.data1 < kBankLetterFirstCc + 8 && e.data2 > 0) {
        char letter = static_cast<char>('A' + (e.data1 - kBankLetterFirstCc));
        if (letter != bankLetter_) {
          bankLetter_ = letter;
          bankTag = std::string("bank=") + letter;
        }
      }
    }
    for (const PadRgbEvent& rgb : parseSysExPadRgb(data, len)) {
      if (rgb.pad >= 0 && rgb.pad < 16) {
        bool changed = !surface_.padRgbSeen[rgb.pad] ||
                       surface_.padRgb[rgb.pad][0] != rgb.r ||
                       surface_.padRgb[rgb.pad][1] != rgb.g ||
                       surface_.padRgb[rgb.pad][2] != rgb.b;
        surface_.padRgbSeen[rgb.pad] = true;
        surface_.padRgb[rgb.pad][0] = rgb.r;
        surface_.padRgb[rgb.pad][1] = rgb.g;
        surface_.padRgb[rgb.pad][2] = rgb.b;
        if (changed) ++surface_.seq;
      }
    }
    (void)nowMs;
    return bankTag;
  }

  bool songOverlayOpen() const { return songOverlayOpen_; }
  bool overlayShiftHeld() const { return surface_.shiftHeldSurface || shiftHeld_; }
  bool overlayPadBankHeld() const { return overlayPadBankHeld_; }
  char overlayPadBankLetter() const {
    return (overlayPadBank_ >= 'A' && overlayPadBank_ <= 'H') ? overlayPadBank_ : 'A';
  }
  uint8_t lastPadRgbChannel() const { return lastPadRgbCh_; }
  void setSongOverlayOpen(bool v) {
    songOverlayOpen_ = v;
    if (!v) {
      overlayPadBankHeld_ = false;
      overlayHelpOpen_ = false;
      overlayShiftUsed_ = false;
      overlayShiftDownMs_ = 0;
      lastOverlayShiftTapMs_ = 0;
    }
  }
  bool powerShutdownPromptPending() const { return powerShutdownPromptPending_; }
  void setPowerShutdownPromptPending(bool v) { powerShutdownPromptPending_ = v; }

  // Locked Piece 3 on-device Song Arrange overlay controls.
  // Returns true when the bytes should be swallowed from stock
  // (either SHIFT+PAD 12 opening the overlay, or any control while open).
  bool feedOverlayControl(const uint8_t* data, size_t len,
                          std::vector<std::string>& outCmds,
                          std::vector<uint8_t>* filteredOut = nullptr,
                          int64_t nowMsArg = 0) {
    outCmds.clear();
    auto events = parseSurfaceEvents(data, len);
    bool wasOpen = songOverlayOpen_;
    std::vector<bool> passEvents;
    for (const SurfaceEvent& e : events) {
      bool passThis = !songOverlayOpen_;
      uint8_t kind = e.status & 0xF0;
      uint8_t ch = e.status & 0x0F;
      bool shift = surface_.shiftHeldSurface || shiftHeld_;
      if (kind == 0x90 || kind == 0x80) {
        bool pressed = (kind == 0x90 && e.data2 > 0);
        int note = static_cast<int>(e.data1);
        if (ch == 0 && note == kShiftNote) {
          surface_.shiftHeldSurface = pressed;
          if (songOverlayOpen_) {
            outCmds.push_back(pressed ? "shift_held 1" : "shift_held 0");
            // 0.3.71 Item 1: double-click physical SHIFT toggles context help popup.
            // Guard against synthetic SHIFT (!shiftHeld_ && held_.empty() && !muteSequencePending()).
            if (pressed) {
              if (!shiftHeld_ && held_.empty() && !muteSequencePending()) {
                overlayShiftUsed_ = false;
                overlayShiftDownMs_ = nowMsArg;
              } else {
                overlayShiftUsed_ = true;
              }
            } else {
              bool eligible = !shiftHeld_ && !overlayShiftUsed_ &&
                              overlayShiftDownMs_ > 0 && nowMsArg >= overlayShiftDownMs_ &&
                              (nowMsArg - overlayShiftDownMs_) < 350;
              overlayShiftDownMs_ = 0;
              if (eligible) {
                if (lastOverlayShiftTapMs_ > 0 &&
                    (nowMsArg - lastOverlayShiftTapMs_) <= 450) {
                  lastOverlayShiftTapMs_ = 0;
                  overlayHelpOpen_ = !overlayHelpOpen_;
                  outCmds.push_back("help_toggle");
                } else {
                  lastOverlayShiftTapMs_ = nowMsArg;
                }
              }
            }
          }
          // Never swallow SHIFT release so stock exits SHIFT LED mode back to white.
          if (!pressed) passThis = true;
          { passEvents.push_back(passThis); continue; }
        }
        // Any non-SHIFT button/pad firing while SHIFT is held marks the chord used.
        if (songOverlayOpen_ && surface_.shiftHeldSurface && pressed) {
          overlayShiftUsed_ = true;
        }
        // 0.3.71 Item 1: while context help modal is open, swallow the next
        // non-SHIFT press to close it without triggering underlying actions.
        if (songOverlayOpen_ && overlayHelpOpen_) {
          passThis = false;
          if (pressed) {
            overlayHelpOpen_ = false;
            outCmds.push_back("help_close");
          }
          { passEvents.push_back(passThis); continue; }
        }
        if (songOverlayOpen_ && ch == 0 && note == kPadBankNote) {
          passThis = false;
          if (pressed) {
            overlayPadBankHeld_ = true;
            overlayPadBankUsedJump_ = false;
            outCmds.push_back("pad_bank_held 1");
          } else {
            bool didJump = overlayPadBankUsedJump_;
            overlayPadBankHeld_ = false;
            overlayPadBankUsedJump_ = false;
            if (!didJump) {
              int idx = (overlayPadBank_ >= 'A' && overlayPadBank_ <= 'H')
                            ? (overlayPadBank_ - 'A') : 0;
              overlayPadBank_ = static_cast<char>('A' + ((idx + 1) % 8));
              outCmds.push_back(std::string("pad_bank ") + overlayPadBank_);
            }
            outCmds.push_back("pad_bank_held 0");
          }
          { passEvents.push_back(passThis); continue; }
        }
        if (!songOverlayOpen_) {
          if (powerShutdownPromptPending_) {
            passThis = true;
            if (ch == 0) {
              if (note == measuredButtonNote("b1")) {
                // Reopen Song Arrange on B1 release (with or without SHIFT) so
                // stock gets both press and release to cancel shutdown first.
                if (!pressed) {
                  powerShutdownPromptPending_ = false;
                  songOverlayOpen_ = true;
                  outCmds.push_back("overlay_open power-cancel-b1");
                }
                { passEvents.push_back(passThis); continue; }
              }
              if (pressed &&
                  (note == measuredButtonNote("b3") ||
                   note == measuredButtonNote("sample") ||
                   note == measuredButtonNote("seq") ||
                   note == measuredButtonNote("pad_fx") ||
                   note == measuredButtonNote("chop") ||
                   note == measuredButtonNote("sample_select") ||
                   note == measuredButtonNote("sample_record") ||
                   note == measuredButtonNote("seq_record"))) {
                powerShutdownPromptPending_ = false;
              }
            } else if (ch == kPadChannel && pressed && shift) {
              int pad = padForMeasuredNote(note);
              if (pad == 12) {
                powerShutdownPromptPending_ = false;
                { passEvents.push_back(passThis); continue; }
              }
              if (pad == 16) {
                powerShutdownPromptPending_ = false;
                outCmds.push_back("overlay_exit shift-pad16");
                { passEvents.push_back(passThis); continue; }
              }
            }
            { passEvents.push_back(passThis); continue; }
          }
          if (ch == kPadChannel && pressed && shift &&
              padForMeasuredNote(note) == 12) {
            songOverlayOpen_ = true;
            passThis = false;
            outCmds.push_back("overlay_open shift-pad12");
          } else if (ch == kPadChannel && pressed && shift &&
                     padForMeasuredNote(note) == 16) {
            // Force-clear any stale display suppression, then let stock
            // Load/Save shortcut through to the LCD.
            passThis = true;
            outCmds.push_back("overlay_exit shift-pad16");
          }
          { passEvents.push_back(passThis); continue; }
        }
        passThis = false;
        if (!pressed) { passEvents.push_back(passThis); continue; }
        if (ch == 0) {
          if (note == measuredButtonNote("b1"))
            outCmds.push_back(shift ? "shift_b1_add" : "b1_toggle_view");
          else if (note == measuredButtonNote("b2"))
            outCmds.push_back(shift ? "shift_b2_dup" : "b2_toggle_loop");
          else if (note == measuredButtonNote("b3")) {
            if (shift) outCmds.push_back("shift_b3_del");
            else {
              songOverlayOpen_ = false;
              outCmds.push_back("overlay_exit b3");
            }
          } else if (note == measuredButtonNote("minus"))
            outCmds.push_back(shift ? "song_undo" : "move_selected_step -1");
          else if (note == measuredButtonNote("plus"))
            outCmds.push_back(shift ? "song_redo" : "move_selected_step 1");
          else if (note == measuredButtonNote("encoder_push"))
            outCmds.push_back("encoder_push");
          else if (note == measuredButtonNote("mute"))
            outCmds.push_back(shift ? "mute_track" : "mute_cell");
          else if (note == measuredButtonNote("play"))
            outCmds.push_back("transport_play");
          else if (note == measuredButtonNote("stop")) {
            if (nowMsArg > 0 && lastOverlayStopMs_ > 0 &&
                (nowMsArg - lastOverlayStopMs_) <= 600) {
              lastOverlayStopMs_ = 0;
              outCmds.push_back("double_stop");
            } else {
              lastOverlayStopMs_ = nowMsArg;
              outCmds.push_back("transport_stop");
            }
          }
          else if (note == measuredButtonNote("sample")) {
            songOverlayOpen_ = false;
            outCmds.push_back("overlay_exit sample");
            passThis = true;
          } else if (note == measuredButtonNote("seq")) {
            songOverlayOpen_ = false;
            outCmds.push_back("overlay_exit step-edit");
            passThis = true;
          } else if (note == measuredButtonNote("pad_fx")) {
            songOverlayOpen_ = false;
            outCmds.push_back("overlay_exit pad-fx");
            passThis = true;
          } else if (note == measuredButtonNote("chop")) {
            songOverlayOpen_ = false;
            outCmds.push_back("overlay_exit chop");
            passThis = true;
          } else if (note == measuredButtonNote("sample_select")) {
            songOverlayOpen_ = false;
            outCmds.push_back("overlay_exit sample-select");
            passThis = true;
          } else if (note == measuredButtonNote("sample_record")) {
            songOverlayOpen_ = false;
            outCmds.push_back("overlay_exit sample-record");
            passThis = true;
          } else if (note == measuredButtonNote("seq_record")) {
            songOverlayOpen_ = false;
            outCmds.push_back("overlay_exit seq-record");
            passThis = true;
          }
        } else if (ch == kPadChannel) {
          int pad = padForMeasuredNote(note);
          if (pad >= 1 && pad <= 16) {
            if (overlayPadBankHeld_ && pad >= 1 && pad <= 8) {
              overlayPadBankUsedJump_ = true;
              overlayPadBank_ = static_cast<char>('A' + (pad - 1));
              outCmds.push_back(std::string("pad_bank ") + overlayPadBank_);
            } else {
              outCmds.push_back("select_track " + std::to_string(pad));
            }
          }
        }
      } else if (kind == 0xB0 && songOverlayOpen_ && ch == 0) {
        if (surface_.shiftHeldSurface) overlayShiftUsed_ = true;
        passThis = false;
        int cc = static_cast<int>(e.data1);
        int val = static_cast<int>(e.data2);
        if (cc == measuredControlNumber("k1"))
          outCmds.push_back("k1_loop_from " + std::to_string(val));
        else if (cc == measuredControlNumber("k2"))
          outCmds.push_back("k2_loop_steps " + std::to_string(val));
        else if (cc == measuredControlNumber("k3"))
          outCmds.push_back("k3_bars_across " + std::to_string(val));
        else if (cc == kEncoderControl) {
          int delta = (val >= 64) ? -1 : 1;
          outCmds.push_back(
              std::string(shift ? "track_nav " : "encoder_step ") +
              std::to_string(delta));
        }
      }
      passEvents.push_back(passThis);
    }
    std::vector<uint8_t> filtered;
    if (events.empty()) {
      if (!wasOpen && data && len) filtered.assign(data, data + len);
    } else if (events[0].framed) {
      for (size_t off = 0; off + 32 <= len; off += 32) {
        std::vector<const SurfaceEvent*> passed;
        size_t total = 0;
        for (size_t i = 0; i < events.size(); ++i) {
          if (events[i].recordOffset != off) continue;
          ++total;
          if (passEvents[i]) passed.push_back(&events[i]);
        }
        if (passed.empty()) continue;
        if (passed.size() == total) {
          filtered.insert(filtered.end(), data + off, data + off + 32);
        } else {
          size_t at = filtered.size();
          filtered.insert(filtered.end(), data + off, data + off + 32);
          filtered[at + 1] = static_cast<uint8_t>(passed.size() * 3);
          for (size_t i = 16; i < 32; ++i) filtered[at + i] = 0;
          for (size_t i = 0; i < passed.size(); ++i) {
            filtered[at + 16 + i * 3] = passed[i]->status;
            filtered[at + 17 + i * 3] = passed[i]->data1;
            filtered[at + 18 + i * 3] = passed[i]->data2;
          }
        }
      }
    } else {
      bool allPass = true;
      for (bool v : passEvents) if (!v) allPass = false;
      if (allPass) {
        filtered.assign(data, data + len);
      } else {
        for (size_t i = 0; i < events.size(); ++i) {
          if (!passEvents[i]) continue;
          filtered.push_back(events[i].status);
          filtered.push_back(events[i].data1);
          filtered.push_back(events[i].data2);
        }
      }
    }
    if (filteredOut) *filteredOut = filtered;
    return filtered.empty();
  }

 private:
  bool songOverlayOpen_ = false;
  bool overlayHelpOpen_ = false;
  bool overlayShiftUsed_ = false;
  int64_t overlayShiftDownMs_ = 0;
  int64_t lastOverlayShiftTapMs_ = 0;
  bool overlayPadBankHeld_ = false;
  bool overlayPadBankUsedJump_ = false;
  char overlayPadBank_ = 'A';
  uint8_t lastPadRgbCh_ = 0x00;
  bool powerShutdownPromptPending_ = false;
  struct Held { uint8_t status; int note; int64_t releaseDueMs; };
  Config cfg_;
  std::vector<uint8_t> queue_;
  std::vector<Held> held_;
  int64_t lastHeartbeatMs_ = -1;
  int64_t pendingDoubleStopMs_ = -1;
  int64_t lastOverlayStopMs_ = 0;
  struct MuteStep { int64_t dueMs; uint8_t status; int note; int vel; };
  struct QueuedMuteBatch { char bankLetter = 0; std::vector<int> pads; };
  std::vector<MuteStep> pendingMuteSteps_;
  std::vector<QueuedMuteBatch> queuedMuteBatches_;
  bool shiftHeld_ = false;
  int64_t shiftLeaseUntilMs_ = -1;
  bool shiftWatchdogReleased_ = false;
  bool padBankHeld_=false; int64_t padBankLeaseUntilMs_=-1; int64_t padBankDownMs_=-1; bool padBankUpPending_=false; bool padBankWatchdogReleased_=false; char bankLetter_='?';
  SurfaceSnapshot surface_;
};

// Config from environment (set by supervisor only when installing;
// skeleton ships with every flag off).
Config configFromEnv();

}  // namespace wingman::helper
