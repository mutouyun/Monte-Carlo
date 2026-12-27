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
option(FIVE_BUILD_P1_CORE "Build five_core/five_search P1 targets and tests" ON)
set(FIVE_BUILD_PRESET "custom" CACHE STRING "Preset name recorded in five.bench/1 metadata")

set(FIVE_BIN_DIR "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${FIVE_BIN_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${FIVE_BIN_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${FIVE_BIN_DIR}")

find_package(Threads REQUIRED)
enable_testing()

# Build/source metadata for five_core_bench (five.bench/1 self-describing archive).
find_package(Git QUIET)
set(FIVE_GIT_COMMIT "unknown")
set(FIVE_GIT_SHORT "unknown")
set(FIVE_GIT_BRANCH "unknown")
set(FIVE_GIT_DIRTY "unknown")
if(GIT_FOUND)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" rev-parse HEAD
    OUTPUT_VARIABLE _five_commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _five_r1)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" rev-parse --short HEAD
    OUTPUT_VARIABLE _five_short OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _five_r2)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" rev-parse --abbrev-ref HEAD
    OUTPUT_VARIABLE _five_branch OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _five_r3)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" status --porcelain --untracked-files=no
    OUTPUT_VARIABLE _five_status OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _five_r4)
  if(_five_r1 EQUAL 0 AND NOT _five_commit STREQUAL "")
    set(FIVE_GIT_COMMIT "${_five_commit}")
  endif()
  if(_five_r2 EQUAL 0 AND NOT _five_short STREQUAL "")
    set(FIVE_GIT_SHORT "${_five_short}")
  endif()
  if(_five_r3 EQUAL 0 AND NOT _five_branch STREQUAL "")
    set(FIVE_GIT_BRANCH "${_five_branch}")
  endif()
  if(_five_r4 EQUAL 0)
    if(_five_status STREQUAL "")
      set(FIVE_GIT_DIRTY "false")
    else()
      set(FIVE_GIT_DIRTY "true")
    endif()
  endif()
endif()
set(FIVE_NINJA_VERSION "n/a")
if(CMAKE_MAKE_PROGRAM)
  get_filename_component(_five_make_name "${CMAKE_MAKE_PROGRAM}" NAME)
  if(_five_make_name MATCHES "ninja")
    execute_process(COMMAND "${CMAKE_MAKE_PROGRAM}" --version
      OUTPUT_VARIABLE FIVE_NINJA_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  endif()
endif()
if(FIVE_NINJA_VERSION STREQUAL "")
  set(FIVE_NINJA_VERSION "unknown")
endif()
set(FIVE_COMPILER_STRING "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
if(NOT FIVE_GIT_DIRTY MATCHES "^(true|false)$")
  set(FIVE_GIT_DIRTY "true")
endif()
if(MSVC)
  set(FIVE_BUILD_FLAGS_STRING "/W3 /utf-8")
else()
  set(FIVE_BUILD_FLAGS_STRING "-Wall -Wextra")
endif()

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

  add_test(NAME p0.headless_smoke
    COMMAND five_headless smoke --timeout 0 --moves 2)
  add_test(NAME p0.old_behavior COMMAND five_old_behavior_test)
  set_tests_properties(p0.headless_smoke p0.old_behavior PROPERTIES TIMEOUT 180)
endif()

if(FIVE_BUILD_P1_CORE)
  add_library(five_core STATIC
    src/core/sha256.cpp
    src/core/geometry.cpp
    src/core/position.cpp
    src/core/rule_config.cpp
    src/core/freestyle_ruleset.cpp
    src/core/rule_plugin.cpp
    src/core/encoding.cpp
    src/core/game.cpp
    src/core/game_record.cpp)
  target_include_directories(five_core
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_features(five_core PUBLIC cxx_std_17)
  target_link_libraries(five_core PUBLIC Threads::Threads)

  add_library(five_search STATIC
    src/search/search_config.cpp
    src/search/mocks.cpp)
  target_include_directories(five_search
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_link_libraries(five_search PUBLIC five_core)

  if(MSVC)
    target_compile_options(five_core PRIVATE /W3 /utf-8)
    target_compile_options(five_search PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_core PRIVATE -Wall -Wextra)
    target_compile_options(five_search PRIVATE -Wall -Wextra)
  endif()

  add_executable(five_core_cli tools/five_core_cli.cpp)
  target_link_libraries(five_core_cli PRIVATE five_core)

  add_executable(five_core_bench tools/five_core_bench.cpp)
  target_link_libraries(five_core_bench PRIVATE five_core)
  target_compile_definitions(five_core_bench PRIVATE
    "FIVE_GIT_COMMIT=\"${FIVE_GIT_COMMIT}\""
    "FIVE_GIT_SHORT=\"${FIVE_GIT_SHORT}\""
    "FIVE_GIT_BRANCH=\"${FIVE_GIT_BRANCH}\""
    "FIVE_GIT_DIRTY=${FIVE_GIT_DIRTY}"
    "FIVE_BUILD_PRESET=\"${FIVE_BUILD_PRESET}\""
    "FIVE_BUILD_TYPE=\"${CMAKE_BUILD_TYPE}\""
    "FIVE_COMPILER=\"${FIVE_COMPILER_STRING}\""
    "FIVE_CMAKE_VERSION=\"${CMAKE_VERSION}\""
    "FIVE_NINJA_VERSION=\"${FIVE_NINJA_VERSION}\""
    "FIVE_BUILD_FLAGS=\"${FIVE_BUILD_FLAGS_STRING}\"")
  if(MSVC)
    target_compile_options(five_core_cli PRIVATE /W3 /utf-8)
    target_compile_options(five_core_bench PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_core_cli PRIVATE -Wall -Wextra)
    target_compile_options(five_core_bench PRIVATE -Wall -Wextra)
  endif()

  # P1 tests (stable CTest names for QA gate filters: rules / property / golden / contract / legacy).
  add_executable(five_core_rules_test tests/core_rules_test.cpp)
  add_executable(five_core_config_test tests/core_config_test.cpp)
  add_executable(five_core_golden_test tests/core_golden_test.cpp)
  add_executable(five_core_property_test tests/core_property_test.cpp)
  add_executable(five_core_contract_test tests/core_contract_test.cpp)
  add_executable(five_encoding_test tests/encoding_test.cpp)
  add_executable(five_search_contract_test tests/search_contract_test.cpp)
  foreach(_five_test_target
      five_core_rules_test five_core_config_test five_core_golden_test
      five_core_property_test five_core_contract_test five_encoding_test
      five_search_contract_test)
    target_include_directories(${_five_test_target} PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests"
      "${CMAKE_CURRENT_SOURCE_DIR}/include")
    if(MSVC)
      target_compile_options(${_five_test_target} PRIVATE /W3 /utf-8)
    else()
      target_compile_options(${_five_test_target} PRIVATE -Wall -Wextra)
    endif()
  endforeach()
  target_link_libraries(five_core_rules_test PRIVATE five_core)
  target_link_libraries(five_core_config_test PRIVATE five_core)
  target_link_libraries(five_core_golden_test PRIVATE five_core)
  target_link_libraries(five_core_property_test PRIVATE five_core)
  target_link_libraries(five_core_contract_test PRIVATE five_core)
  target_link_libraries(five_encoding_test PRIVATE five_core)
  target_link_libraries(five_search_contract_test PRIVATE five_search)

  add_test(NAME rules.units COMMAND five_core_rules_test)
  add_test(NAME rules.config COMMAND five_core_config_test)
  add_test(NAME rules.golden_cases COMMAND five_core_golden_test)
  add_test(NAME rules.golden_encoding COMMAND five_encoding_test)
  add_test(NAME rules.property_random COMMAND five_core_property_test)
  add_test(NAME rules.contract_plugin COMMAND five_core_contract_test)
  add_test(NAME search.contract_mock COMMAND five_search_contract_test)
  add_test(NAME rules.cli_selfplay COMMAND five_core_cli selfplay --games 20 --seed 20261227)
  if(TARGET five_headless)
    add_test(NAME legacy.five_api_smoke COMMAND five_headless smoke --timeout 0 --moves 1)
  endif()
  set_tests_properties(rules.units rules.config rules.golden_cases rules.golden_encoding
    rules.property_random rules.contract_plugin search.contract_mock rules.cli_selfplay
    PROPERTIES TIMEOUT 180)
  if(TARGET five_headless)
    set_tests_properties(legacy.five_api_smoke PROPERTIES TIMEOUT 60)
  endif()
endif()
