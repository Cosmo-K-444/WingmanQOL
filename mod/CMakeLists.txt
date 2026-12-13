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
  src/server.cpp
  src/midi.cpp
  src/helper.cpp)
set_target_properties(wingman_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(wingman_core PUBLIC include)
target_compile_definitions(wingman_core PUBLIC
  WINGMAN_EXPECTED_FIRMWARE="${WINGMAN_EXPECTED_FIRMWARE}"
  WINGMAN_EXPECTED_STOCK_BUILD_ID="${WINGMAN_EXPECTED_STOCK_BUILD_ID}"
  WINGMAN_EXPECTED_STOCK_BINARY_HASH="${WINGMAN_EXPECTED_STOCK_BINARY_HASH}")
find_package(Threads REQUIRED)
target_link_libraries(wingman_core PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

# Mod library loaded into the stock app by the supervisor.
add_library(wingmanqol SHARED src/mod_init.cpp)
target_link_libraries(wingmanqol PRIVATE wingman_core)

# In-process helper (LD_PRELOAD shim) skeleton: pass-through by
# default, injection gated by fingerprint + flag + measured ID +
# watchdog heartbeat. NOT enabled by the supervisor in this build;
# install/enable is a separate go-ahead after ID measurement.
add_library(wingman-helper SHARED src/helper.cpp src/helper_shim.cpp)
target_include_directories(wingman-helper PUBLIC include)
target_link_libraries(wingman-helper PRIVATE ${CMAKE_DL_LIBS})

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
