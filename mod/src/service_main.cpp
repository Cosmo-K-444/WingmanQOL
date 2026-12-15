// Standalone service runner for host testing and mock-unit work.
// Usage: wingman-service <card-root> [port] [bind-address] [mod-dir]
// The mod dir is explicit (0.3.16): the supervisor passes the actual
// layout (<card>/WingmanQOL or <card>/autorun/WingmanQOL) as the 4th
// argument and as WINGMAN_MOD_DIR. Without either, the legacy
// <card-root>/WingmanQOL layout is assumed.
#include "wingman/wingman.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr,
                 "usage: %s <card-root> [port] [bind-address] [mod-dir]\n",
                 argv[0]);
    return 2;
  }
  wingman::ServiceConfig config;
  config.cardRoot = argv[1];
  if (argc > 2) config.port = std::atoi(argv[2]);
  if (argc > 3) config.bindAddress = argv[3];
  if (argc > 4 && argv[4][0]) {
    config.modDir = argv[4];
  } else if (const char* env = std::getenv("WINGMAN_MOD_DIR");
             env && *env) {
    config.modDir = env;
  }
  wingman::PathGuard guard(config.cardRoot, config.modDir);
  config.modDir = guard.modDir();
  wingman::Logger logger(guard.modDir() + "/logs/wingman.log");
  logger.info(std::string("wingman-service ") + wingman::kModVersion +
              " cardRoot=" + guard.root() + " modDir=" + guard.modDir());
  wingman::Service service(config, &logger);
  if (!service.start()) {
    std::fprintf(stderr, "service failed to start\n");
    return 1;
  }
  std::printf("wingman-service listening on %s:%d modDir=%s\n",
              config.bindAddress.c_str(), service.port(),
              guard.modDir().c_str());
  std::fflush(stdout);
  while (true) std::this_thread::sleep_for(std::chrono::seconds(3600));
  return 0;
}
