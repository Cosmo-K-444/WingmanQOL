// Standalone service runner for host testing and mock-unit work.
// Usage: wingman-service <card-root> <token> [port] [bind-address]
#include "wingman/wingman.hpp"
#include <chrono>
#include <cstdio>
#include <thread>

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: %s <card-root> <token> [port] [bind-address]\n", argv[0]);
    return 2;
  }
  wingman::ServiceConfig config;
  config.cardRoot = argv[1];
  config.token = argv[2];
  if (argc > 3) config.port = std::atoi(argv[3]);
  if (argc > 4) config.bindAddress = argv[4];
  wingman::Logger logger(std::string(argv[1]) + "/WingmanQOL/logs/wingman.log");
  wingman::Service service(config, &logger);
  if (!service.start()) {
    std::fprintf(stderr, "service failed to start\n");
    return 1;
  }
  std::printf("wingman-service listening on %s:%d\n", config.bindAddress.c_str(),
              service.port());
  std::fflush(stdout);
  while (true) std::this_thread::sleep_for(std::chrono::seconds(3600));
  return 0;
}
