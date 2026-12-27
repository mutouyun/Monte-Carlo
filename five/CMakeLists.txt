cmake_minimum_required(VERSION 3.20)
project(five LANGUAGES CXX)

# P0 one-stop build entry for the legacy core library (include/five.h + src/)
# and the headless P0 tools. The legacy Qt/GDI UI build files under build/ and
# flat_white*/ are kept untouched; see docs/p0-baseline/README.md.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(FIVE_BUILD_P0_TOOLS "Build P0 headless driver, benchmark and contrast tests" ON)

set(FIVE_BIN_DIR "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${FIVE_BIN_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${FIVE_BIN_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${FIVE_BIN_DIR}")

find_package(Threads REQUIRED)

add_library(five SHARED src/five.cpp)
target_include_directories(five
  PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(five PRIVATE __FIVE_LIBRARY__)
target_link_libraries(five PRIVATE Threads::Threads)
if(MSVC)
  target_compile_options(five PRIVATE /W3 /utf-8)
else()
  target_compile_options(five PRIVATE -Wall -Wextra)
endif()

if(FIVE_BUILD_P0_TOOLS)
  # Headless driver / smoke CLI (public C API only).
  add_executable(five_headless tools/five_headless.cpp)
  target_link_libraries(five_headless PRIVATE five)

  # Benchmark harness (public C API + process sampling).
  add_executable(five_bench tools/five_bench.cpp)
  target_link_libraries(five_bench PRIVATE five)
  if(WIN32)
    target_link_libraries(five_bench PRIVATE psapi)
  endif()

  # Legacy-behavior contrast tests. Includes src/five.cpp directly so the
  # anonymous-namespace helpers can be checked; must not link the shared lib.
  add_executable(five_old_behavior_test tests/old_behavior_test.cpp)
  target_include_directories(five_old_behavior_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_definitions(five_old_behavior_test PRIVATE __FIVE_LIBRARY__)
  target_link_libraries(five_old_behavior_test PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(five_headless PRIVATE /W3 /utf-8)
    target_compile_options(five_bench PRIVATE /W3 /utf-8)
    target_compile_options(five_old_behavior_test PRIVATE /W3 /utf-8)
  endif()

  enable_testing()
  add_test(NAME p0.headless_smoke
    COMMAND five_headless smoke --timeout 0 --moves 2)
  add_test(NAME p0.old_behavior COMMAND five_old_behavior_test)
  set_tests_properties(p0.headless_smoke p0.old_behavior PROPERTIES TIMEOUT 180)
endif()
