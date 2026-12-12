// WingmanQOL mod library entry point (loaded into the stock app).
// Phase 0 behaviour:
//   1. Read config from <card>/WingmanQOL/ (env WINGMAN_CARD_ROOT).
//   2. Check build identity. Unknown or unpinned build = mod off,
//      stock runs untouched. This is the normal state until the
//      1.4.0.8 identity is captured on the unit.
//   3. Register hook points. All ship unpinned, so every stock-facing
//      feature stays off.
//   4. The one harmless toggle: overlay badge on/off, from settings.
//   5. Start the companion service only when enabled in settings and
//      a token file exists. No token = no service.
#include "wingman/wingman.hpp"
#include <cstdlib>
#include <memory>

namespace {
std::unique_ptr<wingman::Logger> g_logger;
std::unique_ptr<wingman::Service> g_service;
wingman::RecordingOverlay g_overlay;
wingman::InputInterceptor g_input;      // pass-through by default
wingman::NullLedSink g_led;

std::string envOr(const char* name, const std::string& dflt) {
  const char* v = std::getenv(name);
  return v && *v ? v : dflt;
}
}  // namespace

extern "C" void wingman_init() {
  using namespace wingman;
  std::string cardRoot = envOr("WINGMAN_CARD_ROOT", "");
  if (cardRoot.empty()) return;  // not launched by our supervisor: stay off
  PathGuard guard(cardRoot);
  auto logPath = guard.resolveWrite(std::string(kModFolderName) + "/logs/wingman.log");
  if (!logPath) return;
  g_logger = std::make_unique<Logger>(*logPath);
  g_logger->info(std::string("WingmanQOL ") + kModVersion + " init");

  Settings settings;
  settings.load(guard.modDir() + "/settings.conf");
  bool badge = settings.getBool("overlay.badge", true);
  if (badge) g_overlay.drawBadge("WingmanQOL");
  else g_overlay.clearBadge();
  g_logger->info(std::string("overlay badge ") + (badge ? "on" : "off") +
                 " (recording sink until drawing path is pinned)");

  // Build identity: expected values come from settings captured on the
  // unit; actual values are passed in by the supervisor environment.
  BuildIdentity expected{settings.get("build.firmware"),
                         settings.get("build.stock_build_id"),
                         settings.get("build.stock_binary_hash")};
  BuildIdentity actual{envOr("WINGMAN_FIRMWARE", ""),
                       envOr("WINGMAN_STOCK_BUILD_ID", ""),
                       envOr("WINGMAN_STOCK_BINARY_HASH", "")};
  std::string reason;
  if (!buildMatches(expected, actual, &reason)) {
    g_logger->warn("mod off, stock runs: " + reason);
    return;
  }
  g_logger->info("build identity ok");

  FeatureRegistry registry;
  for (auto& hook : defaultHookTable()) registry.addHook(hook);
  // No hook sites are read or patched in Phase 0: every point is
  // unpinned, so verification is never attempted against stock memory.
  g_logger->info("features: " + jsonSerialize(registry.toJson()));

  if (!settings.getBool("service.enabled", false)) {
    g_logger->info("service disabled in settings");
    return;
  }
  std::string token;
  readFile(guard.modDir() + "/token.txt", token);
  token = trim(token);
  if (token.empty()) {
    g_logger->warn("service not started: token.txt missing or empty");
    return;
  }
  ServiceConfig config;
  config.cardRoot = cardRoot;
  config.token = token;
  config.port = std::atoi(settings.get("service.port", "7411").c_str());
  config.bindAddress = settings.get("service.bind", "0.0.0.0");
  g_service = std::make_unique<Service>(config, g_logger.get());
  g_service->state().setBadge(badge);
  if (!g_service->start()) g_logger->error("service failed to start");
}

#if defined(__GNUC__)
__attribute__((constructor)) static void wingman_constructor() {
  // Never let mod init take the stock app down.
  try { wingman_init(); } catch (...) {}
}
#endif
