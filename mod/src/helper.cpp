#include "wingman/helper.hpp"
#include <cstdlib>
#include <string>

namespace wingman::helper {
namespace {
bool envFlag(const char* name) {
  const char* v = std::getenv(name);
  return v && std::string(v) == "1";
}
std::string envStr(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}
int envInt(const char* name, int dflt) {
  const char* v = std::getenv(name);
  if (!v || !*v) return dflt;
  char* end = nullptr;
  long n = std::strtol(v, &end, 10);
  return (end && *end == '\0') ? static_cast<int>(n) : dflt;
}
}  // namespace

Config configFromEnv() {
  Config c;
  c.enabled = envFlag("WINGMAN_HELPER_ENABLE");
  c.syntheticB2 = envFlag("WINGMAN_HELPER_SYNTH_B2");
  c.syntheticSurface = envFlag("WINGMAN_HELPER_SYNTH_SURFACE");
  c.capture = envFlag("WINGMAN_HELPER_CAPTURE");
  c.captureLogPath = envStr("WINGMAN_HELPER_CAPTURE_LOG");
  c.captureMaxBytes =
      static_cast<size_t>(envInt("WINGMAN_HELPER_CAPTURE_MAX_BYTES",
                                 static_cast<int>(c.captureMaxBytes)));
  c.b2Note = envInt("WINGMAN_HELPER_B2_NOTE", -1);
  c.b2Channel = envInt("WINGMAN_HELPER_B2_CHANNEL", 0);
  c.firmware = envStr("WINGMAN_FIRMWARE");
  c.stockHash = envStr("WINGMAN_STOCK_BINARY_HASH");
  c.heartbeatTimeoutMs = envInt("WINGMAN_HELPER_HEARTBEAT_MS", 3000);
  c.triggerPath = envStr("WINGMAN_HELPER_TRIGGER_PATH");
  c.cardRoot = envStr("WINGMAN_CARD_ROOT");
  c.modDir = envStr("WINGMAN_MOD_DIR");
  c.askOnce = envFlag("WINGMAN_HELPER_ASK_ONCE");
  c.popupRead = envFlag("WINGMAN_HELPER_POPUP_READ");
  std::string evPath = envStr("WINGMAN_POWER_EVDEV_PATH");
  c.powerEvdevPath = evPath.empty() ? "/dev/input/event0" : evPath;
  const char* evMatchEnv = std::getenv("WINGMAN_POWER_EVDEV_MATCH");
  c.powerEvdevMatch = (evMatchEnv && *evMatchEnv)
                          ? std::string(evMatchEnv)
                          : std::string(kMeasuredPowerEvdevMatch);
  return c;
}
}  // namespace wingman::helper
