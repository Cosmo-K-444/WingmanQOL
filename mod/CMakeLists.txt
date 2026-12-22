cmake_minimum_required(VERSION 3.16)
project(wingmanqol CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra -Wno-unused-parameter)

# Build-time identity pin. Leave empty until captured on the unit
# (see docs/INSTALL.md, "Capture the build identity"). Empty values
# mean the mod stays off and stock runs. Never guess these.
set(WINGMAN_EXPECTED_FIRMWARE "1.4.0.8" CACHE STRING "Target firmware")
set(WINGMAN_EXPECTED_STOCK_BUILD_ID "" CACHE STRING "Stock build-id captured on the unit")
set(WINGMAN_EXPECTED_STOCK_BINARY_HASH "" CACHE STRING "Stock binary sha256 captured on the unit")

add_library(wingman_core STATIC
  src/core.cpp
  src/state.cpp
  src/phase3.cpp
  src/dsp.cpp
  src/feedback.cpp
  src/media_ops.cpp
  src/wingman0336.cpp
  src/server.cpp
  src/network.cpp
  src/midi.cpp
  src/remote_screen.cpp
  src/song_overlay.cpp
  src/peak_cache.cpp
  src/helper.cpp)
set_target_properties(wingman_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(wingman_core PUBLIC include)
target_compile_definitions(wingman_core PUBLIC
  WINGMAN_EXPECTED_FIRMWARE="${WINGMAN_EXPECTED_FIRMWARE}"
  WINGMAN_EXPECTED_STOCK_BUILD_ID="${WINGMAN_EXPECTED_STOCK_BUILD_ID}"
  WINGMAN_EXPECTED_STOCK_BINARY_HASH="${WINGMAN_EXPECTED_STOCK_BINARY_HASH}")
find_package(Threads REQUIRED)
# dlopen'd at runtime, never linked: libasound (MIDI), libzstd
# (mirror tiles), libssl/libcrypto (HTTPS companion, 0.3.14). The
# aarch64 cross toolchain has no sysroot copies of these, and the
# unit's versions are only known on hardware; each user fails
# closed with an honest status when its library is absent.
target_link_libraries(wingman_core PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

# Mod library loaded into the stock app by the supervisor.
add_library(wingmanqol SHARED src/mod_init.cpp)
target_link_libraries(wingmanqol PRIVATE wingman_core)

# In-process helper (LD_PRELOAD shim): capture increment logs
# surface bytes pass-through; injection gated by fingerprint +
# flag + measured ID + watchdog heartbeat, forced off by the
# supervisor environment in the capture build.
add_library(wingman-helper SHARED src/helper.cpp src/helper_shim.cpp src/song_overlay.cpp)
target_include_directories(wingman-helper PUBLIC include)
target_link_libraries(wingman-helper PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

# Standalone service for host testing / mock unit.
add_executable(wingman-service src/service_main.cpp)
target_link_libraries(wingman-service PRIVATE wingman_core)

option(WINGMAN_BUILD_TESTS "Build mod unit tests" ON)
if(WINGMAN_BUILD_TESTS AND NOT CMAKE_CROSSCOMPILING)
  enable_testing()
  add_executable(wingman-tests ../tests/mod/test_main.cpp)
  target_link_libraries(wingman-tests PRIVATE wingman_core)
  add_test(NAME wingman-tests COMMAND wingman-tests)
endif()
